"""Run any G-Nome mission end to end and record evidence. Runs each game through hidden_run.py.

Usage:
  python tools/mission_run.py <output folder> [--renderer hardware|original] [--play 45]
                              [--missions all|1-1,2-3,...|0,5,...]

Route (as on the real menus, no shortcuts into the game): Ctrl+F1 "Redtop Trod" (the cheat the
manual documents, page 7) -> GAME -> NEW -> MISSION -> scroll the SELECT A MISSION list -> pick the
row -> briefing -> Enter -> LAUNCH. In play it holds throttle (+) for 3 s and taps weapon 1 every
3 s, so movement, firing and the HUD are exercised.

For each mission, <output>/<id>/ holds presents.csv (GNOME_PRESENT_LOG), shots/*.bmp (PRESENT_SHOT
series through play), the script_probe output and summary.json. <output>/summary.json and a
Markdown table (coverage.md) combine them. Fields: reached_play (a present with render state 1),
play_presents, fallbacks (polygons the GPU path declined; 0 on Original), faults ([fault] lines),
alive (the game was still running when the probe stopped it), error.
"""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MISSIONS = ['Pre-Briefing',
            '1-1 Renegade Mercs', '1-2 Drawbridge', '1-3 Convoy', '1-4 LATLON', '1-5 Rescue!',
            '2-1 Dropship Rendezvous', '2-2 River Race', '2-3 Canyon Maze', '2-4 Egger',
            '2-5 The Citadel Approach', '2-6 Battle in the Clouds',
            '3-1 Scorp Crossing', '3-2 CommArray at Ur-Kinsk', '3-3 Raid on Ur-Ulit', '3-4 Ur-Alr', '3-5 Ion-Strike',
            '4-1 Captured!', '4-2 Scorp Defense', '4-3 War Zone', '4-4 General Delivery',
            "4-5 Sheridan's Lair", '4-6 Mano-a-Mano']
TRAINING = ['T1 HAWC Refresher', 'T2 Advanced HAWC', 'T3 G-Nome Tactics']   # GAME > NEW > TRAINING, no cheat
VISIBLE = 8          # rows the list shows
ROW0, ROW_STEP, ROW_X = 146, 20, 330
DOWN_ARROW = (450, 298)


def training_script(n, play):
    """Training items start play directly when clicked (no briefing, no LAUNCH)."""
    s = ['3 key space', '5 key n', '7.5 click 163 455', '9 click 42 165', '11.5 click 600 207', f'13.5 click 320 {161 + 50 * n}']
    return s, 13.5


def script(index, play):
    if index >= len(MISSIONS):
        s, launch = training_script(index - len(MISSIONS), play)
        return finish(s, launch, play)
    s = ['3 key space', '5 key n', '5.5 down ctrl', '5.7 key f1', '6 up ctrl', '6.3 type Redtop Trod', '7.3 key enter',
         '8 click 163 455', '9.5 click 42 165', '11.5 click 600 250']
    t = 13.0
    scroll = max(0, index - (VISIBLE - 1))
    for _ in range(scroll):
        s.append(f'{t:.1f} click {DOWN_ARROW[0]} {DOWN_ARROW[1]}'); t += 0.6
    t += 0.5
    s.append(f'{t:.1f} click {ROW_X} {ROW0 + ROW_STEP * (index - scroll)}')
    t += 3.5; s.append(f'{t:.1f} key enter')
    t += 3.0; s.append(f'{t:.1f} click 600 165')     # LAUNCH
    return finish(s, t, play)


def finish(s, launch, play):
    t = launch + 10                                           # LOADING MISSION
    s += [f'{t:.1f} down plus', f'{t + 3:.1f} up plus']
    k = t + 4
    while k < t + play - 2:
        s += [f'{k:.1f} down 1', f'{k + 0.6:.1f} up 1']; k += 3
    s.append(f'{t + play / 2:.1f} shot mid')
    s.append(f'{t + play:.1f} shot end')
    s.append(f'{t + play + 1:.1f} end')
    return '; '.join(s), launch


