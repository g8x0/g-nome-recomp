"""Scripted G-Nome session for reaching any menu, mission or mode. Run through hidden_run.py only.

Usage: python tools/script_probe.py <output> <script> [game args...]

<script> is a file, or inline steps separated by ';'. Each step is "<seconds> <action> [args]",
timed from when the game window first appears (not from launch, so a slow start under load
does not shift input into the wrong screen):

    3 key space           press and release a key (name or VK number)
    5 down ctrl / up ctrl hold / release a key (the game polls held keys via GetKeyState)
    6 type Redtop Trod    WM_CHAR for each character
    8 click 163 455       left click at game coordinates (640x480, letterboxed like the window)
    8 dclick 163 455      double click there
    1 activate            WM_ACTIVATEAPP + WM_ACTIVATE (sent automatically at 1, 4 and 8 s)
    20 deactivate         WM_ACTIVATE/WM_ACTIVATEAPP off + WM_KILLFOCUS, as when the player clicks another window
    9 mouse 40 -10        in play with GNOME_MOUSELOOK=1: move the mouse by (40, -10) raw counts
    9 shot menu           the game's composited 640x480 frame -> <output>/run/shot-<n>.bmp, n in order
    60 end                stop (otherwise the session ends 5 s after the last step)
    70 aim 90             in play: for 90 s, steer by the HUD and fire (see aim_step; needs
                          PRESENT_SHOT with a short PRESENT_SHOT_EVERY_MS, as net_duo sets)

Writes <output>/steps.json with what was sent when, and <output>/shots/<n>-<name>.png.
Environment is passed through (GNOME_GPU3D, PRESENT_SHOT..., GNOME_USER_DATA defaults to
<output>/profile).
"""
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import subprocess
import sys
import time

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native_probe import windows  # noqa: E402

U = C.WinDLL('user32', use_last_error=True)
U.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
U.GetClientRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
U.GetWindowRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
KEYS = {'space': 0x20, 'enter': 0x0D, 'return': 0x0D, 'esc': 0x1B, 'escape': 0x1B, 'tab': 0x09, 'back': 0x08,
        'ctrl': 0x11, 'shift': 0x10, 'alt': 0x12, 'up': 0x26, 'down': 0x28, 'left': 0x25, 'right': 0x27,
        'pause': 0x13, 'plus': 0x6B, 'minus': 0x6D, 'home': 0x24, 'end': 0x23, 'pgup': 0x21, 'pgdn': 0x22,
        'insert': 0x2D, 'delete': 0x2E, **{f'f{n}': 0x6F + n for n in range(1, 13)}}


def vk(name):
    name = name.lower()
    if name in KEYS: return KEYS[name]
    if len(name) == 1: return ord(name.upper())
    return int(name, 0)


CHILD = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
U.EnumChildWindows.argtypes = [W.HWND, CHILD, W.LPARAM]


def children(hwnd):
    """Child controls of the game window (class, text, visible, client rect origin and size)."""
    rows = []

    @CHILD
    def cb(child, _):
        text = C.create_unicode_buffer(256); cls = C.create_unicode_buffer(128)
        U.GetWindowTextW(child, text, 256); U.GetClassNameW(child, cls, 128)
        r = W.RECT(); U.GetWindowRect(child, C.byref(r))
        rows.append(f"{cls.value}:{text.value}:{'v' if U.IsWindowVisible(child) else 'h'}:{r.right - r.left}x{r.bottom - r.top}")
        return True
    U.EnumChildWindows(hwnd, cb, 0)
    return rows


def owner(hwnd):
    """The process that owns a window: with two games on one desktop (multiplayer tests), each
    session must drive its own."""
    pid = W.DWORD(); U.GetWindowThreadProcessId(W.HWND(hwnd), C.byref(pid)); return pid.value


class ENTRY(C.Structure):
    _fields_ = [('size', W.DWORD), ('usage', W.DWORD), ('pid', W.DWORD), ('heap', C.c_size_t), ('module', W.DWORD),
                ('threads', W.DWORD), ('parent', W.DWORD), ('prio', C.c_long), ('flags', W.DWORD), ('exe', W.WCHAR * 260)]


