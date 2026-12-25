#include "env.h"
/* Native XInput controller support (render/input layer only; the game's own
 * scripts, key map and simulation are unchanged).
 *
 * G-Nome reads held actions by polling GetKeyState/GetAsyncKeyState and runs
 * press actions from WM_KEYDOWN through its window procedure (see the default
 * map, table 2548, in HANDOFF.md). This module turns an Xbox-style pad into
 * exactly those inputs:
 *   - held keys are ORed into the game's GetKeyState/GetAsyncKeyState answers
 *     (probe_input.c), and every mapped key is also posted to the game's own
 *     window (class VIEW_CLASS) as WM_KEYDOWN/WM_KEYUP on each edge, so both
 *     the polled and the message-driven actions see a keyboard;
 *   - in a mission the sticks do not go through keys at all (gn_check_action in
 *     mouselook.c asks gnome_pad_check, gn_range_axis answers the game's own joystick
 *     axis, see "Sticks in play" below); on menus the left stick still gives arrows.
 *
 * Default layout (G-Nome default key map):
 *   Left stick X  turn (Left/Right)          Left stick Y  throttle (+ / -)
 *   Right stick Y gun tilt (up = aim up)     Right stick X torso twist (, / .)
 *   RT fire 1   LT fire 2   RB fire 3   LB fire 4
 *   A  Space    B  Backspace (eject, where the mission allows it)
 *   X  Enter    Y  A key      D-pad F1-F4     Start  Pause    Back  Escape
 *
 * Every button and trigger can be reassigned: GNOME_PAD_MAP (see read_map).
 * GNOME_GAMEPAD=0 turns it off. GNOME_GAMEPAD_INVERT=1 makes right-stick-up
 * aim down. GNOME_PAD_THROTTLE=direct (default) or hold, GNOME_PAD_DEADZONE (percent,
 * default 10), GNOME_PAD_AIM (aim speed 1-20, default 10), GNOME_TRACE_PAD=1 logs. GNOME_PAD_SIM="sec=field:value,..." (tests only) replaces the
 * controller with a scripted one: fields lx ly rx ry lt rt buttons(hex). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <mmsystem.h>
#include "native32.h"

typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } pad_state;
typedef struct { DWORD packet; pad_state pad; } xinput_state;
typedef DWORD (WINAPI *get_state_fn)(DWORD, xinput_state *);

enum { PAD_UP = 0x1, PAD_DOWN = 0x2, PAD_LEFT = 0x4, PAD_RIGHT = 0x8, PAD_START = 0x10, PAD_BACK = 0x20,
       PAD_LB = 0x100, PAD_RB = 0x200, PAD_A = 0x1000, PAD_B = 0x2000, PAD_X = 0x4000, PAD_Y = 0x8000 };

static volatile BYTE held[256];       /* VK -> currently held down by the pad */
static volatile BYTE pressed[256];    /* VK -> went down since the last GetAsyncKeyState */
static get_state_fn get_state;
static int invert, active;
static DWORD started;
typedef struct { unsigned at_ms; char field[8]; long value; } sim_step;
int gnome_gamepad_active(void) { return active; }
int gnome_pad_held(int vk) { return active && vk >= 0 && vk < 256 && held[vk]; }
int gnome_pad_pressed(int vk) { if (!active || vk < 0 || vk >= 256 || !pressed[vk]) return 0; pressed[vk] = 0; return 1; }
static sim_step sim[64]; static int sim_count, sim_on;
static pad_state sim_pad;


