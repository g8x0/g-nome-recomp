#include "env.h"
/* MechWarrior Online / MechWarrior 5 style controls (GNOME_MOUSELOOK=1, Companion Controls page).
 *
 * In a mission: the mouse twists the torso (X) and aims the guns up and down (Y), W/S throttle,
 * A/D turn the legs, left and right mouse buttons fire weapons 1 and 2. Everything else stays on
 * the game's own keys; the three actions W, A and S had in 1997 move to T (Auto-Tracking),
 * G (Auto-Pilot) and N (Next Waypoint).
 *
 * How: every control in a mission is a held action the scripts poll each tick through RENDER.R32's
 * CheckActionState(2544, 2546, action, mode, mask) (0x1010C631; scripts 1974-1980). This wraps it:
 * the original answer comes first, so the player's own key map, the control modes (-1: not allowed
 * now) and the 1997 keys all keep working, and an action is also reported held when its new input
 * is. Torso twist (5/6) is a direction the engine turns at its own rate, and gun pitch (7/8) speeds
 * up while held (script 1961), so the mouse cannot set an angle directly; instead its movement is
 * turned into hold time: each count of raw mouse motion buys a fixed number of milliseconds of the
 * action, spent tick by tick as wall time passes. Twisting is therefore proportional to how far the
 * mouse moved and independent of the frame rate, and the game's own limits, centring (Space) and
 * network play are untouched. The 1997 game had a mouse mode too (device 4 keys 4-7): any motion
 * held the action for one check, so speed never followed the hand.
 *
 * While the scripts are polling the controls (a mission, not a menu, pause or the exit question) and
 * the game has the focus, the pointer is held at the picture's centre and hidden, and raw mouse input
 * (WM_INPUT) supplies the motion. GNOME_MOUSE_SENS (1-20, default 10) scales it; GNOME_MOUSE_INVERT=1
 * makes pushing the mouse forward aim down. Tests: probe message WM_APP+0x49 adds (wParam, lParam)
 * counts as if the mouse moved. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "native32.h"
#include "recomp_trace.h"

void sub_1010C631(void);
int gnome_key_physical(int vk);
int gnome_probe_isolated(void);

static int on, invert, trace;   /* GNOME_TRACE_MOUSELOOK=1: each injected hold, start and end */
static double ms_per_count = 1.0;        /* hold time each raw count buys, sensitivity 10 */
static volatile DWORD play_until;        /* the controls were polled lately (in a mission) */
static volatile int active;              /* in play with the focus: pointer held, input ours */
static HWND view;

typedef struct { volatile LONG counts; double held_ms; DWORD last, decided; int dir; double scale; } axis;
static axis ax_x = { 0, 0, 0, 0, 0, 1.0 }, ax_y = { 0, 0, 0, 0, 0, 0.7 };

int gnome_mouselook_on(void) { return on; }

/* Spend the hold time the mouse bought over the wall time since this axis was last decided. Both
   actions of a pair are asked in the same tick, so the second reuses the first's decision. */
static int axis_dir(axis *a) {
    DWORD now = timeGetTime();
    if (a->decided && now - a->decided < 4) return a->dir;
    DWORD dt = a->last ? now - a->last : 30;
    if (dt < 5) dt = 5;
    if (dt > 100) dt = 100;
    a->last = now; a->decided = now;
    a->held_ms += InterlockedExchange(&a->counts, 0) * ms_per_count * a->scale;
    if (a->held_ms > 1500) a->held_ms = 1500;      /* a flick past the twist limit stops there anyway */
    if (a->held_ms < -1500) a->held_ms = -1500;
    if (a->held_ms >= dt * 0.5) { a->dir = 1; a->held_ms -= dt; }
    else if (a->held_ms <= -(double)dt * 0.5) { a->dir = -1; a->held_ms += dt; }
    else a->dir = 0;
    return a->dir;
}
static void axis_reset(axis *a) { InterlockedExchange(&a->counts, 0); a->held_ms = 0; a->dir = 0; a->last = 0; a->decided = 0; }

