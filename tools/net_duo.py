"""Two G-Nome sessions on one hidden desktop, for multiplayer tests. Run through hidden_run.py only.

Usage: python tools/net_duo.py <output> <host script> <join script> [join delay seconds] [--fullscreen]
                                [--third <script> <delay after the joiner starts>]

Each side is a tools/script_probe.py session (same script syntax) with its own profile, log and
present shots (<output>/<side>/frames/*.bmp, plus 640x480 game-coordinate crops in
<output>/<side>/game/*.png, so clicks can be read straight off them). dplay32 logs every
DirectPlay call (PCRECOMP_DPLOG=1) into each side's native.log.
"""
import os
from pathlib import Path
import subprocess
import sys
import time

from PIL import Image


def crop(folder):
    out = folder / 'game'; out.mkdir(exist_ok=True)
    for bmp in sorted((folder / 'frames').glob('*.bmp')):
        im = Image.open(bmp); w, h = im.size; s = min(w / 640, h / 480)
        x, y = (w - 640 * s) / 2, (h - 480 * s) / 2
        im.crop((round(x), round(y), round(x + 640 * s), round(y + 480 * s))).resize((640, 480)).save(out / (bmp.stem + '.png'))


def main():
    output = Path(sys.argv[1]).resolve(); delay = float(sys.argv[4]) if len(sys.argv) > 4 and not sys.argv[4].startswith('--') else 0
    root = Path(__file__).resolve().parent
    procs = []
    sides = [('host', sys.argv[2], 0), ('join', sys.argv[3], delay)]
    if '--third' in sys.argv:   # a second joiner, for three-player games
        k = sys.argv.index('--third'); sides.append(('third', sys.argv[k + 1], float(sys.argv[k + 2])))
    for side, script, wait in sides:
        if script == '-': continue   # one side only
        time.sleep(wait)
        folder = output / side; (folder / 'frames').mkdir(parents=True, exist_ok=True)
        env = os.environ.copy(); env['PCRECOMP_DPLOG'] = '1'; env['GNOME_MULTI_INSTANCE'] = '1'
        env['PRESENT_SHOT'] = str(folder / 'frames' / 's')
        # Per-copy settings, e.g. NET_DUO_HOST_GNOME_ONLINE=host:CODE sets GNOME_ONLINE for the host only.
        for k, v in os.environ.items():
            pre = 'NET_DUO_' + side.upper() + '_'
            if k.upper().startswith(pre): env[k[len(pre):]] = v
        procs.append((folder, subprocess.Popen([sys.executable, str(root / 'script_probe.py'), str(folder), script, *(['--fullscreen'] if '--fullscreen' in sys.argv else [])], env=env)))
    for folder, proc in procs:
        proc.wait(); crop(folder)
        print(side_summary(folder))


def side_summary(folder):
    log = (folder / 'native.log').read_text(errors='replace') if (folder / 'native.log').is_file() else ''
    run = (folder / 'run' / 'runtime.log'); run = run.read_text(errors='replace') if run.is_file() else ''
    calls = [l for l in (log + run).splitlines() if 'dplay' in l.lower()]
    return f"{folder.name}: frames={len(list((folder / 'game').glob('*.png')))} dplay lines={len(calls)}"


if __name__ == '__main__':
    main()
