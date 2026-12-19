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
#include <string.h>
const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */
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
    { extern void gnome_koth_tick(void); gnome_koth_tick(); }   /* killfeed.c: King of the Hill hold timer */
    { extern void gnome_scoreboard_tick(void); gnome_scoreboard_tick(); }   /* killfeed.c: scoreboard while F6 is held */
    { extern void gnome_pilothud_tick(void); gnome_pilothud_tick(); }   /* pilothud.c: health of the pilot on foot */
    { extern void gnome_spectate_board_tick(void); gnome_spectate_board_tick(); }   /* killfeed.c: the spectator's scoreboard (freecam.c) */
    { extern void gnome_modes_tick(void); gnome_modes_tick(); }   /* modes.c: multiplayer game modes */
    { extern void gnome_gamelist_tick(void); gnome_gamelist_tick(); }   /* gamelist.c: the public game list */
    { extern void gnome_replay_tick(void); gnome_replay_tick(); }   /* replay.c: kill-cam */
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

/* GNOME_TEST_KILL=N[,N2,...] (tests only): N seconds into a network mission, this copy
   destroys another player's latest unit as if its player had shot it, by
   running the game's own kill script 2078(unit, killer = this player, 0), the
   path every shot that kills takes. It pushes a frame the way the script VM
   does (locals at fp - 4k, rt+0x35CF), runs the script with RTLIB32's
   run-script 0x1001FCFE, and restores the frame and the registers.
   GNOME_TEST_KILL_BY=k[,k2,...] (one per kill) uses killer k instead (-1 = an AI unit, as AI
   units' property 77 is -1), for the AI-kills-a-player message (killfeed.c); "swap" has the
   other player kill this copy's own unit instead (the scoreboard's deaths), "self" or nothing is
   this player. Run kills on the host: a joiner's 2078 only asks the host to kill units in its
   own list G1987. */
void sub_1001FCFE(void); void sub_1011271E(void);
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
/* RENDER's GetProperty(ctx, unit, prop), wrapped while the test is armed: the
   game asks every unit's property 77 (the player it belongs to) all the time,
   which is how the test finds the other player's unit without guessing ids
   (GetProperty does not check them). */