/* The game sent the torso back to centre (Space: script 1965, seen in main.c as SetTargetTwistAngle(player, 0)).
   Hold time the mouse bought before that is dropped: spent afterwards, it twisted the torso and tilted the guns
   straight off the centre again (measured: a 3000-count flick, then Space, ended 26 degrees off; pitch went to
   its 14 degree limit). Motion after the press counts as usual. Game thread, like axis_dir. */
void gnome_mouselook_recentred(void) {
    if (!on) return;
    axis_reset(&ax_x); axis_reset(&ax_y);
    if (trace) fprintf(stderr, "[mouselook] recentred: mouse motion so far dropped\n");
}

static int button(int left) {
    int vk = left ? VK_LBUTTON : VK_RBUTTON;
    if (!gnome_probe_isolated() && GetSystemMetrics(SM_SWAPBUTTON)) vk = left ? VK_RBUTTON : VK_LBUTTON;
    return gnome_key_physical(vk);
}

/* Manual override of CheckActionState: cdecl, (script context, actions table, bindings table,
   action, mode column, mask). */
void gn_check_action(void) {
    uint32_t table = MEM32(g_esp + 8), action = MEM32(g_esp + 16);
    sub_1010C631();
    extern int gnome_freecam_active(void);
    if (table != 2544 || gnome_freecam_active()) return;   /* nothing while watching (freecam.c) */
    extern void gnome_pad_check(uint32_t action, uint32_t *answer);
    gnome_pad_check(action, &g_eax);                         /* the controller's sticks (gamepad.c) */
    if (!on || (int32_t)g_eax == -1) return;
    if (action == 5 || action == 6 || action == 0 || action == 1) play_until = timeGetTime() + 300;
    if (!active) return;
    int held = 0;
    switch (action) {
    case 0: held = gnome_key_physical('A'); break;          /* turn left / right */
    case 1: held = gnome_key_physical('D'); break;
    case 2: held = gnome_key_physical('W'); break;          /* throttle up / down */
    case 3: held = gnome_key_physical('S'); break;
    case 5: held = axis_dir(&ax_x) < 0; break;              /* twist torso left / right */
    case 6: held = axis_dir(&ax_x) > 0; break;
    case 7: held = axis_dir(&ax_y) > 0; break;              /* "Pitch Down": the mouse pulled back */
    case 8: held = axis_dir(&ax_y) < 0; break;              /* "Pitch Up": the mouse pushed forward */
    case 29: held = button(1); break;                        /* fire weapon 1 / 2 */
    case 30: held = button(0); break;
    }
    if (held) g_eax = 1;
    if (trace && action < 64) {
        static BYTE was[64]; static DWORD since[64];
        if (held && !was[action]) since[action] = timeGetTime();
        if (!held && was[action]) fprintf(stderr, "[mouselook] action %u held %lu ms\n", action, timeGetTime() - since[action]);
        was[action] = (BYTE)held;
    }
}

static void add_motion(LONG dx, LONG dy) {
    extern int gnome_freecam_mouse(LONG dx, LONG dy);
    if (gnome_freecam_mouse(dx, dy)) return;          /* photo mode / spectator: the camera has the mouse */
    if (!active) return;
    InterlockedExchangeAdd(&ax_x.counts, dx);
    InterlockedExchangeAdd(&ax_y.counts, invert ? -dy : dy);
}

/* The game's messages (DispatchMessageA): in play, W/A/S/D and the mouse buttons are ours, and T,
   G, N stand in for the 1997 W, A, S. Keys another source posted (the gamepad's) pass. */
