"""Bounded native observer. Run this worker through hidden_run.py only."""
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import subprocess
import sys
import time
from PIL import Image

U = C.WinDLL('user32', use_last_error=True)
G = C.WinDLL('gdi32', use_last_error=True)
U.GetDC.argtypes = [W.HWND]; U.GetDC.restype = W.HDC
U.ReleaseDC.argtypes = [W.HWND, W.HDC]
G.CreateCompatibleDC.argtypes = [W.HDC]; G.CreateCompatibleDC.restype = W.HDC
G.CreateCompatibleBitmap.argtypes = [W.HDC, C.c_int, C.c_int]; G.CreateCompatibleBitmap.restype = W.HBITMAP
G.SelectObject.argtypes = [W.HDC, W.HGDIOBJ]; G.SelectObject.restype = W.HGDIOBJ
G.DeleteObject.argtypes = [W.HGDIOBJ]
G.DeleteDC.argtypes = [W.HDC]
U.PrintWindow.argtypes = [W.HWND, W.HDC, W.UINT]
U.SendMessageTimeoutW.argtypes = [W.HWND,W.UINT,W.WPARAM,W.LPARAM,W.UINT,W.UINT,C.POINTER(C.c_size_t)]
U.GetWindowRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
U.GetClientRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
U.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
class Header(C.Structure):
    _fields_ = [('size', W.DWORD), ('width', W.LONG), ('height', W.LONG), ('planes', W.WORD), ('bits', W.WORD), ('compression', W.DWORD), ('image_size', W.DWORD), ('x', W.LONG), ('y', W.LONG), ('used', W.DWORD), ('important', W.DWORD)]
G.GetDIBits.argtypes = [W.HDC, W.HBITMAP, W.UINT, W.UINT, C.c_void_p, C.c_void_p, W.UINT]
CALLBACK = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
U.EnumWindows.argtypes = [CALLBACK, W.LPARAM]

def windows():
    rows = []
    @CALLBACK
    def cb(hwnd, _):
        text = C.create_unicode_buffer(1024)
        cls = C.create_unicode_buffer(256)
        U.GetWindowTextW(hwnd, text, len(text))
        U.GetClassNameW(hwnd, cls, len(cls))
        if text.value or U.IsWindowVisible(hwnd):
            rect=W.RECT();U.GetClientRect(hwnd,C.byref(rect))
            rows.append(dict(hwnd=int(hwnd), title=text.value, cls=cls.value,client=[rect.right,rect.bottom]))
        return True
    U.EnumWindows(cb, 0)
    return rows

def capture(hwnd, path):
    rect = W.RECT()
    U.GetWindowRect(hwnd, C.byref(rect))
    w, h = rect.right - rect.left, rect.bottom - rect.top
    if not (0 < w < 10000 and 0 < h < 10000): return
    dc = U.GetDC(hwnd); mem = G.CreateCompatibleDC(dc)
    bm = G.CreateCompatibleBitmap(dc, w, h); old = G.SelectObject(mem, bm)
    try:
        result = C.c_size_t()
        U.SendMessageTimeoutW(hwnd, 0x317, mem, 0x1E, 2, 500, C.byref(result))
        G.SelectObject(mem, old)
        header = Header(C.sizeof(Header), w, -h, 1, 32, 0, w*h*4, 0, 0, 0, 0)
        pixels = C.create_string_buffer(w*h*4)
        if G.GetDIBits(mem, bm, 0, h, pixels, C.byref(header), 0):
            Image.frombytes('RGB', (w, h), pixels.raw, 'raw', 'BGRX').save(path)
    finally:
        G.DeleteObject(bm); G.DeleteDC(mem); U.ReleaseDC(hwnd, dc)