static HWND game_window(void) {
    HWND h = FindWindowA("VIEW_CLASS", NULL);
    DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid);
    return h && pid == GetCurrentProcessId() ? h : NULL;
}
static void press(int vk, int down) {
    HWND h = game_window(); if (!h) return;
    UINT scan = MapVirtualKeyA(vk, 0);
    PostMessageA(h, down ? WM_KEYDOWN : WM_KEYUP, vk, down ? (1 | scan << 16) : (0xC0000001u | scan << 16));
}
/* Sticks in play.
 *
 * 1997 G-Nome only knows held keys for turning, torso twist and gun tilt: a turn key sets the legs to
 * full turn rate (scripts 1972/1973), a twist key a direction (1967), a tilt key speeds the guns up
 * while held and lets them coast down when released (1961). The first version pulsed those keys in
 * 120 ms windows, so half a stick turned for 60 ms, stopped for 60 ms: the jerky turning and aiming a
 * tester with an Elite 2 reported (2026-12-20). Now the game's own once-a-tick question "is this
 * action held?" (CheckActionState) is answered from the stick, and each tick is spent like a
 * sigma-delta modulator: deflection d earns d x (time since the last tick) of hold, and the action is
 * held this tick only when it has earned half a tick. Half deflection holds every other tick, a
 * quarter every fourth, evenly spread, and every hold lands on a tick the game sees.
 *
 * The throttle needs none of that: the game has an analog joystick throttle from 1997 (script 1975:
 * when action 72 is bound it sets the speed to RangeJoystickAxis(2546, 72, min, max, 1), the centred
 * form, so a centred stick is a stop). gn_range_axis answers it from the left stick. GNOME_PAD_THROTTLE
 * picks the feel, the two modern MechWarrior choices: direct (MechWarrior 5's "throttle decay": speed
 * follows the stick, let go to stop, pull back to reverse) or hold (classic: the stick moves a
 * throttle that stays where you leave it). Turning the stick is ignored while the keyboard's +/-
 * (or W/S with mouse controls) were the last throttle used, so a keyboard player with a pad plugged
 * in keeps the 1997 throttle.
 *
 * Shaping, from current practice for analog sticks: a scaled radial dead zone (output starts at zero
 * at the edge of the dead zone instead of jumping, no snapping to the axes), then a power curve, so
 * small movements are fine and full deflection is full speed (turning 1.5, aiming 2.0, which gives
 * the slow precise end that aiming wants), then on the left stick a small cross dead zone per axis
 * so pushing straight ahead does not also turn the legs a little. */
static float dz = 0.10f, aim_gain = 1.0f;
static volatile float s_turn, s_thr, s_twist, s_pitch;   /* shaped sticks, -1..1 (pitch + = aim up) */
static volatile DWORD play_until;                        /* the game polled the controls lately */
static int throttle_hold, trace_pad;
static float curve(float v, float e) { float a = fabsf(v); return (v < 0 ? -1 : 1) * powf(a > 1 ? 1 : a, e); }
static void shape(SHORT sx, SHORT sy, float e, float ey, float cross, float *ox, float *oy) {
    float x = sx / 32767.0f, y = sy / 32767.0f, m = sqrtf(x * x + y * y);
    if (m <= dz) { *ox = *oy = 0; return; }
    float k = ((m > 1 ? 1 : m) - dz) / (1 - dz) / m;   /* scaled radial */
    x *= k; y *= k;
    if (cross > 0) {
        x = fabsf(x) <= cross ? 0 : (x - (x < 0 ? -cross : cross)) / (1 - cross);
        y = fabsf(y) <= cross ? 0 : (y - (y < 0 ? -cross : cross)) / (1 - cross);
    }
    *ox = curve(x, e); *oy = curve(y, ey);
}
static void read_pad(pad_state *p, int *ok) {
    *ok = 0;
    if (sim_on) {
        DWORD t = GetTickCount() - started;
        for (int i = 0; i < sim_count; i++) if (sim[i].at_ms <= t) {
            sim_step *s = &sim[i];
            if (!strcmp(s->field, "lx")) sim_pad.lx = (SHORT)s->value; else if (!strcmp(s->field, "ly")) sim_pad.ly = (SHORT)s->value;
            else if (!strcmp(s->field, "rx")) sim_pad.rx = (SHORT)s->value; else if (!strcmp(s->field, "ry")) sim_pad.ry = (SHORT)s->value;
            else if (!strcmp(s->field, "lt")) sim_pad.lt = (BYTE)s->value; else if (!strcmp(s->field, "rt")) sim_pad.rt = (BYTE)s->value;
            else if (!strcmp(s->field, "buttons")) sim_pad.buttons = (WORD)s->value;
            s->at_ms = 0xFFFFFFFFu;
        }
        *p = sim_pad; *ok = 1; return;
    }
    xinput_state st;
    for (DWORD i = 0; i < 4; i++) if (get_state && get_state(i, &st) == 0) { *p = st.pad; *ok = 1; return; }
}
/* Button mapping. GNOME_PAD_MAP="a=space,rt=fire1,..." (the launcher's Controls page writes it)
   assigns any digital control to any action; controls not named keep the default above. Triggers
   count as pressed past a quarter of their travel. Sticks keep their analog layout. */
