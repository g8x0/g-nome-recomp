/* RTLIB32's script timers, read once per service tick. Always logged: the engine
   pausing or resuming all of them (TimersPause, builtin 0x8D), a timer more than
   a second overdue, and timer 12 during a mission. GNOME_TRACE_TIMERS=1 logs
   every change (started, restarted, replaced, stopped, fired); =0 nothing.

   The table, read from RTLIB32's timer start 0x100219BC, timer stop 0x10021894
   and TimersPause 0x10021E7B: rt = MEM32(0x10054788); count at rt+0x3D3B (up to
   20); entry i at rt+0x3B4F+18*i = { u32 due, u32 period ms, u32 timer id,
   u32 script, u8 repeat }; the pause flag at rt+0x94CF (byte), the time it
   paused at rt+0xB78. Times are timeGetTime milliseconds.

   Written to find why a network match's kill message ("X killed Y", script
   7959: show, then timer 12 runs script 7961 after 3000 ms to hide it) can stay
   on screen. It cleared on time in every test (both renderers, host and
   joiner, 2026-12-13), so the quiet log is there for the next report.

   Also here: GNOME_TEST_KILL (tests), GNOME_TRACE_SCRIPTS, GNOME_TRACE_PROP and
   GNOME_TRACE_TEXT (diagnostics, off unless set). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"

#define RT() MEM32(0x10054788u)
typedef struct { uint32_t due, ms, id, script; uint8_t repeat; } timer_t_;

static int on = -1;
static int last_n = -1, last_paused = -1;
static timer_t_ last[20];

static int load(timer_t_ *t, int *paused) {
    uint32_t rt = RT();
    if (!rt) return -1;
    int n = (int)MEM32(rt + 0x3D3Bu);
    if (n < 0 || n > 20) return -1;
    for (int i = 0; i < n; i++) {
        uint32_t e = rt + 0x3B4Fu + 18u * (uint32_t)i;
        t[i].due = MEM32(e); t[i].ms = MEM32(e + 4); t[i].id = MEM32(e + 8); t[i].script = MEM32(e + 12); t[i].repeat = MEM8(e + 16);
    }
    *paused = MEM8(rt + 0x94CFu);
    return n;
}

static const timer_t_ *find(const timer_t_ *t, int n, uint32_t id) {
    for (int i = 0; i < n; i++) if (t[i].id == id) return &t[i];
    return NULL;
}

void gnome_timertrace_tick(void) {
    /* Always on, quietly (on == 1): pauses, overdue timers, and timer 12 in a mission (the kill and
       "left the game" message, hidden by its 3 s timer), so a bug report about a message that stays
       up says why. GNOME_TRACE_TIMERS=1 logs every timer (on == 2); =0 logs nothing. */
    if (on < 0) { const char *e = getenv("GNOME_TRACE_TIMERS"); on = e ? (atoi(e) ? 2 : 0) : 1; }
    if (!on) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);
#define SHOW(id) (on == 2 || ((id) == 12 && (state == 1 || state == 3)))
    timer_t_ now_t[20]; int paused;
    int n = load(now_t, &paused);
    if (n < 0) return;
    DWORD now = timeGetTime();
    if (paused != last_paused) {
        fflush(stderr); fprintf(stderr, "[timers] %s at %lu (%d timers)\n", paused ? "PAUSED" : "resumed", (unsigned long)now, n);
        last_paused = paused;
    }
    if (last_n >= 0) {
        for (int i = 0; i < n; i++) {
            const timer_t_ *a = &now_t[i], *b = find(last, last_n, a->id);
            if (!SHOW(a->id)) continue;
            if (!b) fprintf(stderr, "[timers] start  id %u -> script %u in %u ms%s\n", a->id, a->script, a->ms, a->repeat ? " (repeats)" : "");
            else if (b->script != a->script || b->ms != a->ms) fprintf(stderr, "[timers] replace id %u: script %u -> %u, %u ms\n", a->id, b->script, a->script, a->ms);
            else if (b->due != a->due && !a->repeat) fprintf(stderr, "[timers] restart id %u -> script %u in %u ms\n", a->id, a->script, a->ms);
        }
        for (int i = 0; i < last_n; i++) {
            const timer_t_ *b = &last[i];
            if (!find(now_t, n, b->id) && SHOW(b->id)) {
                int late = (int)(now - b->due);
                fprintf(stderr, "[timers] gone   id %u (script %u): %s\n", b->id, b->script, late >= 0 ? "fired" : "stopped early");
            }
        }
        /* a timer overdue by more than a second while not paused: the engine is not firing it */
        for (int i = 0; i < n; i++) {
            const timer_t_ *a = &now_t[i];
            if (!paused && (int)(now - a->due) > 1000 && (int)(now - a->due) < 1100)
                fprintf(stderr, "[timers] OVERDUE id %u (script %u) by %d ms\n", a->id, a->script, (int)(now - a->due));
        }
    }