def main():
    if os.environ.get('GNOME_NATIVE_PROBE') != 'isolated':
        raise SystemExit('Run via hidden_run with GNOME_NATIVE_PROBE=isolated')
    root = Path(__file__).resolve().parents[1]
    output = Path(sys.argv[1]).resolve(); output.mkdir(parents=True, exist_ok=True)
    mission_flow='--mission-flow' in sys.argv
    exercise_controls='--exercise-controls' in sys.argv
    save_write='--save-write' in sys.argv
    load_save='--load-save' in sys.argv
    intro_only='--intro-only' in sys.argv
    via_companion='--via-companion' in sys.argv
    via_bundle='--via-bundle' in sys.argv
    close_window='--close-window' in sys.argv
    showcase='--showcase' in sys.argv
    pause_only='--pause-only' in sys.argv
    combat='--combat' in sys.argv
    long_combat='--long-combat' in sys.argv
    eject='--eject' in sys.argv
    combat=combat or long_combat
    showcase=showcase or eject
    showcase=showcase or combat
    save_menu='--save-menu' in sys.argv or save_write
    forwarded=[a for a in sys.argv[2:] if a not in ('--mission-flow','--exercise-controls','--save-menu','--save-write','--load-save','--intro-only','--via-companion','--via-bundle','--close-window','--showcase','--pause-only','--combat','--long-combat','--eject')]
    cmd = [str(root/'build/native-ninja/GNomeNative.exe'), '--game-dir', str(root/'.local/native-original'), '--map-dir', str(root/'.local/rebased'), *forwarded]
    if via_companion:cmd=[str(root/'Game/GNome.exe'),'--no-launcher',*forwarded]
    if via_bundle:cmd=[os.environ.get('GNOME_TEST_BUNDLE',str(root/'GNome.exe')),'--no-launcher',*forwarded]
    history = []
    # The cinematic-skip Space goes a fixed time after the game window first appears, not after
    # launch: a slow start under load used to put it before dream.smk opened, and the movie was
    # skipped outright (gate run hardware-9). GNOME_PROBE_SPACE_AFTER overrides the delay and
    # also sends it in --intro-only runs (to reproduce exactly that case).
    space_after=os.environ.get('GNOME_PROBE_SPACE_AFTER')
    space_wanted=not intro_only or space_after is not None
    space_after=int(space_after or 3);window_seen=None;space_sent=False
    test_profile=output/'profile';test_profile.mkdir(exist_ok=True)
    environment=os.environ.copy();environment['GNOME_USER_DATA']=str(test_profile)
    with (output/'native.log').open('w') as log:
        proc = subprocess.Popen(cmd, cwd=root, stdout=log, stderr=log,env=environment)
        try:
            for second in range(95 if long_combat else 70 if eject else 47 if exercise_controls or showcase else 35 if save_write else 30 if save_menu else 35 if mission_flow else 22):
                time.sleep(1)
                rows = windows(); history.append(dict(second=second+1, windows=rows))
                (output/'windows.json').write_text(json.dumps(history, indent=2))
                for row in rows:
                    if row['cls']=='VIEW_CLASS' and second in (5,10,15,20,22,24,28,32,34,36,37,40,44):
                        U.PostMessageW(row['hwnd'],0x8048,second,0)
                    if row['cls'] == 'VIEW_CLASS' and second in (1, 4, 8, 18, 22, 26):
                        U.PostMessageW(row['hwnd'], 0x1C, 1, 0)
                        U.PostMessageW(row['hwnd'], 0x06, 1, 0)
                        # GNOME_PROBE_SKIP_PAINT=1: no synthetic WM_PAINT (it makes the game
                        # repaint the whole screen; see HANDOFF "black windshield").
                        if not os.environ.get('GNOME_PROBE_SKIP_PAINT'):
                            U.PostMessageW(row['hwnd'], 0x0F, 0, 0)
                    # GNOME_PROBE_INVALIDATE_AT=s,s: a real invalidation, as when Windows
                    # uncovers the window (InvalidateRect, whole client area).
                    if row['cls'] == 'VIEW_CLASS' and str(second) in os.environ.get('GNOME_PROBE_INVALIDATE_AT','').split(','):
                        if os.environ.get('GNOME_PROBE_INVALIDATE_ACTIVATE'):
                            U.PostMessageW(row['hwnd'], 0x1C, 1, 0)
                            U.PostMessageW(row['hwnd'], 0x06, 1, 0)
                        U.InvalidateRect(row['hwnd'], None, 0)
                if second in (5, 10, 15):
                    for row in rows:
                        capture(row['hwnd'], output/f'window-{second+1}-{row["hwnd"]}.png')
                if window_seen is None and any(row['cls']=='VIEW_CLASS' for row in rows):window_seen=second
                if space_wanted and not space_sent and window_seen is not None and second>=window_seen+space_after:
                    space_sent=True
                    (output/'space.json').write_text(json.dumps(dict(window_seen=window_seen+1,sent_at=second+1)))
                    for row in rows:
                        if 'G-Nome' in row['title'] or 'G-NOME' in row['title']:
                            # The supplied README documents Space as cinematic skip.
                            U.PostMessageW(row['hwnd'], 0x100, 32, 1)
                            U.PostMessageW(row['hwnd'], 0x101, 32, 0xC0000001)
                if close_window:
                    for row in rows:
                        if row['cls'] != 'VIEW_CLASS': continue
                        if second == 12: U.PostMessageW(row['hwnd'],0x10,0,0)
                        if second == 14:
                            U.PostMessageW(row['hwnd'],0x100,0x59,1)
                            U.PostMessageW(row['hwnd'],0x101,0x59,0xC0000001)
                if mission_flow:
                    for row in rows:
                        if row['cls']!='VIEW_CLASS': continue
                        hwnd=row['hwnd']
                        if pause_only and second in (22,27):
                            U.PostMessageW(hwnd,0x8047,0x13,1);U.PostMessageW(hwnd,0x100,0x13,1)
                            U.PostMessageW(hwnd,0x8047,0x13,0);U.PostMessageW(hwnd,0x101,0x13,0xC0000001)
                        if showcase:
                            # Default map: +/- is throttle; Up/Down tilts the gun.
                            for key,down in {20:[(0x6B,1)],22:[(0x6B,0)],41:[(0x6D,1)],43:[(0x6D,0)]}.get(second,[]):
                                U.PostMessageW(hwnd,0x8047,key,down)
                                U.PostMessageW(hwnd,0x100 if down else 0x101,key,1 if down else 0xC0000001)
                        if long_combat and second in (29,30):
                            # The walker crosses just left of the sight: one second of Left.
                            U.PostMessageW(hwnd,0x8047,0x25,1 if second==29 else 0)
                            U.PostMessageW(hwnd,0x100 if second==29 else 0x101,0x25,1 if second==29 else 0xC0000001)
                        if long_combat and 22<=second<=88:
                            # Tap weapon 1 every 2 s for full-charge shots while the walker
                            # crosses the sight (about 24-40 s on the showcase approach).
                            for key,down in {0:[(0x31,1)],1:[(0x31,0)]}.get(second%2,[]):
                                U.PostMessageW(hwnd,0x8047,key,down)
                                U.PostMessageW(hwnd,0x100 if down else 0x101,key,1 if down else 0xC0000001)
                        if eject:
                            # Default map: Backspace is action 27 (script 1942). Eject at 30 s,
                            # then walk forward with Up held 34-44 s and turn left 46-48 s.
                            for key,down in {30:[(0x08,1)],31:[(0x08,0)],34:[(0x26,1)],44:[(0x26,0)],46:[(0x25,1)],48:[(0x25,0)]}.get(second,[]):
                                U.PostMessageW(hwnd,0x8047,key,down)
                                U.PostMessageW(hwnd,0x100 if down else 0x101,key,1 if down else 0xC0000001)
                        if combat and not long_combat and 26<=second<=40:
                            # Default map: held keys 1-4 fire mounts 1-4 (Space only skips
                            # cinematics, per README.TXT). Tap 1 for full-charge energy
                            # shots, then hold 2 for a stream.
                            for key,down in {26:[(0x31,1)],27:[(0x31,0)],29:[(0x31,1)],30:[(0x31,0)],32:[(0x32,1)],37:[(0x32,0)],38:[(0x31,1)],39:[(0x31,0)]}.get(second,[]):
                                U.PostMessageW(hwnd,0x8047,key,down)
                                U.PostMessageW(hwnd,0x100 if down else 0x101,key,1 if down else 0xC0000001)
                        if exercise_controls:
                            actions={22:[(0x6B,1)],24:[(0x6B,0),(0x26,1)],27:[(0x25,1)],30:[(0x25,0),(0x26,0)],31:[(0x31,1)],32:[(0x31,0)],36:[(0x13,1),(0x13,0)],38:[(0x13,1),(0x13,0)],41:[(27,1)],42:[(27,0)],43:[(0x4E,1)],44:[(0x4E,0)]}
                            for key,down in actions.get(second,[]):
                                U.PostMessageW(hwnd,0x8047,key,down)
                                U.PostMessageW(hwnd,0x100 if down else 0x101,key,1 if down else 0xC0000001)
                            if second in (33,35):
                                U.PostMessageW(hwnd,0x100,0x7A,1);U.PostMessageW(hwnd,0x101,0x7A,0xC0000001)
                        if second==6:
                            U.PostMessageW(hwnd,0x100,0x4E,1);U.PostMessageW(hwnd,0x101,0x4E,0xC0000001)
                        if second==15:
                            U.PostMessageW(hwnd,0x100,13,1);U.PostMessageW(hwnd,0x101,13,0xC0000001)
                        if save_write and second==24:
                            for character in 'NATIVE VALIDATION':U.PostMessageW(hwnd,0x102,ord(character),1)
                        if save_write and second==25:
                            U.PostMessageW(hwnd,0x100,13,1);U.PostMessageW(hwnd,0x101,13,0xC0000001)
                        clicks={8:(163,455),10:(42,165),12:(600,165),17:(600,165)}
                        if save_menu:clicks.update({17:(163,455),19:(42,255)})
                        if save_write:clicks[22]=(230,145)
                        if load_save:clicks={8:(163,455),10:(42,210),12:(230,145),17:(600,165)}
                        if second in clicks:
                            x,y=clicks[second];r=W.RECT();U.GetClientRect(hwnd,C.byref(r));cw,ch=r.right,r.bottom
                            scale=min(cw/640,ch/480);px=round((cw-640*scale)/2+x*scale);py=round((ch-480*scale)/2+y*scale);lp=(py<<16)|px
                            U.PostMessageW(hwnd,0x200,0,lp);U.PostMessageW(hwnd,0x201,1,lp);U.PostMessageW(hwnd,0x202,0,lp)
                if proc.poll() is not None: break
        finally:
            (output/'windows.json').write_text(json.dumps(history, indent=2))
            terminated_by_probe = proc.poll() is None
            if terminated_by_probe:
                subprocess.run(['taskkill', '/PID', str(proc.pid), '/T', '/F'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            proc.wait(timeout=5)
            (output/'exit.json').write_text(json.dumps(dict(returncode=proc.returncode,terminated_by_probe=terminated_by_probe,command=cmd),indent=2))

if __name__ == '__main__': main()
