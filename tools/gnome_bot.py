"""Closed-loop combat bot for hardware-mode tests. Run ONLY through hidden_run.py.

It starts mission 1 exactly like native_probe.py --mission-flow, then aims with
what the GPU adapter publishes in shared memory Local\\GNomeBotFeed (enable with
GNOME_BOT_FEED=1; see native/rw_gpu_live.c): the screen centroid of polygons
with team-colour (multi-frame) textures, i.e. other units. It pulses the turn
keys toward that point, tilts the gun to match, and fires when lined up.
Input goes only to the test instance on the private desktop, through the probe
hooks (WM_APP+0x47 held keys) plus ordinary key messages.

Usage: hidden_run.py --output X-run --timeout 140 -- python tools/gnome_bot.py X
       [--seconds 110] [--evidence-dir X] [extra game args...]
"""
import ctypes as C
import json
import mmap
import os
from pathlib import Path
import struct
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native_probe import U, W, windows  # noqa: E402

CROSS = (322.0, 240.0)          # mission-1 HAWC sight in 640x480 game coordinates (measured)

def sight(f):
    # Measured from captures: the sight is at the 3D view's horizontal centre and
    # near y=240 in both vehicles seen so far (HAWC 576x270 view: 240; the
    # full-width 640x264 vehicle: about 247).
    if f['vw'] > 0: return (f['vx'] + f['vw']/2, 240.0 if f['vw'] < 600 else 247.0)
    return CROSS
VK = dict(left=0x25, up=0x26, right=0x27, down=0x28, plus=0x6B, minus=0x6D, w1=0x31, w2=0x32, enter=13, space=32, n=0x4E)
FEED = struct.Struct('<6I8f4i')   # seq frame state units sprites polys cx cy x0 y0 x1 y1 area depth vx vy vw vh

def key(hwnd, vk, down):
    U.PostMessageW(hwnd, 0x8047, vk, 1 if down else 0)
    U.PostMessageW(hwnd, 0x100 if down else 0x101, vk, 1 if down else 0xC0000001)

def click(hwnd, x, y):
    r = W.RECT(); U.GetClientRect(hwnd, C.byref(r)); cw, ch = r.right, r.bottom
    s = min(cw/640, ch/480); px = round((cw-640*s)/2+x*s); py = round((ch-480*s)/2+y*s); lp = (py << 16) | px
    U.PostMessageW(hwnd, 0x200, 0, lp); U.PostMessageW(hwnd, 0x201, 1, lp); U.PostMessageW(hwnd, 0x202, 0, lp)

class Feed:
    def __init__(self): self.m = None
    def read(self):
        if self.m is None:
            try: self.m = mmap.mmap(-1, FEED.size, tagname='Local\\GNomeBotFeed', access=mmap.ACCESS_READ)
            except OSError: return None
        for _ in range(5):
            raw = self.m[:FEED.size]; v = FEED.unpack(raw)
            if v[0] % 2: continue
            if FEED.unpack(self.m[:FEED.size])[0] == v[0]:
                return dict(zip('seq frame state units sprites polys cx cy x0 y0 x1 y1 area depth vx vy vw vh'.split(), v))
        return None

