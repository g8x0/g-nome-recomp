"""Frame-checksum regression gate, ported from the owner's FFMQ wsframes.py idea
(per-present CRC logs from SNESRECOMP_PRESENT_LOG compared to a baseline).

G-Nome is NOT deterministic in gameplay (its scripts run on real time): two
identical scripted runs share only ~3 of ~680 3D draw-stream CRCs, while the
front end (intro, menus, briefing; ~188 presents) matches present for present
apart from a couple of frames. Measured 2026-12-12, claude-plog-A/B. So the
gate checks three different things:

  front end   frame_crc of each present before gameplay, against a baseline,
              with a tolerance measured from TWO baseline runs (their own
              disagreement), never a guess.
  gameplay    invariants that held in every good run: no fallback polygons,
              no 2D-only (sky-only) present once 3D gameplay has begun. These
              do not depend on timing, so they FAIL the gate on any machine.

The probe's input is on the wall clock. On a busy machine (measured
2026-12-12: 99% CPU from other processes) the game stalls for seconds, the
probe's clicks land on other screens and the run takes another path through
the menus. A run with more long present gaps than the baseline is therefore
INCONCLUSIVE for the front end (its stalls are printed), never a FAIL. The
front end is compared as a set: frames the baseline runs never showed, with
the tolerance measured between the two baseline runs.
              Also no one-present dark flash during gameplay (luma down >40
              for one present between two matching neighbours): the 2026-12-12
              black-windshield repaint bug, now fixed (HANDOFF session 4).
  anomalies   reported, not failed: other one-present luma spikes (flicker),
              mid-scene 'held' presents, the long gaps with timestamps.

Usage (all runs on the private test desktop via hidden_run.py):
  python tools/frame_gate.py run <out_dir> [--renderer hardware|original]
  python tools/frame_gate.py scan <presents.csv>
  python tools/frame_gate.py record <baseline.json> <runA.csv> <runB.csv>
  python tools/frame_gate.py check <baseline.json> <presents.csv>
  python tools/frame_gate.py gate [--renderer ...]   # run + check against .local/frame-gate/<renderer>.json
Exit codes: 0 pass, 1 FAIL, 3 INCONCLUSIVE (machine stalled; rerun when it is idle).
The CSV comes from GNOME_PRESENT_LOG (native/rw_gpu_live.c).
"""
import csv
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAP_MS = 250


def load(path):
    rows = list(csv.DictReader(open(path, newline='')))
    for r in rows:
        for k in ('present', 'ms', 'scene', 'state', 'polys', 'fallbacks'):
            r[k] = int(r[k])
        r['luma'] = float(r['luma'])
    return rows


def gameplay_start(rows):
    """First present of 3D gameplay: a new scene (Hardware 3D) or render state 1
    (Original renderer, which has no scene kind)."""
    for i, r in enumerate(rows):
        if r['kind'] == 'scene' or (r['kind'] == 'sw' and r['state'] == 1):
            return i
    return len(rows)


def summarize(rows):
    g = gameplay_start(rows)
    play = rows[g:]
    gaps = [(rows[i]['ms'], rows[i]['ms'] - rows[i - 1]['ms']) for i in range(1, len(rows))
            if rows[i]['ms'] - rows[i - 1]['ms'] > GAP_MS]
    sky_only = [r['present'] for r in play if r['kind'] == '2d' and r['state'] != 0]
    held = [r['present'] for r in rows if r['kind'] == 'held']
    spikes = []
    for i in range(1, len(rows) - 1):
        a, b, c = rows[i - 1]['luma'], rows[i]['luma'], rows[i + 1]['luma']
        if abs(a - c) < 2 and abs(b - a) > 12 and abs(b - c) > 12:
            spikes.append((rows[i]['present'], rows[i]['ms'], round(b - (a + c) / 2, 1)))
    start = rows[g]['present'] if g < len(rows) else 1 << 30
    flashes = [x for x in spikes if x[0] >= start and x[2] < -40]   # one dark present during gameplay
    return dict(presents=len(rows), gameplay_start=g, flashes=flashes, front=[r['frame_crc'] for r in rows[:g]],
                fallbacks=sum(r['fallbacks'] for r in rows), sky_only=sky_only, held=held,
                gaps=gaps, spikes=spikes, renderer='original' if rows and rows[0]['kind'] == 'sw' else 'hardware')


def cmd_scan(path):
    s = summarize(load(path))
    print(f"{path}: {s['presents']} presents, renderer {s['renderer']}, gameplay from present {s['gameplay_start']}")
    print(f"  fallback polygons: {s['fallbacks']}")
    print(f"  2D-only presents during gameplay (sky-only flicker): {len(s['sky_only'])} {s['sky_only'][:12]}")
    print(f"  mid-scene presents held: {len(s['held'])}")
    print(f"  gaps over {GAP_MS} ms: {len(s['gaps'])} " + ' '.join(f'{ms}ms(+{d})' for ms, d in s['gaps'][:12]))
    print(f"  one-present luma spikes: {len(s['spikes'])} " + ' '.join(f'#{p}@{ms}ms({d:+})' for p, ms, d in s['spikes'][:8]))
    return 0