#undef SHOW
    fflush(stderr);
    memcpy(last, now_t, sizeof(timer_t_) * (size_t)n); last_n = n;
}

/* GNOME_TEST_KILL=N (tests only): N seconds into a network mission, this copy
   destroys the first other player's unit as if its player had shot it, by
   running the game's own kill script 2078(unit, killer = this player, 0), the
   path every shot that kills takes. It pushes a frame the way the script VM
   does (locals at fp - 4k, rt+0x35CF), runs the script with RTLIB32's
   run-script 0x1001FCFE, and restores the frame and the registers. */
void sub_1001FCFE(void); void sub_1011271E(void);
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
/* RENDER's GetProperty(ctx, unit, prop), wrapped while the test is armed: the
   game asks every unit's property 77 (the player it belongs to) all the time,
   which is how the test finds the other player's unit without guessing ids
   (GetProperty does not check them). */
static uint32_t seen_unit[32], seen_owner[32];
static void test_getprop(void) {
    uint32_t unit = MEM32(g_esp + 8), prop = MEM32(g_esp + 12);
    sub_1011271E();
    if (prop == 77 && g_eax && getenv("GNOME_TEST_KILL")) {
        for (int i = 0; i < 32; i++) if (seen_unit[i] == unit || !seen_unit[i]) { seen_unit[i] = unit; seen_owner[i] = g_eax; break; }
    }
}
/* GNOME_TRACE_PROP=n: log RENDER GetProperty(player's unit, n) results the first 20 times and whenever they change. */
static void trace_getprop(void) {
    static int want = -2; static uint32_t last = 0xFFFFFFFFu; static unsigned n;
    if (want == -2) { const char *e = getenv("GNOME_TRACE_PROP"); want = e ? atoi(e) : -1; }
    uint32_t obj = MEM32(g_esp + 8), prop = MEM32(g_esp + 12);
    test_getprop();
    if ((int)prop == want && RT() && obj == G(973) && (++n <= 20 || g_eax != last)) { fprintf(stderr, "[prop] GetProperty(%u, %u) = %u at %lu\n", obj, prop, g_eax, (unsigned long)timeGetTime()); fflush(stderr); }
    if ((int)prop == want && RT() && obj == G(973)) last = g_eax;
}
recomp_func_t gnome_test_kill_lookup(uint32_t va) {
    static int on = -1; if (on < 0) { const char *e = getenv("GNOME_TEST_KILL"), *t = getenv("GNOME_TRACE_PROP"); on = (e && atoi(e) > 0) || t; }
    return on && va == 0x1011271Eu ? trace_getprop : NULL;
}
void gnome_test_kill_tick(void) {
    static int armed = -1; static DWORD due;
    if (armed < 0) { const char *e = getenv("GNOME_TEST_KILL"); armed = e && atoi(e) > 0; due = armed ? (DWORD)atoi(e) * 1000u : 0; if (armed) due = 0xFFFFFFFFu - due; }
    if (armed != 1 || !RT()) return;
    { static DWORD next; DWORD t = timeGetTime(); if ((int32_t)(t - next) >= 0) { next = t + 5000; fprintf(stderr, "[test-kill] waiting: render state %d, network game G982=%u, player G973=%u\n", (int16_t)MEM16(0x1013CF40u), G(982), G(973)); fflush(stderr); } }
    if (due >= 0x80000000u) {                                       /* wait for a network mission, then count from its start */
        if ((int16_t)MEM16(0x1013CF40u) != 1 || !G(982)) return;
        due = timeGetTime() + (0xFFFFFFFFu - due); return;
    }
    if ((int32_t)(timeGetTime() - due) < 0) return;
    armed = 2;
    uint32_t me = G(973), my_id = G(2234), target = 0;
    for (int i = 0; i < 32; i++) if (seen_unit[i]) {
        fprintf(stderr, "[test-kill] unit %u belongs to player %u%s\n", seen_unit[i], seen_owner[i], seen_owner[i] == my_id ? " (me)" : "");
        int player = 0; for (int k = 0; k < 8; k++) if (G(2022 + k) && G(2022 + k) == seen_owner[i]) player = 1;
        if (player && seen_owner[i] != my_id && seen_unit[i] != me && !target) target = seen_unit[i];   /* another player's unit, not the computer's */
    }
    if (!target) { fprintf(stderr, "[test-kill] no other player's unit to destroy\n"); fflush(stderr); return; }
    uint32_t rt = RT(), fp = MEM32(rt + 0x35CFu), nfp = fp - 4u * 256u;
    MEM32(nfp) = target; MEM32(nfp - 4) = my_id; MEM32(nfp - 8) = 0;
    fprintf(stderr, "[test-kill] destroying unit %u, killer player %u, at %lu\n", target, my_id, (unsigned long)timeGetTime()); fflush(stderr);
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    MEM32(rt + 0x35CFu) = nfp;
    g_esp -= 4; MEM32(g_esp) = 2078;
    g_esp -= 4; MEM32(g_esp) = 0;                                  /* return address: the callee's ret pops it */
    sub_1001FCFE();
    MEM32(RT() + 0x35CFu) = fp;
    fprintf(stderr, "[test-kill] kill script returned %u\n", g_eax); fflush(stderr);
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
}

