"""Play G-Nome missions to a win, then optionally save and reload. Runs each game through hidden_run.py.

Usage: python tools/mission_win.py <output> --missions 1-1,2-5 [--renderer hardware|original] [--play 240] [--jumps N] [--no-fire] [--save]
       python tools/mission_win.py <output> --load <output>/<mission>/profile   (fresh process: GAME > LOAD, LAUNCH)

How a mission is won, and why it is legitimate evidence:
- The profile starts with 7THLEVEL.INI [G-Nome] PdaMNum = row + 1: the count of unlocked rows in the MISSION list
  that the game itself writes after each win (script 6008), so the mission under test is the newest unlocked one,
  as if the earlier missions had been won.
- On the main menu the manual's cheat box (Ctrl+F1) takes three codes, each its own bit in the hidden-action mask
  (script 5996): Rotted Drop (Ctrl+F, script 1958: destroy the current target), Had A Nude On (Ctrl+I, script 1950:
  invulnerable) and Half Libel (Ctrl+B, script 1946: jump onto the current target). Redtop Trod is NOT used: it sets
  the unlock count to 23 in memory, which would hide the unlock this tool checks. (The Ctrl cheats are refused only
  in network games, G982.) Missions start from GAME > NEW > MISSION, which picks the row directly.
- In play the tool repeats: S (next nav point, script 454; after the last one, none) + Ctrl+B (script 1946: jump
  to the selected nav point, or with none selected onto the current target), then four times Tab (next target,
  script 2000: any unit within sensor range) + Ctrl+F (destroy it). E (Closest Enemy, script 2005) is not
  used: with no enemy detected it clears the target. Kills go through the game's own
  death handlers, so the mission's own goal script decides the win (for example 1-1's hook, script 8740, wins after
  G2432 crewed enemy kills).
- --save then uses GAME > SAVE, slot 1, on the briefing the game shows after the win (script 6291 writes the
  selected mission row G2119 and every objective mark); --load copies that profile and uses GAME > LOAD, slot 1
  (script 6292), then LAUNCH, in a fresh process.
- Evidence: presents.csv (render state leaves play), the PRESENT_SHOT series (debrief and the next briefing), and
  PdaMNum in the profile's INI afterwards (row + 2 means the next mission unlocked).
"""
import argparse
import csv
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mission_run as mr  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
CODES = ['Rotted Drop', 'Had A Nude On', 'Half Libel']


def ck(t, k):
    return [f'{t:.1f} down ctrl', f'{t + 0.15:.1f} key {k}', f'{t + 0.3:.1f} up ctrl']


def menu_steps():
    s, t = ['3 key space', '5 key n'], 5.5
    for c in CODES:
        s += [f'{t:.1f} down ctrl', f'{t + 0.2:.1f} key f1', f'{t + 0.4:.1f} up ctrl', f'{t + 0.7:.1f} type {c}', f'{t + 1.4:.1f} key enter']
        t += 1.8
    return s, t + 0.5


def win_script(index, play, save=False, jumps=None, fire=True):
    s, t = menu_steps()
    s += [f'{t:.1f} click 163 455', f'{t + 1.5:.1f} click 42 165', f'{t + 3.5:.1f} click 600 250']
    t += 5.5
    scroll = max(0, index - (mr.VISIBLE - 1))
    for _ in range(scroll):
        s.append(f'{t:.1f} click {mr.DOWN_ARROW[0]} {mr.DOWN_ARROW[1]}'); t += 0.6
    t += 0.5
    s.append(f'{t:.1f} click {mr.ROW_X} {mr.ROW0 + mr.ROW_STEP * (index - scroll)}')
    t += 3.5; s.append(f'{t:.1f} key enter')
    t += 3.0; s.append(f'{t:.1f} click 600 165')      # LAUNCH
    launch = t
    t += 12; s += ck(t, 'i'); k = t + 1; n = 0
    while k < t + play:
        if jumps is None or n < jumps:
            s += [f'{k:.1f} key s'] + ck(k + 0.4, 'b'); k += 3   # next nav point (none after the last), jump there
            n += 1
        for _ in range(4 if fire else 0):                          # destroy what is in sensor range
            s += [f'{k:.1f} key tab'] + ck(k + 0.4, 'f'); k += 1.4
    if not save:
        s.append(f'{t + play + 40:.1f} end')
        return '; '.join(s), launch
    # Saved from the front end the game shows after the win (the next briefing, with GAME's NEW/LOAD/SAVE column):
    # SAVE, slot 1, a name, Enter. Script 6291 writes G2119 (the selected mission) and every mission's objective marks.
    e = t + play + 5
    s += [f'{e:.1f} click 163 455', f'{e + 2:.1f} shot before-save', f'{e + 2.5:.1f} click 42 255', f'{e + 4.5:.1f} click 230 145',
          f'{e + 6:.1f} type WIN {index}', f'{e + 7.5:.1f} key enter', f'{e + 9.5:.1f} shot saved', f'{e + 12:.1f} end']
    return '; '.join(s), launch


def load_script(play):
    """Fresh process: GAME > LOAD, slot 1 (script 6292 reads it back), then LAUNCH the loaded mission and play."""
    s = ['3 key space', '5 key n', '7 click 163 455', '9 click 42 210', '11 click 230 145', '14 shot loaded',
         '17 click 600 165', f'{17 + 15:.1f} shot playing', f'{17 + play:.1f} shot end', f'{17 + play + 2:.1f} end']
    return '; '.join(s), 17