def tree(root):
    """root and every process descended from it (the game window lives in a child process)."""
    K = C.WinDLL('kernel32', use_last_error=True)
    K.CreateToolhelp32Snapshot.restype = W.HANDLE
    snap = K.CreateToolhelp32Snapshot(2, 0); links = []
    e = ENTRY(); e.size = C.sizeof(ENTRY); ok = K.Process32FirstW(snap, C.byref(e))
    while ok:
        links.append((e.pid, e.parent)); ok = K.Process32NextW(snap, C.byref(e))
    K.CloseHandle(snap)
    found = {root}; grew = True
    while grew:
        grew = False
        for pid, parent in links:
            if parent in found and pid not in found: found.add(pid); grew = True
    return found


def latest_view(frames):
    """The newest present shot as a 640x480 RGB array in game coordinates, or None."""
    import numpy as np
    shots = sorted(frames.glob('*.bmp'), key=lambda f: f.stat().st_mtime)
    for shot in reversed(shots[-2:]):   # the newest may still be being written
        try:
            im = Image.open(shot); im.load()
        except Exception:
            continue
        w, h = im.size; sc = min(w / 640, h / 480); x, y = (w - 640 * sc) / 2, (h - 480 * sc) / 2
        im = im.convert('RGB').crop((round(x), round(y), round(x + 640 * sc), round(y + 480 * sc))).resize((640, 480), Image.NEAREST)
        return shot.name, np.asarray(im).astype(int)
    return None


def read_hud(px):
    """What the cockpit HUD says about the target: the red enemy bracket's centre x (its two
    tallest red columns are the [ ] sides; the range text beside it is shorter), and the yellow
    off-screen arrow at either edge of the windshield."""
    import numpy as np
    r, g, b = px[..., 0], px[..., 1], px[..., 2]
    red = (r > 200) & (g < 25) & (b < 12)       # the bracket's pure red; red textures (roofs) carry green
    red[:75] = False; red[300:] = False        # windshield only: not the weapon lights above it
    # The target bracket is [ ]: two red verticals of the same height, each with a short serif
    # turning inward at the top and bottom. Pure red also appears in textures (the Union base),
    # so require that shape, not just the colour.
    runs = []
    for x in np.nonzero(red.sum(axis=0) >= 5)[0]:
        col = red[:, x]; y = 0
        while y < 480:
            if col[y]:
                top = y
                while y < 480 and col[y]: y += 1
                if y - top >= 5: runs.append((int(x), top, y - 1))
            y += 1
    def serif(x, top, bottom, step):
        xs = [x + step * d for d in (1, 2)]
        return all(0 <= v < 640 and (red[top, v] or red[top + 1, v]) and (red[bottom, v] or red[bottom - 1, v]) for v in xs)
    bracket, best = None, 0
    for x1, t1, b1 in runs:
        if not serif(x1, t1, b1, 1): continue
        for x2, t2, b2 in runs:
            if 6 <= x2 - x1 <= 160 and abs(t1 - t2) <= 2 and abs(b1 - b2) <= 2 and serif(x2, t2, b2, -1) and b1 - t1 > best \
                    and red[t1 + 2:b1 - 1, x1 + 3:x2 - 2].mean() < 0.15:   # hollow, not an explosion
                bracket, best = (x1 + x2) / 2, b1 - t1
    yellow = (r > 200) & (g > 190) & (b < 80)
    left = int(yellow[150:300, 0:40].sum()); right = int(yellow[150:300, 600:640].sum())
    return bracket, left, right


def parse(text):
    steps = []
    for raw in text.replace('\n', ';').split(';'):
        raw = raw.strip()
        if not raw or raw.startswith('#'): continue
        when, action, *rest = raw.split(' ', 2)
        steps.append((float(when), action, rest[0] if rest else ''))
    return sorted(steps, key=lambda s: s[0])


