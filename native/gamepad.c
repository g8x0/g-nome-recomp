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
 *   - analog sticks drive the digital turn/tilt/twist keys by pulse-width
 *     modulation over a short period, so deflection sets the turn rate.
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
 * aim down. GNOME_PAD_SIM="sec=field:value,..." (tests only) replaces the
 * controller with a scripted one: fields lx ly rx ry lt rt buttons(hex). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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
/* Deflection beyond the dead zone -> fraction of each PWM period the key is held. */
static int pwm(long v, long dead, DWORD now, int period_ms) {
    long a = labs(v); if (a <= dead) return 0;
    float f = (float)(a - dead) / (32767 - dead); if (f > 1) f = 1;
    if (f > 0.92f) return 1;
    return (float)(now % (DWORD)period_ms) < f * period_ms;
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
        DWORD now = GetTickCount();
        const long dead = 7849, dead_r = 8689;   /* XInput's recommended dead zones */
        int ry = invert ? -p.ry : p.ry;
        memset(want, 0, sizeof want);
        want[VK_LEFT]  = p.lx < 0 && pwm(p.lx, dead, now, 120);
        want[VK_RIGHT] = p.lx > 0 && pwm(p.lx, dead, now, 120);
        want[VK_ADD]      = p.ly >  16000;      /* throttle up / down, held like the numpad keys */
        want[VK_SUBTRACT] = p.ly < -16000;
        /* Up tilts the gun down in G-Nome, so stick up (aim up) holds Down. */
        want[VK_DOWN] = ry > 0 && pwm(ry, dead_r, now, 120);
        want[VK_UP]   = ry < 0 && pwm(ry, dead_r, now, 120);
        want[VK_OEM_COMMA]  = p.rx < 0 && pwm(p.rx, dead_r, now, 120);
        want[VK_OEM_PERIOD] = p.rx > 0 && pwm(p.rx, dead_r, now, 120);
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
void gnome_gamepad_init(void) {
    const char *e = getenv("GNOME_GAMEPAD");
    if (e && atoi(e) == 0) return;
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