enum { C_A, C_B, C_X, C_Y, C_START, C_BACK, C_UP, C_RIGHT, C_DOWN, C_LEFT, C_LB, C_RB, C_LT, C_RT, C_LS, C_RS, C_COUNT };
static const char *control_names[C_COUNT] = { "a","b","x","y","start","back","up","right","down","left","lb","rb","lt","rt","ls","rs" };
static int control_vk[C_COUNT] = { VK_SPACE, VK_BACK, VK_RETURN, 'A', VK_PAUSE, VK_ESCAPE, VK_F1, VK_F2, VK_F3, VK_F4, '4', '3', '2', '1', 0, 0 };
static const struct { const char *name; int vk; } actions[] = {
    {"none",0},{"fire1",'1'},{"fire2",'2'},{"fire3",'3'},{"fire4",'4'},{"space",VK_SPACE},{"enter",VK_RETURN},{"backspace",VK_BACK},
    {"a",'A'},{"f1",VK_F1},{"f2",VK_F2},{"f3",VK_F3},{"f4",VK_F4},{"pause",VK_PAUSE},{"esc",VK_ESCAPE},
    {"throttle-up",VK_ADD},{"throttle-down",VK_SUBTRACT},{"twist-left",VK_OEM_COMMA},{"twist-right",VK_OEM_PERIOD} };
static void read_map(void) {
    const char *m = getenv("GNOME_PAD_MAP"); if (!m) return;
    char buf[1024]; strncpy(buf, m, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    for (char *item = strtok(buf, ","); item; item = strtok(NULL, ",")) {
        char *eq = strchr(item, '='); if (!eq) continue; *eq = 0;
        for (int c = 0; c < C_COUNT; c++) if (!_stricmp(item, control_names[c]))
            for (unsigned k = 0; k < sizeof actions / sizeof actions[0]; k++) if (!_stricmp(eq + 1, actions[k].name)) control_vk[c] = actions[k].vk;
    }
    fprintf(stderr, "[gamepad] map:"); for (int c = 0; c < C_COUNT; c++) fprintf(stderr, " %s=%d", control_names[c], control_vk[c]); fputc('\n', stderr);
}
static DWORD WINAPI poll_thread(void *unused) {
    (void)unused;
    static const WORD bits[C_COUNT] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_START, PAD_BACK, PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT, PAD_LB, PAD_RB, 0, 0, 0x40, 0x80 };
    int was_connected = 0; BYTE want[256];
    for (;;) {
        pad_state p; int ok; memset(&p, 0, sizeof p); read_pad(&p, &ok);
        if (ok != was_connected) { fprintf(stderr, "[gamepad] controller %s\n", ok ? "connected" : "disconnected"); was_connected = ok; }
        if (!ok) memset(&p, 0, sizeof p);
        DWORD now = timeGetTime();
        float t, th, tw, pi;
        shape(p.lx, p.ly, 1.5f, 1.0f, 0.12f, &t, &th);   /* throttle linear: half stick, half speed */
        shape(p.rx, invert ? (SHORT)-(p.ry < -32767 ? -32767 : p.ry) : p.ry, 2.0f, 2.0f, 0, &tw, &pi);
        s_turn = t; s_thr = th; s_twist = tw; s_pitch = pi;
        memset(want, 0, sizeof want);
        if ((int)(play_until - now) <= 0) {     /* menus: the left stick is the arrow keys */
            want[VK_LEFT] = t < -0.5f; want[VK_RIGHT] = t > 0.5f;
            want[VK_UP] = th > 0.5f; want[VK_DOWN] = th < -0.5f;
        }
        for (int c = 0; c < C_COUNT; c++) {
            int down = c == C_LT ? p.lt > 64 : c == C_RT ? p.rt > 64 : (p.buttons & bits[c]) != 0;
            if (down && control_vk[c]) want[control_vk[c]] = 1;
        }
        for (int vk = 0; vk < 256; vk++)
            if (want[vk] != held[vk]) { if (want[vk]) pressed[vk] = 1; held[vk] = want[vk]; press(vk, want[vk]); }
        Sleep(8);
    }
    return 0;
}
/* Sigma-delta over game ticks (see "Sticks in play"). Both actions of a pair are asked in one tick,
   so the second reuses the first's decision. */