def main():
    if os.environ.get('GNOME_NATIVE_PROBE') != 'isolated':
        raise SystemExit('Run via hidden_run with GNOME_NATIVE_PROBE=isolated')
    root = Path(__file__).resolve().parents[1]
    output = Path(sys.argv[1]).resolve(); output.mkdir(parents=True, exist_ok=True)
    script = Path(sys.argv[2]).read_text(encoding='utf-8') if Path(sys.argv[2]).is_file() else sys.argv[2]
    # Like native_probe: the game ignores the mouse until it is told it is the active app
    # (WM_ACTIVATEAPP + WM_ACTIVATE); a hidden desktop never activates it by itself.
    steps = parse('1 activate; 4 activate; 8 activate;' + script)
    evidence = output / 'run'; evidence.mkdir(exist_ok=True)
    cmd = [os.environ.get('GNOME_PROBE_EXE') or str(root / 'build/native-ninja/GNomeNative.exe'), '--game-dir', str(root / '.local/native-original'),
           '--map-dir', str(root / '.local/rebased'), '--evidence', str(evidence), *sys.argv[3:]]
    env = os.environ.copy(); env.setdefault('GNOME_USER_DATA', str(output / 'profile'))
    # Test runs are silent unless asked (PCRECOMP_MUTE=0 to hear one): the game no longer leaves its mixer level
    # at 0 between runs, so an unmuted test plays aloud on the owner's speakers.
    if not env.get('PCRECOMP_MUTE'): env['PCRECOMP_MUTE'] = '1'
    log, shots = [], []
    end = max((s[0] for s in steps), default=0) + 5
    end = next((s[0] for s in steps if s[1] == 'end'), end)
    alive = False
    with (output / 'native.log').open('w') as out:
        if env.get('GNOME_PROBE_NO_STDIO'):   # as the launcher starts it: no standard handles at all (runtime.log only)
            si = subprocess.STARTUPINFO(); si.dwFlags |= subprocess.STARTF_USESTDHANDLES
            proc = subprocess.Popen(cmd, cwd=root, env=env, startupinfo=si, close_fds=True)
        else:
            proc = subprocess.Popen(cmd, cwd=root, stdout=out, stderr=out, env=env)
        try:
            start, hwnd, index = None, None, 0
            deadline = time.monotonic() + 90
            while proc.poll() is None and hwnd is None and time.monotonic() < deadline:
                hwnd = next((r['hwnd'] for r in windows() if r['cls'] == 'VIEW_CLASS' and owner(r['hwnd']) in tree(proc.pid)), None)
                time.sleep(0.1)
            if hwnd is None: raise SystemExit('The game window never appeared.')
            start = time.monotonic()

            def post(message, wparam, lparam):
                U.PostMessageW(hwnd, message, wparam, lparam)

            def key(code, down):
                post(0x8047, code, 1 if down else 0)
                post(0x100 if down else 0x101, code, 1 if down else 0xC0000001)

            while index < len(steps) and proc.poll() is None:
                when, action, arg = steps[index]
                now = time.monotonic() - start
                if now < when:
                    time.sleep(min(0.05, when - now)); continue
                index += 1
                if action == 'end': break
                if action == 'activate': post(0x1C, 1, 0); post(0x06, 1, 0)
                elif action == 'deactivate': post(0x06, 0, 0); post(0x1C, 0, 0); post(0x08, 0, 0)  # WM_ACTIVATE off, WM_ACTIVATEAPP off, WM_KILLFOCUS
                elif action == 'key': key(vk(arg), True); time.sleep(0.08); key(vk(arg), False)
                elif action == 'mouse': dx, dy = map(int, arg.split()); post(0x8049, dx & 0xFFFFFFFF, dy & 0xFFFFFFFF)
                elif action == 'down': key(vk(arg), True)
                elif action == 'up': key(vk(arg), False)
                elif action == 'type':
                    for ch in arg: post(0x102, ord(ch), 1); time.sleep(0.03)
                elif action in ('click', 'dclick'):
                    x, y = map(int, arg.split())
                    r = W.RECT(); U.GetClientRect(hwnd, C.byref(r)); cw, ch = r.right, r.bottom
                    if os.environ.get('GNOME_ASPECT', '').lower() == 'stretch':   # the picture fills the window
                        px = round(x * cw / 640); py = round(y * ch / 480)
                    else:
                        scale = min(cw / 640, ch / 480)
                        px = round((cw - 640 * scale) / 2 + x * scale); py = round((ch - 480 * scale) / 2 + y * scale)
                    lp = (py << 16) | px
                    post(0x200, 0, lp); post(0x201, 1, lp); time.sleep(0.05); post(0x202, 0, lp)
                    if action == 'dclick':   # as Windows sends one: down, up, WM_LBUTTONDBLCLK, up
                        time.sleep(0.05); post(0x203, 1, lp); time.sleep(0.05); post(0x202, 0, lp)
                elif action == 'aim':
                    # Closed loop: turn toward the enemy bracket (or the edge arrow), full throttle
                    # once facing it, and fire weapon 1 (weapon 2 now and then) while it is centred.
                    frames = Path(os.environ['PRESENT_SHOT']).parent
                    stop = time.monotonic() + float(arg or 60); seen = None; throttle = False; last_e = 0; searches = 0; last_plus = 0; history = []; unstuck = 0
                    with (output / 'aim.jsonl').open('a') as trace:
                        while time.monotonic() < stop and proc.poll() is None:
                            view = latest_view(frames)
                            if not view or view[0] == seen: time.sleep(0.05); continue
                            seen = view[0]; bracket, left, right = read_hud(view[1]); move = ''
                            # Stuck on terrain (the view hardly changes while advancing): turn aside, walk clear.
                            now = time.monotonic(); history.append((now, view[1][90:290:4, 40:600:4]))
                            while history and now - history[0][0] > 4: history.pop(0)
                            if throttle and len(history) > 4 and now - history[0][0] > 3.5 and abs(history[-1][1] - history[0][1]).mean() < 6:
                                side = vk('right' if unstuck % 2 == 0 else 'left'); unstuck += 1
                                key(side, True); time.sleep(0.9); key(side, False)
                                key(vk('plus'), True); time.sleep(3.0); key(vk('plus'), False)
                                time.sleep(2.0); history.clear(); move = 'unstick'
                                trace.write(json.dumps(dict(at=round(time.monotonic() - start, 2), frame=seen, move=move)) + '\n'); continue
                            if bracket is not None:
                                off = bracket - 320
                                if abs(off) > 18:
                                    turn = vk('left' if off < 0 else 'right'); hold = min(0.6, 0.05 + abs(off) / 900)
                                    key(turn, True); time.sleep(hold); key(turn, False); move = f'turn {"L" if off < 0 else "R"} {hold:.2f}'
                                else:
                                    # Close in: weapons fall short at long range. The game reads throttle from a
                                    # held key each frame, so a tap does nothing; hold + (2 s first, then 0.6 s).
                                    if time.monotonic() - last_plus > 3:
                                        key(vk('plus'), True); time.sleep(0.6 if throttle else 2.0); key(vk('plus'), False)
                                        throttle = True; last_plus = time.monotonic()
                                    k = '2' if int(time.monotonic()) % 7 == 0 else '1'
                                    key(vk(k), True); time.sleep(0.08); key(vk(k), False); move = f'fire {k}'
                            elif left or right:
                                turn = vk('left' if left >= right else 'right')
                                key(turn, True); time.sleep(0.35); key(turn, False); move = 'arrow ' + ('L' if left >= right else 'R')
                            else:
                                if time.monotonic() - last_e > 2:
                                    key(vk('e'), True); time.sleep(0.08); key(vk('e'), False); last_e = time.monotonic()
                                searches += 1
                                if searches % 15 == 0:   # nothing in range: walk on, so the enemy comes within targeting range
                                    key(vk('plus'), True); time.sleep(0.8); key(vk('plus'), False)
                                key(vk('left'), True); time.sleep(0.25); key(vk('left'), False); move = 'search'
                            trace.write(json.dumps(dict(at=round(time.monotonic() - start, 2), frame=seen, bracket=bracket, left=left, right=right, move=move)) + '\n')
                elif action == 'shot':
                    shots.append(arg or str(len(shots))); post(0x8048, len(shots), 0)
                else:
                    raise SystemExit(f'Unknown action {action!r}')
                log.append(dict(at=round(time.monotonic() - start, 2), tick=C.windll.kernel32.GetTickCount(), planned=when, action=action, arg=arg,
                                windows=sorted({f"{r['cls']}:{r['title']}" for r in windows() if r['cls'] not in ('IME', 'MSCTFIME UI', 'CiceroUIWndFrame')}),
                                children=children(hwnd)))
            while proc.poll() is None and time.monotonic() - start < end:
                time.sleep(0.2)
        finally:
            (output / 'steps.json').write_text(json.dumps(log, indent=2))
            alive = proc.poll() is None   # still running when the script ended (exit code 1 below is then our taskkill)
            if proc.poll() is None:
                subprocess.run(['taskkill', '/PID', str(proc.pid), '/T', '/F'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            proc.wait(timeout=10)
    folder = output / 'shots'; folder.mkdir(exist_ok=True)
    for n, name in enumerate(shots, 1):
        bmp = evidence / f'phase-{n}.bmp'
        if bmp.is_file(): Image.open(bmp).save(folder / f'{n:02d}-{name}.png')
    print(json.dumps(dict(steps=len(log), shots=len(list(folder.glob('*.png'))), returncode=proc.returncode, ran_to_end=alive)))


if __name__ == '__main__':
    main()