/* GNOME_TRACE_SCRIPTS=884,885,...: log when those scripts run (RTLIB32's
   ExecScript 0x1001FDC6, reached through tools/patch_lift.py). Each id is
   logged its first 30 times, then every 1000th. */
void sub_1001FDC6(void);
void gnome_exec_script(void) {
    static int n = -1; static uint32_t ids[32]; static unsigned counts[32];
    if (n < 0) {
        n = 0; const char *e = getenv("GNOME_TRACE_SCRIPTS");
        while (e && *e && n < 32) { ids[n++] = (uint32_t)strtoul(e, (char **)&e, 10); while (*e == ',' || *e == ' ') e++; }
    }
    if (n) {
        uint32_t id = MEM32(g_esp + 4);
        for (int i = 0; i < n; i++) if (ids[i] == id) {
            unsigned c = ++counts[i];
            if (c <= 30 || c % 1000 == 0) { fprintf(stderr, "[script] %u runs (#%u) at %lu\n", id, c, (unsigned long)timeGetTime()); fflush(stderr); }
        }
    }
    sub_1001FDC6();
    { extern void gnome_texttrace_tick(void); gnome_texttrace_tick(); }
}

/* GNOME_TRACE_TEXT=883: log a type 21 text resource whenever its object or string changes.
   Resource entry = MEM32(rt+0x3167+4*(id/0x1528)) + 12*(id%0x1528) (0x1001182D); +8 is the
   loaded object, whose string text_set copies to +0x50 (0x1002104E). */
void gnome_texttrace_tick(void) {
    static int id = -2; static uint32_t last_obj = 1; static char last[64];
    if (id == -2) { const char *e = getenv("GNOME_TRACE_TEXT"); id = e ? atoi(e) : -1; }
    if (id < 0 || !RT()) return;
    uint32_t table = MEM32(RT() + 0x3167u + 4u * ((uint32_t)id / 0x1528u));
    if (!table) return;
    uint32_t obj = MEM32(table + 12u * ((uint32_t)id % 0x1528u) + 8u);
    char now[64] = "";
    if (obj) for (int i = 0; i < 63; i++) { now[i] = (char)MEM8(obj + 0x50u + i); if (!now[i]) break; }
    if (obj != last_obj || strcmp(now, last)) {
        fprintf(stderr, "[text] %d: object %08X \"%s\" at %lu (render state %d)\n", id, obj, now, (unsigned long)timeGetTime(), (int16_t)MEM16(0x1013CF40u)); fflush(stderr);
        last_obj = obj; memcpy(last, now, sizeof last);
    }
}
