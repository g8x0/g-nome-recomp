#!/usr/bin/env python3
"""G-Nome 2D art helper: ready-made wide-screen canvases, and a check of your Art\\Replace folder.

The game's menus, cockpits and HUD are 640x480 pictures with smaller pictures (buttons, lit panels, gauges)
drawn over them at fixed places (native/artmod.c; MODDING.md "2D art"). Turn on *Mods > Export 2D art* in the
launcher, visit the screens you want, close the game, then:

    gnome_art.py wide  [--scale 3] [--aspect 16:9]   one canvas + one guide per full-screen picture
    gnome_art.py check                               what the game will do with each file in Art\\Replace

wide writes to <user data>\\Art\\Templates, for every exported 640x480 picture:
    <name> canvas <W>x<H>.png   paint on this: the original, scaled up, in the middle; transparent sides.
                                Save it into Art\\Replace (keep the 16-digit name at the start).
    <name> guide <W>x<H>.png    the same size: the 4:3 middle outlined, and every smaller picture the game
                                draws on that kind of screen outlined and numbered. Those stay where they are
                                (they are the buttons, lights and gauges, and where you click).
    <name> pieces.txt           the numbered pieces: name, size, place on the 640x480 screen.

--user-data <dir> is the `GNome Data` folder next to GNome.exe (default: GNOME_USER_DATA, then `GNome Data`
next to this repo, then %LOCALAPPDATA%\\GNomeStatic). Needs Pillow (`pip install pillow`).
"""
import argparse
import csv
import os
import re
import sys
from pathlib import Path

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit('This tool needs Pillow: pip install pillow')

NAME = re.compile(r'^([0-9A-Fa-f]{16})')
IMAGE = {'.png', '.jpg', '.jpeg', '.bmp', '.tga', '.dds', '.webp'}


def user_data(arg=None):
    if arg:
        return Path(arg)
    if os.environ.get('GNOME_USER_DATA'):
        return Path(os.environ['GNOME_USER_DATA'])
    here = Path(__file__).resolve().parents[1] / 'GNome Data'
    if here.is_dir():
        return here
    return Path(os.environ.get('LOCALAPPDATA', '.')) / 'GNomeStatic'