def main():
    if os.environ.get('GNOME_NATIVE_PROBE') != 'isolated':
        raise SystemExit('Run via hidden_run with GNOME_NATIVE_PROBE=isolated')
    root = Path(__file__).resolve().parents[1]
    out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
    args = sys.argv[2:]; seconds = 110
    if '--seconds' in args: i = args.index('--seconds'); seconds = int(args[i+1]); del args[i:i+2]
    observe = '--observe' in args   # log the feed only; input comes from GNOME_PAD_SIM or nothing
    if observe: args.remove('--observe')
    cmd = [str(root/'build/native-ninja/GNomeNative.exe'), '--game-dir', str(root/'.local/native-original'),
           '--map-dir', str(root/'.local/rebased'), '--evidence', str(out), *args]
    env = os.environ.copy(); env['GNOME_USER_DATA'] = str(out/'profile'); env['GNOME_BOT_FEED'] = '1'
    (out/'profile').mkdir(exist_ok=True)
    log = (out/'bot.log').open('w', buffering=1)
    feed = Feed(); start = time.monotonic(); done = set(); held = {}
    last_fire = 0.0; pulse_until = 0.0; pulse_key = None; settle_until = 0.0
    stats = dict(fired=0, aligned_ticks=0, seen_ticks=0, max_sprites=0, max_area=0.0, lost_after_seen=0)
    seen_once = False
    with (out/'native.log').open('w') as nlog:
        proc = subprocess.Popen(cmd, cwd=root, stdout=nlog, stderr=nlog, env=env)
        try:
            while proc.poll() is None:
                t = time.monotonic() - start
                if t > seconds: break
                view = [r for r in windows() if r['cls'] == 'VIEW_CLASS']
                titled = [r for r in windows() if 'G-Nome' in r['title'] or 'G-NOME' in r['title']]
                def once(tag, cond=True):
                    if cond and tag not in done: done.add(tag); return True
                    return False
                # --- the same start sequence as native_probe.py --mission-flow ---
                for s in (1, 4, 8, 18, 22, 26):
                    if t >= s and view and once(f'act{s}'):
                        h = view[0]['hwnd']; U.PostMessageW(h, 0x1C, 1, 0); U.PostMessageW(h, 0x06, 1, 0); U.PostMessageW(h, 0x0F, 0, 0)
                if t >= 3 and titled and once('skip'):
                    h = titled[0]['hwnd']; U.PostMessageW(h, 0x100, 32, 1); U.PostMessageW(h, 0x101, 32, 0xC0000001)
                if view:
                    h = view[0]['hwnd']
                    if t >= 6 and once('n'): key(h, VK['n'], 1); key(h, VK['n'], 0)
                    if t >= 15 and once('enter'): key(h, VK['enter'], 1); key(h, VK['enter'], 0)
                    for s, xy in {8: (163, 455), 10: (42, 165), 12: (600, 165), 17: (600, 165)}.items():
                        if t >= s and once(f'click{s}'): click(h, *xy)
                    if t >= 20 and once('throttle'): key(h, VK['plus'], 1)
                    if t >= 22 and once('throttle-off'): key(h, VK['plus'], 0)
                    # --- closed loop from 23 s ---
                    if t >= 23:
                        f = feed.read(); now = time.monotonic(); action = ''
                        if pulse_key and now >= pulse_until:
                            key(h, pulse_key, 0); pulse_key = None; settle_until = now + 0.12
                        if observe:
                            if f: log.write(json.dumps({'t': round(t, 2), **{k: (round(v, 1) if isinstance(v, float) else v) for k, v in f.items()}, 'action': 'observe'}) + '\n')
                        elif f and f['state'] in (1, 3):
                            stats['max_sprites'] = max(stats['max_sprites'], f['sprites'])
                            visible = f['units'] > 0 and f['area'] > 2
                            if visible:
                                seen_once = True; stats['seen_ticks'] += 1; stats['max_area'] = max(stats['max_area'], f['area'])
                                cross = sight(f); ex = f['cx'] - cross[0]
                                # aim at the upper body: the centroid sits low on a walker
                                ey = (f['y0'] + 0.4*(f['y1'] - f['y0'])) - cross[1]
                                width = max(8.0, f['x1'] - f['x0'])
                                if not pulse_key and now >= settle_until:
                                    if abs(ex) > max(4.0, width*0.15):
                                        pulse_key = VK['left'] if ex < 0 else VK['right']
                                        ms = min(220, max(90, abs(ex)*3.0)); action = f'turn {"L" if ex < 0 else "R"} {ms:.0f}ms'
                                    elif abs(ey) > 12:
                                        # Up tilts the gun (and view) down, Down tilts it up.
                                        pulse_key = VK['up'] if ey > 0 else VK['down']
                                        ms = min(200, max(80, abs(ey)*2.5)); action = f'tilt {"dn" if ey > 0 else "up"} {ms:.0f}ms'
                                    if pulse_key: key(h, pulse_key, 1); pulse_until = now + ms/1000
                                # keep a firing distance instead of ramming the target
                                # close to firing range (about 40-60 m), then hold there
                                if now - stats.get('t_throttle', 0) > 1.0:
                                    if f['area'] < 2500:
                                        key(h, VK['plus'], 1); time.sleep(0.2); key(h, VK['plus'], 0); stats['t_throttle'] = now; action += ' faster'
                                    elif f['area'] > 7000:
                                        key(h, VK['minus'], 1); time.sleep(0.2); key(h, VK['minus'], 0); stats['t_throttle'] = now; action += ' slower'
                                aligned = abs(ex) <= max(6.0, width*0.3) and abs(ey) <= 25
                                if aligned:
                                    stats['aligned_ticks'] += 1
                                    if now - last_fire > 1.1:
                                        key(h, VK['w1'], 1); time.sleep(0.06); key(h, VK['w1'], 0)
                                        last_fire = now; stats['fired'] += 1; action += ' fire1'
                                    if not held.get('w2'): key(h, VK['w2'], 1); held['w2'] = True; action += ' hold2'
                                elif held.get('w2'): key(h, VK['w2'], 0); held['w2'] = False
                            else:
                                if held.get('w2'): key(h, VK['w2'], 0); held['w2'] = False
                                if seen_once: stats['lost_after_seen'] += 1
                                if not pulse_key and now >= settle_until:
                                    pulse_key = VK['left']; pulse_until = now + 0.35; key(h, pulse_key, 1); action = 'search L'
                            log.write(json.dumps(dict(t=round(t, 2), **{k: (round(v, 1) if isinstance(v, float) else v) for k, v in f.items() if k != 'seq'}, action=action.strip())) + '\n')
                time.sleep(0.05)
        finally:
            terminated = proc.poll() is None
            if terminated: subprocess.run(['taskkill', '/PID', str(proc.pid), '/T', '/F'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            proc.wait(timeout=5)
            (out/'exit.json').write_text(json.dumps(dict(returncode=proc.returncode, terminated_by_probe=terminated, command=cmd, stats=stats), indent=2))

if __name__ == '__main__': main()