def run(folder, steps, timeout, env_extra):
    env = os.environ.copy()
    env.update(PCRECOMP_MUTE='1', GNOME_NATIVE_PROBE='isolated', NATIVE32_HEADLESS='gnome-test', GNOME_GAMEPAD='0',
               GNOME_GPU3D_SKIP_SOFTWARE='1', GNOME_PRESENT_LOG=str(folder / 'presents.csv'), **env_extra)
    return subprocess.run([sys.executable, str(ROOT / 'tools/hidden_run.py'), '--output', str(folder / 'run'), '--timeout', str(int(timeout)), '--',
                           sys.executable, str(ROOT / 'tools/script_probe.py'), str(folder / 'probe'), steps, '--fullscreen'],
                          cwd=ROOT, env=env, capture_output=True, text=True)


def states(folder):
    p = folder / 'presents.csv'
    if not p.is_file(): return []
    with p.open() as f:
        rows = list(csv.DictReader(f))
    out, prev = [], None
    for r in rows:
        s = r['state']
        if s == '3': continue          # a PRESENT_SHOT capture frame
        if s != prev: out.append((int(r['ms']), s))
        prev = s
    return out


def unlocked(profile):
    ini = profile / 'Settings' / '7THLEVEL.INI'
    m = re.search(r'PdaMNum=(\d+)', ini.read_text(errors='replace')) if ini.is_file() else None
    return int(m.group(1)) if m else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('output'); ap.add_argument('--missions', default='1-1')
    ap.add_argument('--renderer', default='hardware', choices=['hardware', 'original'])
    ap.add_argument('--play', type=float, default=240)
    ap.add_argument('--jumps', type=int, help='jump to only the first N nav points (2-1 must not get near its target)')
    ap.add_argument('--no-fire', action='store_true', help='only jump between nav points (missions that defend units Tab would pick)')
    ap.add_argument('--save', action='store_true', help='after the play time, save in slot 1 from the front end')
    ap.add_argument('--load', help='profile folder of a --save run: load slot 1 in a fresh process and launch it')
    a = ap.parse_args()
    out = Path(a.output).resolve(); out.mkdir(parents=True, exist_ok=True)
    if a.load:
        folder = out / 'load'
        if folder.exists(): raise SystemExit(f'{folder} exists; use a new output folder')
        (folder / 'shots').mkdir(parents=True)
        shutil.copytree(Path(a.load).resolve(), folder / 'profile')   # the whole profile, Settings/7THLEVEL.INI included
        steps, launch = load_script(min(a.play, 60))
        r = run(folder, steps, launch + 120, dict(
            GNOME_GPU3D='1' if a.renderer == 'hardware' else '0', GNOME_USER_DATA=str(folder / 'profile'),
            PRESENT_SHOT=str(folder / 'shots' / 's'), PRESENT_SHOT_AT=str(int(launch + 12)), PRESENT_SHOT_COUNT='8', PRESENT_SHOT_EVERY_MS='5000'))
        st = states(folder)
        summary = dict(load_from=str(Path(a.load).resolve()), renderer=a.renderer, hidden_run_exit=r.returncode, states=st,
                       reached_play=any(x == '1' for _, x in st))
        (folder / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
        print(f"load play={summary['reached_play']} states={st}", flush=True)
        return
    names = mr.MISSIONS
    results = []
    for m in a.missions.split(','):
        index = int(m) if m.isdigit() else next(i for i, n in enumerate(names) if n.split()[0] == m)
        tag = f'{index:02d}-{names[index].split()[0]}'
        folder = out / tag
        if folder.exists(): raise SystemExit(f'{folder} exists; use a new output folder')
        (folder / 'shots').mkdir(parents=True)
        profile = folder / 'profile'; (profile / 'Settings').mkdir(parents=True)
        (profile / 'Settings' / '7THLEVEL.INI').write_text(f'[G-Nome]\r\nPdaMNum={index + 1}\r\n', encoding='utf-8')
        steps, launch = win_script(index, a.play, a.save, a.jumps, not a.no_fire)
        r = run(folder, steps, launch + a.play + 90, dict(
            GNOME_GPU3D='1' if a.renderer == 'hardware' else '0', GNOME_USER_DATA=str(profile),
            PRESENT_SHOT=str(folder / 'shots' / 's'), PRESENT_SHOT_AT=str(int(launch + 12)),
            PRESENT_SHOT_COUNT=str(int((a.play + 40) // 4)), PRESENT_SHOT_EVERY_MS='4000'))
        st = states(folder)
        play = [ms for ms, s in st if s == '1']
        left = [ms for ms, s in st if s != '1' and play and ms > play[0]]
        after = unlocked(profile)
        summary = dict(index=index, mission=names[index], renderer=a.renderer, hidden_run_exit=r.returncode, states=st,
                       reached_play=bool(play), left_play_ms=left[0] if left else None,
                       unlock_before=index + 1, unlock_after=after, next_unlocked=after == index + 2)
        (folder / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
        results.append(summary)
        if a.save:
            saves = sorted(p.name for p in profile.rglob('*.SAV'))
            summary['saves'] = saves
            (folder / 'summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
        print(f"{tag:10} play={summary['reached_play']} left_play_ms={summary['left_play_ms']} PdaMNum {index + 1}->{after}", flush=True)
    (out / 'summary.json').write_text(json.dumps(results, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