def read_export(root):
    """art.csv rows: picture, width, height, screen_x, screen_y, screen, first_seen."""
    path = root / 'Art' / 'Export' / 'art.csv'
    if not path.is_file():
        sys.exit(f'No {path}. In the launcher turn on Mods > Export 2D art, play the screens you want, close the game, '
                 'and run this again (use --user-data "<folder>\\GNome Data" if your game is elsewhere).')
    rows = []
    with path.open(newline='', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            rows.append(dict(name=r['picture'].upper(), w=int(r['width']), h=int(r['height']),
                             x=int(r['screen_x']), y=int(r['screen_y']), screen=r['screen']))
    return rows


def exported_file(root, name, w, h):
    p = root / 'Art' / 'Export' / f'{name}_{w}x{h}.png'
    return p if p.is_file() else None


def aspect(text):
    a, b = text.replace('/', ':').split(':')
    return float(a) / float(b)


def cmd_wide(a):
    root = user_data(a.user_data)
    rows = read_export(root)
    out = root / 'Art' / 'Templates'
    out.mkdir(parents=True, exist_ok=True)
    H = 480 * a.scale
    W = int(round(H * aspect(a.aspect)))
    W += W % 2
    side = (W - 640 * a.scale) // 2
    try:
        font = ImageFont.truetype('arial.ttf', max(12, 6 * a.scale))
    except OSError:
        font = ImageFont.load_default()
    made = 0
    for bg in rows:
        if (bg['w'], bg['h'], bg['x'], bg['y']) != (640, 480, 0, 0):
            continue
        src = exported_file(root, bg['name'], 640, 480)
        if not src:
            continue
        pic = Image.open(src).convert('RGBA')
        if pic.getextrema()[3][1] == 0:   # fully transparent: nothing to paint over
            continue
        big = pic.resize((640 * a.scale, H), Image.LANCZOS)
        canvas = Image.new('RGBA', (W, H), (0, 0, 0, 0))
        canvas.paste(big, (side, 0), big)
        canvas.save(out / f'{bg["name"]} canvas {W}x{H}.png')

        guide = Image.new('RGBA', (W, H), (0, 0, 0, 255))
        dim = big.copy()
        dim.putalpha(dim.getchannel('A').point(lambda v: v * 45 // 100))
        guide.paste(dim, (side, 0), dim)
        d = ImageDraw.Draw(guide)
        d.rectangle([side, 0, side + 640 * a.scale - 1, H - 1], outline=(255, 210, 0, 255), width=max(2, a.scale))
        d.text((side + 8, H - 16 * a.scale), 'the game\'s 4:3 screen: pieces below stay here', fill=(255, 210, 0, 255), font=font)
        if side > 0:
            d.text((8, 8), 'free to paint', fill=(120, 220, 255, 255), font=font)
            d.text((W - side + 8, 8), 'free to paint', fill=(120, 220, 255, 255), font=font)
        pieces, seen = [], set()
        for p in rows:
            if p['screen'] != bg['screen'] or (p['w'], p['h']) == (640, 480):
                continue
            key = (p['x'], p['y'], p['w'], p['h'])
            first = key not in seen
            seen.add(key)
            pieces.append((p, first))
        n = 0
        with (out / f'{bg["name"]} pieces.txt').open('w', encoding='utf-8') as f:
            f.write(f'Pieces the game draws over {bg["name"]} ({bg["screen"]} screens), on the 640x480 screen.\n'
                    'Several pieces share one place: the states of one button (normal, lit, pressed).\n'
                    f'On the {W}x{H} canvas, x = {side} + {a.scale} * screen_x, y = {a.scale} * screen_y.\n\n'
                    '  #  picture           size      screen_x,y\n')
            places = {}
            for p, first in pieces:
                key = (p['x'], p['y'], p['w'], p['h'])
                if first:
                    n += 1
                    places[key] = n
                    x0, y0 = side + p['x'] * a.scale, p['y'] * a.scale
                    d.rectangle([x0, y0, x0 + p['w'] * a.scale - 1, y0 + p['h'] * a.scale - 1], outline=(80, 255, 120, 255), width=max(1, a.scale // 2))
                    d.text((x0 + 4, y0 + 2), str(n), fill=(80, 255, 120, 255), font=font)
                f.write(f'{places[key]:3d}  {p["name"]}  {p["w"]}x{p["h"]:<7} {p["x"]},{p["y"]}\n')
        guide.convert('RGB').save(out / f'{bg["name"]} guide {W}x{H}.png')
        made += 1
        print(f'{bg["name"]}: canvas, guide and {n} piece places')
    if not made:
        sys.exit('No full-screen (640x480) pictures in Art\\Export yet: visit a menu or a mission with Export 2D art on.')
    print(f'Written to {out}')


def cmd_check(a):
    root = user_data(a.user_data)
    rep = root / 'Art' / 'Replace'
    if not rep.is_dir():
        sys.exit(f'No {rep} yet. Make the folder and save your pictures there.')
    known = {}
    csvp = root / 'Art' / 'Export' / 'art.csv'
    if csvp.is_file():
        for r in read_export(root):
            known.setdefault(r['name'], r)
    files = [p for p in rep.rglob('*') if p.is_file() and p.suffix.lower() in IMAGE]
    if not files:
        print(f'{rep} has no pictures.')
    used = {}
    for p in sorted(files):
        rel = p.relative_to(rep)
        m = NAME.match(p.name)
        if not m:
            print(f'SKIPPED  {rel}: the name must start with the 16-digit name of the picture it replaces')
            continue
        name = m.group(1).upper()
        if name in used:
            print(f'IGNORED  {rel}: {used[name]} already replaces {name} (the first one found wins)')
            continue
        used[name] = rel
        try:
            with Image.open(p) as im:
                w, h = im.size
        except Exception as e:  # noqa: BLE001
            print(f'BROKEN   {rel}: cannot be read ({e})')
            continue
        o = known.get(name)
        if not o:
            print(f'?        {rel}: {name} was not in your art.csv (export with Export 2D art on to be sure the name is right)')
            continue
        cover = o['h'] * w / h   # drawn at the original's height
        if abs(cover - o['w']) < 0.5:
            how = 'same shape as the original'
        elif cover > o['w']:
            if (o['w'], o['h']) == (640, 480):
                how = (f'wider than the original: fills a {cover / 480:.2f}:1 screen (16:9 is 1.78, 21:9 is 2.33) '
                       'with Display > Wide screens > True widescreen and Hardware 3D; otherwise cut to the 4:3 middle')
            else:
                how = f'wider than the original: grows {cover - o["w"]:.0f} game pixels sideways (see _anchor-left/_anchor-right)'
        else:
            how = f'NARROWER than the original: squeezed into {cover:.0f} of its {o["w"]} game pixels; keep the shape {o["w"]}:{o["h"]}'
        anchor = ' (anchored right)' if '_anchor-right' in p.name else ' (anchored left)' if '_anchor-left' in p.name else ''
        print(f'OK       {rel}: replaces {name} ({o["w"]}x{o["h"]} on {o["screen"]} screens) with {w}x{h}, {how}{anchor}')
    print('\nThe game reloads Art\\Replace while it runs. 2D art packs must be on (Mods page). On the Original renderer, '
          'restart the game after adding the first picture.')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--user-data', help='the GNome Data folder')
    sub = ap.add_subparsers(dest='cmd', required=True)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument('--user-data', default=argparse.SUPPRESS, help='the GNome Data folder')
    w = sub.add_parser('wide', parents=[common], help='wide-screen canvases and guides for every exported full-screen picture')
    w.add_argument('--scale', type=int, default=3, help='how many times 640x480 (default 3: 1440 high)')
    w.add_argument('--aspect', default='16:9', help='screen shape, e.g. 16:9 or 21:9 (default 16:9)')
    sub.add_parser('check', parents=[common], help='what the game will do with each picture in Art\\Replace')
    a = ap.parse_args()
    {'wide': cmd_wide, 'check': cmd_check}[a.cmd](a)


if __name__ == '__main__':
    main()