int gnome_mouselook_message(MSG *m) {
    static BYTE taken[256], moved[256];
    if (!on || !m) return 0;
    if (m->message == WM_APP + 0x49) { add_motion((LONG)(INT_PTR)m->wParam, (LONG)m->lParam); return 1; }
    if (m->message == WM_KEYDOWN || m->message == WM_KEYUP) {
        int vk = (int)m->wParam & 0xFF, down = m->message == WM_KEYDOWN;
        if (vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D') {
            if (down && active && gnome_key_physical(vk)) { taken[vk] = 1; return 1; }
            if (!down && taken[vk]) { taken[vk] = 0; return 1; }
        }
        int to = vk == 'T' ? 'W' : vk == 'G' ? 'A' : vk == 'N' ? 'S' : 0;
        if (to && (down ? active : moved[vk])) {
            moved[vk] = (BYTE)down;
            m->wParam = (WPARAM)to;
            m->lParam = (m->lParam & ~(0xFFL << 16)) | ((LPARAM)MapVirtualKeyA(to, 0) << 16);
        }
        return 0;
    }
    if (active && m->message >= WM_LBUTTONDOWN && m->message <= WM_MBUTTONDBLCLK) return 1;
    return 0;
}

static HWND game_view(void) {
    if (view && IsWindow(view)) return view;
    HWND h = FindWindowA("VIEW_CLASS", NULL);
    DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid);
    return view = h && pid == GetCurrentProcessId() ? h : NULL;
}

static LRESULT CALLBACK raw_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INPUT) {
        RAWINPUT ri; UINT size = sizeof ri;
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
            ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            add_motion(ri.data.mouse.lLastX, ri.data.mouse.lLastY);
    }
    return DefWindowProcA(h, m, w, l);
}

/* Holds the pointer while in play; lets it go on a menu, the exit question, Alt+Tab. */
static DWORD WINAPI service(void *unused) {
    (void)unused;
    WNDCLASSA wc = { 0 }; wc.lpfnWndProc = raw_proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "GNomeMouseLook";
    RegisterClassA(&wc);
    HWND sink = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    RAWINPUTDEVICE rid = { 1, 2, RIDEV_INPUTSINK, sink };
    if (!sink || !RegisterRawInputDevices(&rid, 1, sizeof rid)) fprintf(stderr, "[mouselook] raw mouse input unavailable (%lu)\n", GetLastError());
    int was = 0; DWORD logged = 0;
    for (;;) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        HWND v = game_view();
        int now_on = v && (int)(play_until - timeGetTime()) > 0 && (gnome_probe_isolated() || GetForegroundWindow() == v) && !IsIconic(v);
        if (now_on) {
            RECT r; GetClientRect(v, &r);
            POINT c = { (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
            ClientToScreen(v, &c);
            RECT want = { c.x, c.y, c.x + 1, c.y + 1 }, have;
            if (!gnome_probe_isolated() && (!GetClipCursor(&have) || !EqualRect(&have, &want))) ClipCursor(&want);
        }
        if (now_on != was) {
            if (!now_on) { if (!gnome_probe_isolated()) ClipCursor(NULL); axis_reset(&ax_x); axis_reset(&ax_y); }
            active = was = now_on;
            if (logged < 20) { logged++; fprintf(stderr, "[mouselook] %s\n", now_on ? "in play: mouse aims, WASD moves" : "released"); }
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 8, QS_ALLINPUT);
    }
    return 0;
}

void gnome_mouselook_init(void) {
    const char *e = getenv("GNOME_MOUSELOOK");
    if (!e || atoi(e) == 0) return;
    on = 1;
    trace = getenv("GNOME_TRACE_MOUSELOOK") && atoi(getenv("GNOME_TRACE_MOUSELOOK")) != 0;
    invert = getenv("GNOME_MOUSE_INVERT") && atoi(getenv("GNOME_MOUSE_INVERT")) != 0;
    const char *s = getenv("GNOME_MOUSE_SENS");
    int sens = s ? atoi(s) : 10; if (sens < 1) sens = 1; if (sens > 20) sens = 20;
    ms_per_count = sens / 10.0;
    timeBeginPeriod(1);
    HANDLE t = CreateThread(NULL, 0, service, NULL, 0, NULL);
    if (t) CloseHandle(t);
    fprintf(stderr, "[mouselook] on: sensitivity %d%s; T auto-track, G auto-pilot, N next waypoint\n", sens, invert ? ", inverted" : "");
}