static uint32_t seen_unit[32], seen_owner[32], killed[8]; static DWORD seen_at[32];
static void test_getprop(void) {
    uint32_t unit = MEM32(g_esp + 8), prop = MEM32(g_esp + 12);
    sub_1011271E();
    if (prop == 77 && g_eax && g_eax != 0xFFFFFFFFu && gnome_test_env("GNOME_TEST_KILL")) {   /* -1 = no player (AI units) */
        int slot = -1, oldest = 0;
        for (int i = 0; i < 32 && slot < 0; i++) if (seen_unit[i] == unit || !seen_unit[i]) slot = i;
        if (slot < 0) { for (int i = 1; i < 32; i++) if (seen_at[i] < seen_at[oldest]) oldest = i; slot = oldest; }   /* full: reuse the oldest */
        seen_unit[slot] = unit; seen_owner[slot] = g_eax; seen_at[slot] = timeGetTime();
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
    static int on = -1; if (on < 0) { const char *e = gnome_test_env("GNOME_TEST_KILL"), *t = getenv("GNOME_TRACE_PROP"); on = (e && atoi(e) > 0) || t; }
    return on && va == 0x1011271Eu ? trace_getprop : NULL;
}
void gnome_test_kill_tick(void) {
    static int armed = -1, nk, next_k; static DWORD start, at[8]; static char by[8][16];
    if (armed < 0) {
        const char *e = gnome_test_env("GNOME_TEST_KILL"), *k = gnome_test_env("GNOME_TEST_KILL_BY");
        while (e && *e && nk < 8) { int v = atoi(e); if (v > 0) { at[nk] = (DWORD)v * 1000u; by[nk][0] = 0; nk++; } e = strchr(e, ','); if (e) e++; }
        for (int i = 0; k && *k && i < nk; i++) { const char *c = strchr(k, ','); size_t n = c ? (size_t)(c - k) : strlen(k); if (n > 15) n = 15; memcpy(by[i], k, n); by[i][n] = 0; k = c ? c + 1 : NULL; }
        armed = nk > 0;
    }
    if (armed < 1 || armed > 2 || !RT()) return;
    if (armed == 1) {                                               /* wait for a network mission, then count from its start */
        static DWORD next; DWORD t = timeGetTime(); if ((int32_t)(t - next) >= 0) { next = t + 5000; fprintf(stderr, "[test-kill] waiting: render state %d, network game G982=%u, player G973=%u\n", (int16_t)MEM16(0x1013CF40u), G(982), G(973)); fflush(stderr); }
        if ((int16_t)MEM16(0x1013CF40u) != 1 || !G(982)) return;
        start = timeGetTime(); armed = 2; return;
    }
    if (next_k >= nk) { armed = 3; return; }
    if ((int32_t)(timeGetTime() - (start + at[next_k])) < 0) return;
    const char *who = by[next_k++];
    uint32_t me = G(973), my_id = G(2234), target = 0, other = 0;
    /* The other player's unit the game asked about most recently (units respawn with new ids, and a
       destroyed unit must never be picked again: running 2078 on it reads a freed object). */
    DWORD best = 0;
    for (int i = 0; i < 32; i++) if (seen_unit[i]) {
        int player = 0, dead = 0; for (int k = 0; k < 8; k++) { if (G(2022 + k) && G(2022 + k) == seen_owner[i]) player = 1; if (killed[k] == seen_unit[i]) dead = 1; }
        if (player && !dead && seen_owner[i] != my_id && seen_unit[i] != me && seen_at[i] >= best) { target = seen_unit[i]; other = seen_owner[i]; best = seen_at[i]; }
    }
    uint32_t killer = my_id;
    if (!strcmp(who, "swap")) { killer = other; target = me; }      /* the other player kills this copy's own unit */
    else if (*who && strcmp(who, "self")) killer = (uint32_t)atoi(who);
    if (!target || !killer) { fprintf(stderr, "[test-kill] no unit to destroy\n"); fflush(stderr); return; }
    if (next_k - 1 < 8) killed[next_k - 1] = target;
    uint32_t rt = RT(), fp = MEM32(rt + 0x35CFu), nfp = fp - 4u * 256u;
    MEM32(nfp) = target; MEM32(nfp - 4) = killer; MEM32(nfp - 8) = 0;
    fprintf(stderr, "[test-kill] destroying unit %u, killer player %d, at %lu\n", target, (int32_t)killer, (unsigned long)timeGetTime()); fflush(stderr);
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
    /* AI aiming/steering at GNOME_FRAME_MS 15/7. The AI's task step runs on its own ms timer (p19: 300 ms
       attacking, 2000 on guard), but scripts 2006 (-> 2013 turret yaw), 2014 (gun pitch) and 2032-2038
       (MoveInCircle/ToPursue/ToEvade/ToFollow/ToParallel/ToTrueLead) pass G1812 - the unit's LAST FRAME ms,
       set by update script 1723 - to RENDER as the dt of ONE acceleration step (FUN_1001c460): the turn rate
       grows by accel x G1812 and the gun pitches by rate x G1812 once per task step. In 1997 G1812 was the
       30 ms update tick (>= 31 ms, RENDER's due test); at 7 ms the turret's rate grew 4x slower and the gun
       pitched ~16-20x less per task step, so AI turrets lagged and guns barely elevated. While RENDER's view
       period is shortened, these scripts see at least the 30 ms the original gave them. Unit motion itself
       (L1 into UpdateTimeStep, StepTwist) keeps the real elapsed time. Never active at 30 ms. */
    uint32_t dt_saved = 0; int dt_fixed = 0;
    {
        uint32_t id = MEM32(g_esp + 4), view = MEM32(0x1013CFB0u);
        if (RT() && view && MEM32(view + 0xECu) == 6 && MEM32(view + 0xF4u) < 30u &&
            (id == 2006 || id == 2014 || (id >= 2032 && id <= 2038))) {
            dt_saved = G(1812);
            if ((int32_t)dt_saved < 30) { G(1812) = 30; dt_fixed = 1; }
        }
    }
    extern int gnome_killfeed_enter(uint32_t); extern void gnome_killfeed_leave(void);   /* killfeed.c */
    uint32_t sid = MEM32(g_esp + 4);
    /* Own-unit damage panel (sprite 976, bottom right): drawn by 980 (from 981, gauge 11) and by 2221
       (a manned station, also after every hit to it). A tester saw it as a solid blue silhouette instead
       of the green wireframe; it could not be reproduced. Log which script redraws it, for which unit,
       whenever that changes, so the next report's runtime.log shows the path. Quiet otherwise. */
    if ((sid == 980 || sid == 2221) && RT()) {
        static uint32_t last_sid, last_unit; uint32_t unit = G(973);
        if (sid != last_sid || unit != last_unit) {
            fprintf(stderr, "[panel] own panel drawn by script %u, player unit %u, target %u at %lu\n",
                    sid, unit, G(1811), (unsigned long)timeGetTime()); fflush(stderr);
            last_sid = sid; last_unit = unit;
        }
    }
    { extern void gnome_scriptmod_enter(uint32_t); gnome_scriptmod_enter(sid); }   /* scriptmod.c: mods' scripts */
    { extern void gnome_mapmod_enter(uint32_t); gnome_mapmod_enter(sid); }       /* mapmod.c: new network maps (before coop.c, which may take G2118) */
    /* coop.c: co-op campaign. A joiner skips the mission-ending scripts the host decides (ExecScript is
       stdcall: pop the return address and the id, return 1 as a script that ran). */
    { extern int gnome_coop_enter(uint32_t); if (gnome_coop_enter(sid)) { if (dt_fixed && RT()) G(1812) = dt_saved; g_esp += 8; g_eax = 1; return; } }
    { extern void gnome_fraglimit_enter(uint32_t); gnome_fraglimit_enter(sid); }   /* fraglimit.c: frag limit 1..20 */
    { extern uint32_t gnome_modes_enter(uint32_t); uint32_t sub = gnome_modes_enter(sid); if (sub) MEM32(g_esp + 4) = sub; }   /* modes.c: may run another script instead */
    int kill = gnome_killfeed_enter(sid);
    { extern void gnome_replay_script(uint32_t); gnome_replay_script(sid); }   /* replay.c: who hit the player, the player's death */
    /* Network lobby, joiner's TEAM column (a 1997 script bug). Lobby setup 7711 picks the team mode
       from this copy's own G1982 (deathmatch) / G1983 (team play): both -> 5 values, deathmatch
       alone -> G2353 = 0 (no TEAM column, no click region for the team cell, registered once by
       7715), else 3. On a joiner those are left over from the last setup screen or the last game
       joined; the host's settings (message 1008, 7745 at 0x117C) only ever switch teams OFF. So a
       player whose last game was a deathmatch without team play joins a co-op or team game with a
       blank, dead TEAM cell and stays "?" on everyone's list. Run 7711 on a joiner as if team play
       were on; 1008 then turns it off correctly when the host has no teams. */
    uint32_t dm = 0, tp = 0; int lobby = 0;
    if (sid == 7711 && RT() && G(2430) != 1) { dm = G(1982); tp = G(1983); G(1982) = 0; G(1983) = 1; lobby = 1; }
    extern int gnome_smartai_enter(uint32_t); extern void gnome_smartai_leave(uint32_t, int);   /* smartai.c */
    int smart = gnome_smartai_enter(sid);
    sub_1001FDC6();
    uint32_t ret = g_eax;
    gnome_smartai_leave(sid, smart);
    { extern void gnome_mapmod_leave(uint32_t); gnome_mapmod_leave(sid); }        /* mapmod.c: network ids past row 255 */
    if (lobby && RT() && !G(2349)) { G(1982) = dm; G(1983) = tp; }
    if (dt_fixed && RT()) G(1812) = dt_saved;
    if (kill) gnome_killfeed_leave();
    { extern void gnome_modes_leave(uint32_t); gnome_modes_leave(sid); }   /* modes.c */
    if (sid == 1965) { extern void gnome_recentre_untrack(void); gnome_recentre_untrack(); }   /* killfeed.c */
    { extern void gnome_coop_leave(uint32_t, uint32_t); gnome_coop_leave(sid, ret); g_eax = ret; }   /* coop.c */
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