def analyse(folder, renderer):
    out = dict(reached_play=False, play_presents=0, fallbacks=0, faults=0, alive=False, error='')
    rows = []
    p = folder / 'presents.csv'
    if p.is_file():
        with p.open() as f:
            rows = list(csv.DictReader(f))
    play = [r for r in rows if r.get('state') == '1']
    out['reached_play'] = bool(play)
    out['play_presents'] = len(play)
    out['fallbacks'] = sum(int(r.get('fallbacks') or 0) for r in play)
    out['scenes'] = len({r['draw_crc'] for r in play if r.get('kind') == 'scene'})
    log = folder / 'probe' / 'run' / 'runtime.log'
    text = log.read_text(errors='replace') if log.is_file() else ''
    out['faults'] = text.count('[fault]')
    out['exit_line'] = next((l for l in text.splitlines() if l.startswith('[exit]')), '')
    phases = [l for l in text.splitlines() if l.startswith('[probe-phase]')]
    out['phase_states'] = [l.split('render_state=')[1].split()[0] for l in phases if 'render_state=' in l]
    out['alive'] = len(phases) >= 2 and not out['exit_line']
    if not out['reached_play']: out['error'] = 'never reached play'
    elif out['faults']: out['error'] = 'fault'
    elif not out['alive']: out['error'] = 'exited during play'
    elif renderer == 'hardware' and out['fallbacks']: out['error'] = 'GPU fallbacks'
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('output'); ap.add_argument('--renderer', default='hardware', choices=['hardware', 'original'])
    ap.add_argument('--play', type=float, default=45); ap.add_argument('--missions', default='all')
    a = ap.parse_args()
    out = Path(a.output).resolve(); out.mkdir(parents=True, exist_ok=True)
    names = MISSIONS + TRAINING
    if a.missions == 'all': picks = list(range(len(names)))
    elif a.missions == 'training': picks = list(range(len(MISSIONS), len(names)))
    else:
        picks = []
        for m in a.missions.split(','):
            picks.append(int(m) if m.isdigit() else next(i for i, n in enumerate(names) if n.split()[0] == m))
    results = []
    for index in picks:
        name = names[index]; tag = f'{index:02d}-{name.split()[0]}'
        folder = out / tag
        if folder.exists(): raise SystemExit(f'{folder} exists; use a new output folder')
        folder.mkdir(); (folder / 'shots').mkdir()
        steps, launch = script(index, a.play)
        env = os.environ.copy()
        env.update(PCRECOMP_MUTE='1', GNOME_NATIVE_PROBE='isolated', NATIVE32_HEADLESS='gnome-test', GNOME_GAMEPAD='0',
                   GNOME_GPU3D='1' if a.renderer == 'hardware' else '0', GNOME_GPU3D_SKIP_SOFTWARE='1',
                   GNOME_PRESENT_LOG=str(folder / 'presents.csv'), PRESENT_SHOT=str(folder / 'shots' / 's'),
                   PRESENT_SHOT_AT=str(int(launch + 12)), PRESENT_SHOT_COUNT=str(int(a.play // 5)), PRESENT_SHOT_EVERY_MS='5000')
        r = subprocess.run([sys.executable, str(ROOT / 'tools/hidden_run.py'), '--output', str(folder / 'run'),
                            '--timeout', str(int(launch + a.play + 60)), '--',
                            sys.executable, str(ROOT / 'tools/script_probe.py'), str(folder / 'probe'), steps, '--fullscreen'],
                           cwd=ROOT, env=env, capture_output=True, text=True)
        summary = dict(index=index, mission=name, renderer=a.renderer, hidden_run_exit=r.returncode, **analyse(folder, a.renderer))
        (folder / 'summary.json').write_text(json.dumps(summary, indent=2))
        results.append(summary)
        print(f"{tag:12} play={summary['reached_play']!s:5} presents={summary['play_presents']:5} scenes={summary.get('scenes', 0):4} "
              f"fallbacks={summary['fallbacks']:4} faults={summary['faults']} alive={summary['alive']!s:5} {summary['error']}", flush=True)
    (out / 'summary.json').write_text(json.dumps(results, indent=2))
    lines = ['| # | Mission | Renderer | Reached play | Play presents | Fallbacks | Faults | Alive | Result |', '|---|---|---|---|---|---|---|---|---|']
    for s in results:
        lines.append(f"| {s['index']} | {s['mission']} | {s['renderer']} | {'yes' if s['reached_play'] else 'no'} | {s['play_presents']} | "
                     f"{s['fallbacks']} | {s['faults']} | {'yes' if s['alive'] else 'no'} | {s['error'] or 'pass'} |")
    (out / 'coverage.md').write_text('\n'.join(lines) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