typedef struct { double acc; DWORD last, decided; int dir; const char *name; int ticks, held; DWORD since; float v; } tick_axis;
static tick_axis ta_turn = { .name = "turn" }, ta_twist = { .name = "twist" }, ta_pitch = { .name = "pitch" };
static int traced(tick_axis *a, int d) {      /* GNOME_TRACE_PAD: each second, how many ticks were held */
    if (!trace_pad) return d;
    DWORD now = timeGetTime();
    if (!a->since) a->since = now;
    a->ticks++; a->held += d != 0;
    if (now - a->since >= 1000) {
        if (a->held) fprintf(stderr, "[gamepad] %s %.2f: held %d of %d ticks\n", a->name, a->v, a->held, a->ticks);
        a->since = now; a->ticks = a->held = 0;
    }
    return d;
}
static int tick_dir(tick_axis *a, float v) {
    DWORD now = timeGetTime();
    if (a->decided && now - a->decided < 4) return a->dir;
    DWORD dt = a->last && now - a->last < 200 ? now - a->last : 33;
    if (dt < 5) dt = 5;
    a->last = a->decided = now;
    if (v == 0 || (v > 0) != (a->v > 0)) a->acc = 0;  /* let go or reversed: start fresh */
    a->v = v;
    if (v == 0) return traced(a, a->dir = 0);
    a->acc += v * dt;
    if (a->acc > dt) a->acc = dt;                     /* full deflection: held every tick, no backlog */
    if (a->acc < -(double)dt) a->acc = -(double)dt;
    if (a->acc >= dt * 0.5) { a->acc -= dt; return traced(a, a->dir = 1); }
    if (a->acc <= -(double)dt * 0.5) { a->acc += dt; return traced(a, a->dir = -1); }
    return traced(a, a->dir = 0);
}
int gnome_key_physical(int vk);
int gnome_mouselook_on(void);
static int pad_throttle;          /* the left stick owns the throttle (action 72) */
static float held_throttle;       /* hold mode: where the throttle was left, -1..1 */
static DWORD held_at;
/* CheckActionState's answer for the player's controls (mouselook.c, gn_check_action). *answer is the
   game's own; -1 (not allowed now) is kept, except for the joystick throttle the game never binds. */