def cmd_record(base, a, b):
    sa, sb = summarize(load(a)), summarize(load(b))
    if sa['renderer'] != sb['renderer']:
        raise SystemExit('the two runs used different renderers')
    for s, n in ((sa, a), (sb, b)):
        if s['fallbacks'] or s['sky_only']:
            raise SystemExit(f'{n} itself fails the invariants (fallbacks {s["fallbacks"]}, sky-only {len(s["sky_only"])}): not a baseline')
    noise = max(len(novel(sa['front'], set(sb['front']))), len(novel(sb['front'], set(sa['front']))))
    data = dict(renderer=sa['renderer'], front_known=sorted(set(sa['front']) | set(sb['front'])), front_novel_noise=noise,
                presents=[min(sa['presents'], sb['presents']), max(sa['presents'], sb['presents'])],
                gaps_max=max(len(sa['gaps']), len(sb['gaps'])),
                gap_ms_max=max(sum(d for _, d in sa['gaps']), sum(d for _, d in sb['gaps'])), runs=[str(a), str(b)])
    Path(base).parent.mkdir(parents=True, exist_ok=True)
    Path(base).write_text(json.dumps(data, indent=1), encoding='utf-8')
    print(f'recorded {base}: {len(data["front_known"])} known front-end frames, measured noise {noise} novel, '
          f'{data["presents"][0]}-{data["presents"][1]} presents, up to {data["gaps_max"]} long gaps')
    return 0


def novel(front, known):
    return [c for c in dict.fromkeys(front) if c not in known]


def cmd_check(base, path):
    b = json.loads(Path(base).read_text(encoding='utf-8'))
    s = summarize(load(path))
    fails, unsure = [], []
    if s['renderer'] != b['renderer']:
        fails.append(f"renderer {s['renderer']} but baseline is {b['renderer']}")
    # Hard invariants: independent of timing and machine load.
    if s['fallbacks']:
        fails.append(f'{s["fallbacks"]} fallback polygons')
    if s['flashes']:
        fails.append(f'{len(s["flashes"])} one-present dark flashes during gameplay: '
                     + ' '.join(f'#{p}@{ms}ms({d:+})' for p, ms, d in s['flashes'][:6]))
    if s['sky_only']:
        fails.append(f'{len(s["sky_only"])} 2D-only presents during gameplay, first {s["sky_only"][:6]}')
    # Front end: only judged when the machine did not stall more than the baseline did.
    new = novel(s['front'], set(b['front_known']))
    allowed = 2 * b['front_novel_noise'] + 2   # twice what the two baseline runs disagreed by, plus 2
    stall_ms = sum(d for _, d in s['gaps'])
    stalled = len(s['gaps']) > b['gaps_max'] + 2 or stall_ms > b['gap_ms_max'] + 2000
    if stalled:
        unsure.append(f'machine stalled: {len(s["gaps"])} gaps over {GAP_MS} ms, {stall_ms} ms in all (baseline up to {b["gaps_max"]}, {b["gap_ms_max"]} ms): '
                      + ' '.join(f'{ms}ms(+{d})' for ms, d in s['gaps'][:10]))
    elif len(new) > allowed:
        fails.append(f'front end: {len(new)} frames the baseline never showed (allowed {allowed}); first presents '
                     + str([i for i, c in enumerate(s['front']) if c in set(new)][:8]))
    status = 'FAIL' if fails else 'INCONCLUSIVE' if unsure else 'pass'
    print(f"frame gate {status}: {path} vs {base}: front end {len(new)} novel frames (allowed {allowed}), "
          f"fallbacks {s['fallbacks']}, sky-only {len(s['sky_only'])}, dark flashes {len(s['flashes'])}, gaps {len(s['gaps'])}, presents {s['presents']}, "
          f"luma spikes {len(s['spikes'])} (reported only)")
    for f in fails:
        print('  - ' + f)
    for u in unsure:
        print('  ? ' + u)
    return 1 if fails else 3 if unsure else 0


def cmd_run(out, renderer='hardware'):
    out = Path(out).resolve()
    if out.exists():
        raise SystemExit(f'{out} exists; give a new folder')
    out.mkdir(parents=True)
    csv_path = out / 'presents.csv'
    env = os.environ.copy()
    env.update(PCRECOMP_MUTE='1', GNOME_NATIVE_PROBE='isolated', NATIVE32_HEADLESS='gnome-test',
               GNOME_GPU3D='1' if renderer == 'hardware' else '0', GNOME_GPU3D_SKIP_SOFTWARE='1',
               GNOME_PRESENT_LOG=str(csv_path), GNOME_GAMEPAD='0')
    for k in ('PRESENT_SHOT', 'GNOME_BOT_FEED', 'GNOME_PAD_SIM'):
        env.pop(k, None)
    r = subprocess.run([sys.executable, str(ROOT / 'tools/hidden_run.py'), '--output', str(out / 'run'), '--timeout', '150', '--',
                        sys.executable, str(ROOT / 'tools/native_probe.py'), str(out / 'probe'),
                        '--fullscreen', '--mission-flow', '--showcase'], cwd=ROOT, env=env)
    if not csv_path.exists():
        raise SystemExit(f'no present log was written (hidden_run exit {r.returncode})')
    print(f'wrote {csv_path}')
    return csv_path


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    c = argv[1]
    renderer = argv[argv.index('--renderer') + 1] if '--renderer' in argv else 'hardware'
    if c == 'scan':
        return cmd_scan(argv[2])
    if c == 'record':
        return cmd_record(argv[2], argv[3], argv[4])
    if c == 'check':
        return cmd_check(argv[2], argv[3])
    if c == 'run':
        cmd_run(argv[2], renderer)
        return 0
    if c == 'gate':
        base = ROOT / '.local/frame-gate' / f'{renderer}.json'
        if not base.exists():
            raise SystemExit(f'no baseline {base}: run twice with "run", then "record"')
        n = 1
        while (ROOT / '.local/frame-gate/runs' / f'{renderer}-{n}').exists():
            n += 1
        return cmd_check(base, cmd_run(ROOT / '.local/frame-gate/runs' / f'{renderer}-{n}', renderer))
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