void gnome_pad_check(uint32_t action, uint32_t *answer) {
    if (!active) return;
    DWORD now = timeGetTime();
    if (action == 0 || action == 1 || action == 5 || action == 6) play_until = now + 300;
    if (action == 72) {
        int keys = gnome_key_physical(VK_ADD) || gnome_key_physical(VK_SUBTRACT) ||
                   held[VK_ADD] || held[VK_SUBTRACT] ||      /* a button mapped to Throttle up or down */
                   (gnome_mouselook_on() && (gnome_key_physical('W') || gnome_key_physical('S')));
        if (keys && pad_throttle) { pad_throttle = 0; if (trace_pad) fprintf(stderr, "[gamepad] keyboard throttle\n"); }
        else if (!keys && s_thr != 0 && !pad_throttle) {
            pad_throttle = 1; held_at = 0; held_throttle = 0;
            if (trace_pad) fprintf(stderr, "[gamepad] stick throttle (%s)\n", throttle_hold ? "hold" : "direct");
        }
        if (pad_throttle) *answer = 0;               /* bound: script 1975 asks RangeJoystickAxis */
        return;
    }
    if ((int32_t)*answer == -1) return;
    int d = 0;
    switch (action) {
    case 0: case 1: d = tick_dir(&ta_turn, s_turn); if ((action == 0 && d < 0) || (action == 1 && d > 0)) *answer = 1; break;
    case 5: case 6: d = tick_dir(&ta_twist, s_twist * aim_gain); if ((action == 5 && d < 0) || (action == 6 && d > 0)) *answer = 1; break;
    /* 7 "Pitch Down" is the guns going up on screen (mouselook.c), so stick up holds 7 */
    case 7: case 8: d = tick_dir(&ta_pitch, s_pitch * aim_gain); if ((action == 7 && d > 0) || (action == 8 && d < 0)) *answer = 1; break;
    }
}
/* RENDER's RangeJoystickAxis(ctx, bindings, action, min, max, centred), cdecl. */
void sub_1010D184(void);
void gn_range_axis(void) {
    if (!active || !pad_throttle || MEM32(g_esp + 12) != 72) { sub_1010D184(); return; }
    int32_t lo = (int32_t)MEM32(g_esp + 16), hi = (int32_t)MEM32(g_esp + 20);
    float f = s_thr;
    if (throttle_hold) {
        DWORD now = timeGetTime(), dt = held_at && now - held_at < 200 ? now - held_at : 0;
        held_at = now;
        held_throttle += f * dt / 1500.0f;          /* full stick: stop to full speed in 1.5 s */
        if (held_throttle > 1) held_throttle = 1;
        if (held_throttle < -1) held_throttle = -1;
        f = held_throttle;
    }
    int32_t v = f >= 0 ? (int32_t)(f * hi + (f * hi >= 0 ? 0.5f : -0.5f)) : lo < 0 ? (int32_t)(-f * lo - 0.5f) : lo;
    if (v > hi) v = hi;
    if (v < lo) v = lo;
    g_eax = (uint32_t)v;
    if (trace_pad) { static int32_t was = 0x7FFFFFFF; if (v != was) fprintf(stderr, "[gamepad] throttle %d (%d..%d)\n", v, lo, hi); was = v; }
}
void gnome_gamepad_init(void) {
    const char *e = getenv("GNOME_GAMEPAD");
    if (e && atoi(e) == 0) return;
    if ((e = getenv("GNOME_PAD_DEADZONE")) && *e) { int d = atoi(e); if (d < 0) d = 0; if (d > 40) d = 40; dz = d / 100.0f; }
    if ((e = getenv("GNOME_PAD_AIM")) && *e) { int a = atoi(e); if (a < 1) a = 1; if (a > 20) a = 20; aim_gain = a / 10.0f; }
    throttle_hold = (e = getenv("GNOME_PAD_THROTTLE")) && !_stricmp(e, "hold");
    trace_pad = (e = getenv("GNOME_TRACE_PAD")) && atoi(e) != 0;
    invert = getenv("GNOME_GAMEPAD_INVERT") && atoi(getenv("GNOME_GAMEPAD_INVERT")) != 0;
    read_map();
    started = GetTickCount();
    const char *s = getenv("GNOME_PAD_SIM");
    if (s && *s) {
        sim_on = 1;
        while (*s && sim_count < 64) {
            double sec; char field[8]; long value; int used = 0;
            if (sscanf(s, "%lf=%7[a-z]:%li%n", &sec, field, &value, &used) != 3 || !used) break;
            sim[sim_count].at_ms = (unsigned)(sec * 1000); strcpy(sim[sim_count].field, field); sim[sim_count].value = value; sim_count++;
            s += used; if (*s == ',') s++;
        }
        fprintf(stderr, "[gamepad] simulated controller, %d steps\n", sim_count);
    } else {
        HMODULE x = LoadLibraryA("xinput1_4.dll"); if (!x) x = LoadLibraryA("xinput9_1_0.dll");
        if (x) get_state = (get_state_fn)GetProcAddress(x, "XInputGetState");
        if (!get_state) { fprintf(stderr, "[gamepad] XInput unavailable\n"); return; }
    }
    active = 1;
    HANDLE t = CreateThread(NULL, 0, poll_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
