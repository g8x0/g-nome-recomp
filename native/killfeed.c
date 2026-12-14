/* "AI killed <player>" in network games.

   In 1997 a network game never announced a player killed by an AI unit. The
   kill script 2078(unit, killer, from_network) is passed the attacker's
   property 77, its owning DirectPlay player id; AI units have -1 (scripts 2042
   +0x52, 5939 +0xC4/+0x178), and 2078 +0x1CC only scores and announces when
   killer > 0 (5947 -> 7951 -> 7956 formats "%s killed %s", the BIN's only kill
   string, and 7959 shows it). So an AI kill of a player just respawned him.

   Here: when a network game's 2078 runs with killer -1 and reaches its kill
   path (it calls 5988(unit), which only the kill path does; the joiner's first
   call that only asks the host to kill ends before it), and the unit belongs to
   a player in the score table 7929, the player's name is fetched the way 7956
   does (TableGet(7929, row, 0), list 7940 into string 30), "AI killed <name>"
   is written to string 35 and the game's own 7959 shows it (same sprite 8078,
   text 8080, timer 12 -> 7961 hides it after 3 s, same G2367/G1828 checks).
   Every PC runs that kill path once (the host directly, the others through
   NetDPSendDestObj), so each shows it locally; nothing new goes on the wire.
   Statements are copied from the game's own scripts and run by RTLIB32's
   ExecStmt 0x1001F1F7 in a frame below the current one. GNOME_AI_KILL_MSG=0
   keeps the 1997 behaviour. */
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
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP_OFF 0x35CFu      /* current script frame: L0 at fp, L1 at fp-4 ... */
#define RET_OFF 0x3E1Fu     /* a script's return value */

void sub_1001F1F7(void);    /* ExecStmt(stmt, int *advance) */
void sub_1001FCFE(void);    /* run script(id) */
void sub_100227EE(void);    /* string id -> pointer (string variables are 1-based, 256 bytes) */

/* L1 = render.GetProperty(L0, 77): script 2078 +0x0000 with L3 -> L1, 47 -> 77 */
static const uint8_t st_owner[] = {0xaf,0x00,0x26,0x00,0x00,0x00, 0x04,0xff,0x13,0x00,0x00, 0x01,0x17,0x01,0x00,0x00,
    0x02,0xfe,0x13,0x00,0x00, 0x01,0x4d,0x00,0x00,0x00, 0x0d,0x04,0x00,0x00,0x00,0x02,0x00,0x00,0x00, 0x08,0x00,0x00};
/* L5 = TableGet(7929, L4, 0): script 7956 +0x0070 */
static const uint8_t st_row[] = {0xaf,0x00,0x2a,0x00,0x00,0x00, 0x04,0x03,0x14,0x00,0x00, 0x01,0x52,0x00,0x00,0x00,
    0x01,0xf9,0x1e,0x00,0x00, 0x02,0x02,0x14,0x00,0x00, 0x01,0x00,0x00,0x00,0x00, 0x0d,0x0c,0x00,0x00,0x00,0x03,0x00,0x00,0x00, 0x08,0x00};
/* run_list_item 7940 (default 7965) item L7: string 30 = that row's name. Script 7956 +0x02D8 */
static const uint8_t st_name[] = {0xd9,0x00, 0x04,0x1f,0x00,0x00, 0x1d,0x1f,0x00,0x00, 0x05,0x14,0x00,0x00, 0x01,0x00, 0x00,0x00};

typedef struct { uint32_t unit; int32_t owner, killer, kind; int killed; } pending_t;
static pending_t pend[8];
static int npend, on = -1;

typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, cur, fp, ret; } saved_t;
static void save(saved_t *s) { s->eax = g_eax; s->ecx = g_ecx; s->edx = g_edx; s->ebx = g_ebx; s->esp = g_esp; s->ebp = g_ebp; s->esi = g_esi; s->edi = g_edi; s->cur = g_cur_func; s->fp = MEM32(RT() + FP_OFF); s->ret = MEM32(RT() + RET_OFF); }
static void restore(const saved_t *s) { MEM32(RT() + FP_OFF) = s->fp; MEM32(RT() + RET_OFF) = s->ret; g_eax = s->eax; g_ecx = s->ecx; g_edx = s->edx; g_ebx = s->ebx; g_esp = s->esp; g_ebp = s->ebp; g_esi = s->esi; g_edi = s->edi; g_cur_func = s->cur; }

/* cdecl guest call; the caller restores g_esp */
static uint32_t call(void (*fn)(void), int n, const uint32_t *args) {
    for (int i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;                                  /* return address: the callee's ret pops it */
    fn();
    return g_eax;
}
/* Copies a statement onto the guest stack (below g_esp, which then moves under it) and runs it. */
static uint32_t stack_top;                                         /* the guest esp when we started */
static void run(const uint8_t *st, size_t len) {
    uint32_t at = (stack_top - 0x100u - (uint32_t)len) & ~3u, adv = at - 8u;
    for (size_t i = 0; i < len; i++) MEM8(at + i) = st[i];
    g_esp = adv - 16u;
    uint32_t args[2] = {at, adv};
    call(sub_1001F1F7, 2, args);
}

/* A frame for our locals below the current script's (2078 has six), L0 = unit. */
static uint32_t frame(uint32_t unit) {
    uint32_t nfp = MEM32(RT() + FP_OFF) - 4u * 64u;
    for (int i = 0; i < 8; i++) MEM32(nfp - 4u * (uint32_t)i) = 0;
    MEM32(nfp) = unit; MEM32(RT() + FP_OFF) = nfp;
    return nfp;
}

static int scoreboard_enabled(void);
static void scoreboard_death(const pending_t *p);
static int32_t getprop(uint32_t nfp, uint32_t unit, uint8_t prop);
static void scoreboard_script(uint32_t id, uint32_t fp);

int gnome_killfeed_enter(uint32_t id) {
    if (on < 0) { const char *e = getenv("GNOME_AI_KILL_MSG"); on = !(e && *e == '0'); }
    int board = scoreboard_enabled();
    if ((!on && !board) || !RT()) return 0;
    uint32_t fp = MEM32(RT() + FP_OFF);
    if (board) scoreboard_script(id, fp);                          /* lobby reset, frag limit */
    if (!G(982)) return 0;
    if (id == 5988) {                                              /* 2078's kill path is running */
        for (int i = 0; i < npend; i++) if (pend[i].unit == MEM32(fp)) pend[i].killed = 1;
        return 0;
    }
    /* every kill of a player's unit while the scoreboard counts deaths, else only AI kills (the message) */
    if (id != 2078 || npend >= 8 || (!board && (int32_t)MEM32(fp - 4) != -1)) return 0;
    uint32_t unit = MEM32(fp);
    int32_t killer = (int32_t)MEM32(fp - 4);
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(unit);
    run(st_owner, sizeof st_owner);
    int32_t owner = (int32_t)MEM32(nfp - 4), kind = 0;
    if (owner > 0 && board) kind = getprop(nfp, unit, 0);         /* < 100: a pilot, >= 100: a vehicle */
    restore(&s);
    if (owner <= 0) return 0;                                      /* not a player's unit */
    pending_t *q = &pend[npend++];
    q->unit = unit; q->owner = owner; q->killer = killer; q->kind = kind; q->killed = 0;
    return 1;
}

void gnome_killfeed_leave(void) {
    pending_t p = pend[--npend];
    if (!p.killed || !RT()) return;
    if (scoreboard_enabled()) scoreboard_death(&p);
    if (!on || p.killer != -1) return;
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(p.unit);
    int row = -1, rows = (int)G(2240);
    for (int r = 0; r < rows && r < 16 && row < 0; r++) {
        MEM32(nfp - 16) = (uint32_t)r;                             /* L4 */
        run(st_row, sizeof st_row);
        if ((int32_t)MEM32(nfp - 20) == p.owner) row = r;          /* L5 */
    }
    if (row >= 0) {
        MEM32(nfp - 28) = (uint32_t)row;                           /* L7 */
        run(st_name, sizeof st_name);
        uint32_t a30 = 30, a35 = 35;
        g_esp = s.esp - 0x200u;
        uint32_t name = call(sub_100227EE, 1, &a30);
        g_esp = s.esp - 0x200u;
        uint32_t dest = call(sub_100227EE, 1, &a35);
        if (name && dest) {
            char n[64]; int i = 0;
            for (; i < 63 && MEM8(name + i); i++) n[i] = (char)MEM8(name + i);
            n[i] = 0;
            char msg[256]; _snprintf(msg, sizeof msg - 1, "AI killed %s", n); msg[sizeof msg - 1] = 0;
            for (i = 0; msg[i]; i++) MEM8(dest + i) = (uint8_t)msg[i];
            MEM8(dest + i) = 0;
            g_esp = s.esp - 0x200u;
            uint32_t id = 7959;
            call(sub_1001FCFE, 1, &id);
            fprintf(stderr, "[kill] %s (unit %u, player %d)\n", msg, p.unit, p.owner); fflush(stderr);
        }
    }
    restore(&s);
}

/* Recentre (Space, script 1965) also turns auto-tracking off. With tracking on (property 68, T),
   script 2013 swung the torso straight back to the target, so the press seemed to do nothing.
   Runs the game's own "tracking off" call, script_1993(0) copied from script 1992 +0x50, which
   clears 68/23/111 and plays the same cue as pressing T; only when tracking is on, and only for
   the player's own unit (local input; nothing goes on the wire). GNOME_RECENTRE_UNTRACK=0 keeps
   the 1997 behaviour. */
/* L1 = render.GetProperty(L0, 68): st_owner with 77 -> 68 */
static const uint8_t st_track[] = {0xaf,0x00,0x26,0x00,0x00,0x00, 0x04,0xff,0x13,0x00,0x00, 0x01,0x17,0x01,0x00,0x00,
    0x02,0xfe,0x13,0x00,0x00, 0x01,0x44,0x00,0x00,0x00, 0x0d,0x04,0x00,0x00,0x00,0x02,0x00,0x00,0x00, 0x08,0x00,0x00};
/* script_1993(0): script 1992 +0x0050 */
static const uint8_t st_untrack[] = {0xaf,0x00,0x1a,0x00,0x00,0x00, 0x01,0xc9,0x07,0x00,0x00, 0x01,0x00,0x00,0x00,0x00,
    0x0e,0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00};

void gnome_recentre_untrack(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("GNOME_RECENTRE_UNTRACK"); en = !(e && *e == '0'); }
    if (!en || !RT() || !G(973)) return;
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(G(973));
    run(st_track, sizeof st_track);
    if (MEM32(nfp - 4)) {
        run(st_untrack, sizeof st_untrack);
        fprintf(stderr, "[aim] recentre: auto-tracking off\n"); fflush(stderr);
    }
    restore(&s);
}

/* King of the Hill: how long the Citadel has been held, on screen.

   The map's text says "First team to occupy the Citadel for 1 minute wins", and in 1997 nothing on
   screen counted it. The game's own rules (scripts 9437-9439): the Citadel is G397 (row 17 of object
   table 9436); its "unit changes hands" hook G984 = 9432 runs on every copy when a pilot boards it (the
   boarding player's copy directly, the others through NetDPSendSteal/Stole -> 2240) and sets the
   deadline G2514 = G1868 + 60, G1868 being the mission clock in seconds (script 2571, timer 13, +1 each
   1000 ms). Its "pilot gets out" hook G983 = 9433 sets G2514 = -1. Its update script 9434 checks
   G1868 >= G2514: on the occupant's own copy (unit == G973) with a pilot aboard (property 78) it sends
   message 1700 with the pilot's team (2081 -> property 54) and wins (2246); every copy then wins or
   loses by team (5991). An enemy cannot board a held Citadel (2240 +0x480 plays cue 134 instead), so
   the hold is only lost by getting out (eject, or the Citadel destroyed: 9431 fails the mission).

   Here, every service tick in a King of the Hill network mission (G984 == 9432): while G2514 > 0 and
   the Citadel has a pilot, "Team 1 holds the Citadel - 0:42" (team = property 54 + 1, the lobby's
   T1/T2: 5954; with deathmatch and no team play 5940 gives each player his own side, so the player's
   name instead) goes into string 35 and the kill message's own text 8080 / sprite 8078 show it (7959's
   statements, without its 3 s hide timer), updated when the clock ticks; the kill message's cue
   (script_334(75, ...)) plays once when a hold starts. When the hold ends it is hidden the way 7961
   hides a kill message. Everything is read from state every copy keeps (G397, G2514, G1868 and the
   Citadel's properties), so nothing new goes on the wire. While the game's own timer 12 is pending (a
   kill or "left the game" message is up, 3 s) it is left alone and comes back after.
   GNOME_KOTH_TIMER=0 keeps the 1997 behaviour.
   GNOME_TEST_KOTH=board[,leave] (tests only): at mission second `board` this copy's unit boards the
   Citadel (script_2240(G973, G397, 1), the path a remote boarding takes), at `leave` it gets out
   (script 1943, the player's own exit). */
/* L1 = render.GetProperty(L0, prop): st_owner with the property byte at [22] */
static int32_t getprop(uint32_t nfp, uint32_t unit, uint8_t prop) {
    uint8_t st[sizeof st_owner]; memcpy(st, st_owner, sizeof st); st[22] = prop;
    MEM32(nfp) = unit; MEM32(nfp - 4) = 0;
    run(st, sizeof st);
    return (int32_t)MEM32(nfp - 4);
}
/* text_set 8080 <- string 35, and script_334(75, 0, 0, 1) (the cue): script 7959 +0x001E, +0x0030 */
static const uint8_t st_text[] = {0xc2,0x00, 0x90,0x1f,0x00,0x00, 0x00,0x00,0x00,0x00, 0x23,0x00,0x00,0x00, 0x00,0x00,0x00,0x00};
static const uint8_t st_cue[] = {0xaf,0x00,0x2a,0x00,0x00,0x00, 0x01,0x4e,0x01,0x00,0x00, 0x01,0x4b,0x00,0x00,0x00,
    0x01,0x00,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00, 0x01,0x01,0x00,0x00,0x00, 0x0e,0x00,0x00,0x00,0x00, 0x04,0x00,0x00,0x00, 0x00,0x00};
/* SpriteMsg(8078, 2, 0, 1, 0): script 7959 +0x005A; SpriteMsg(8078, 8): script 7961 +0x0008 */
static const uint8_t st_show[] = {0xaf,0x00,0x2e,0x00,0x00,0x00, 0x01,0xce,0x00,0x00,0x00, 0x01,0x8e,0x1f,0x00,0x00,
    0x01,0x02,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00, 0x01,0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00,
    0x0d,0x00,0x00,0x00,0x00, 0x05,0x00,0x00,0x00, 0x00};
/* SpriteMsg(8078, 2, 1, 1, 0): message 2's arguments are the cels to draw, then a flag (0x1003E647, which
   wants at least two cels), so this is the text alone without the kill box (cel 0, bitmap 8079) */
static const uint8_t st_board[] = {0xaf,0x00,0x2e,0x00,0x00,0x00, 0x01,0xce,0x00,0x00,0x00, 0x01,0x8e,0x1f,0x00,0x00,
    0x01,0x02,0x00,0x00,0x00, 0x01,0x01,0x00,0x00,0x00, 0x01,0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00,
    0x0d,0x00,0x00,0x00,0x00, 0x05,0x00,0x00,0x00, 0x00};
static const uint8_t st_hide[] = {0xaf,0x00,0x20,0x00,0x00,0x00, 0x01,0xce,0x00,0x00,0x00, 0x01,0x8e,0x1f,0x00,0x00,
    0x01,0x08,0x00,0x00,0x00, 0x0d,0x00,0x00,0x00,0x00, 0x02,0x00,0x00,0x00, 0x00,0x00};

/* a player's name from the score table, as 7956 does: TableGet(7929, row, 0) == id, list 7940 -> string 30 */
static int player_name(uint32_t nfp, int32_t owner, char *out, size_t size) {
    int row = -1, rows = (int)G(2240);
    for (int r = 0; r < rows && r < 16 && row < 0; r++) {
        MEM32(nfp - 16) = (uint32_t)r;                             /* L4 */
        run(st_row, sizeof st_row);
        if ((int32_t)MEM32(nfp - 20) == owner) row = r;            /* L5 */
    }
    if (row < 0) return 0;
    MEM32(nfp - 28) = (uint32_t)row;                               /* L7 */
    run(st_name, sizeof st_name);
    uint32_t a30 = 30; g_esp = stack_top - 0x200u;
    uint32_t name = call(sub_100227EE, 1, &a30);
    if (!name) return 0;
    size_t i = 0;
    for (; i + 1 < size && MEM8(name + i); i++) out[i] = (char)MEM8(name + i);
    out[i] = 0;
    return i > 0;
}

static int timer_pending(uint32_t id) {                            /* RTLIB32's timer table, see timertrace.c */
    int n = (int)MEM32(RT() + 0x3D3Bu);
    for (int i = 0; i < n && i < 20; i++) if (MEM32(RT() + 0x3B4Fu + 18u * (uint32_t)i + 8u) == id) return 1;
    return 0;
}

static void koth_test(uint32_t nfp, int32_t now) {
    static int board = -2, leave = -1;
    if (board == -2) { const char *e = gnome_test_env("GNOME_TEST_KOTH"); board = -1; if (e && *e) { board = atoi(e); const char *c = strchr(e, ','); if (c) leave = atoi(c + 1); } }
    uint32_t id = 0;
    if (board > 0 && now >= board) {
        fprintf(stderr, "[koth-test] second %d: unit %u boards the Citadel %u\n", now, G(973), G(397)); fflush(stderr);
        board = 0; id = 2240;
        MEM32(nfp) = G(973); MEM32(nfp - 4) = G(397); MEM32(nfp - 8) = 1;
    } else if (leave > 0 && now >= leave) {
        fprintf(stderr, "[koth-test] second %d: getting out (script 1943), player unit %u\n", now, G(973)); fflush(stderr);
        leave = 0; id = 1943;
    }
    if (!id) return;
    g_esp = stack_top - 0x200u;
    call(sub_1001FCFE, 1, &id);
}

static int board_up;                                               /* the scoreboard is in the kill-message box */
int gnome_scoreboard_up(void) { return board_up; }                 /* modes.c leaves the box alone meanwhile */

void gnome_koth_tick(void) {
    static int on = -1, shown;
    static int32_t last_now = -1, last_due = -2; static uint32_t last_pilot = 1;
    if (on < 0) { const char *e = getenv("GNOME_KOTH_TIMER"); on = !(e && *e == '0'); }
    if (!on || !RT()) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);                  /* 1 in a mission, 3 while it draws a frame */
    if (state == 3) return;
    if (state != 1 || !G(982) || G(984) != 9432u || !G(397)) { shown = 0; last_now = -1; last_due = -2; return; }
    if (board_up) { shown = 0; last_now = -1; return; }            /* the scoreboard has the box; shown again after */
    int32_t now = (int32_t)G(1868), due = (int32_t)G(2514);
    int busy = timer_pending(12);                                  /* the game's own message is up */
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(G(397));
    if (now != last_now) koth_test(nfp, now);
    uint32_t pilot = (uint32_t)getprop(nfp, G(397), 78);
    if (now == last_now && due == last_due && pilot == last_pilot && (busy || shown)) { restore(&s); return; }
    int holding = pilot && due > 0 && !G(2367) && !G(1828);
    if (holding && !busy) {
        char who[64] = "", msg[96];
        int32_t team = getprop(nfp, pilot, 54), owner = getprop(nfp, G(397), 77);
        if (G(1982) && !G(1983)) { if (owner <= 0 || !player_name(nfp, owner, who, sizeof who)) strcpy(who, "Someone"); }
        else _snprintf(who, sizeof who, "Team %d", team + 1);
        int left = due - now; if (left < 0) left = 0;
        _snprintf(msg, sizeof msg - 1, "%s holds the Citadel - %d:%02d", who, left / 60, left % 60); msg[sizeof msg - 1] = 0;
        uint32_t a35 = 35; g_esp = s.esp - 0x200u;
        uint32_t dest = call(sub_100227EE, 1, &a35);
        if (dest) {
            int i = 0; for (; msg[i]; i++) MEM8(dest + i) = (uint8_t)msg[i];
            MEM8(dest + i) = 0;
            run(st_text, sizeof st_text);
            if (due != last_due || !last_pilot) run(st_cue, sizeof st_cue);
            run(st_show, sizeof st_show);
            if (!shown || due != last_due) { fprintf(stderr, "[koth] %s (second %d, pilot %u, team %d, player %d)\n", msg, now, pilot, team, owner); fflush(stderr); }
            shown = 1;
        }
    } else if (!holding && shown) {
        if (!busy) run(st_hide, sizeof st_hide);
        fprintf(stderr, "[koth] the Citadel is no longer held (second %d, deadline %d, pilot %u)\n", now, due, pilot); fflush(stderr);
        shown = 0;
    } else if (busy) shown = 0;                                    /* shown again when the message is gone */
    last_now = now; last_due = due; last_pilot = pilot;
    restore(&s);
}

/* Scoreboard: hold F6 in a network mission.

   What 1997 keeps (scripts 7929-7964): score table 7929 has a row per player (col 0 the DirectPlay
   id, own player in row 0 on every copy, so rows differ between copies), and cols 5-9 are the end-of-
   match screen's numbers (7950): 5 team wins (7955), 6 kills = frags (7951 from 5947), 7 vehicles
   destroyed (7952, kill path 2078 for a unit of class >= 100), 8 damage dealt (7953), 9 damage taken
   (7954). 2078 scores a frag (5947) for a pilot (class < 100) and for a vehicle (a HAWC) without
   property 100,
   only when the killer is a player (> 0) and the unit's property 77 names another player: an empty
   vehicle has 77 = 0 (getting out, 2241, clears it on every copy, remote ones through 5977), so it
   scores nothing. Every copy runs the kill path (the host directly, the others through
   NetDPSendDestObj) and adds the frag itself, and the victim's own copy then sends the killer's whole
   row (7963, message 1006; 7964 overwrites it everywhere), so col 6 is the same on every copy. The
   frag limit is G2039[i] (5952, from the setup's limit, 10000 = none), counted down by 5947; at 0 the
   killer wins. Nothing showed any of it until the match had ended, and no action in table 2544 or
   key_bind statement reads 7929 in play. Deaths are not kept at all.

   Here: a death is counted on every copy from the same kill path every copy runs (2078 reaching 5988)
   when the unit is a player's pilot (property 77 a player, class, property 0, below 100: the player's
   own unit, G973 on foot; 22 and 23 in the tests). Whoever the killer: an AI's kill (killer -1) scores
   no frag, as in 1997, but is a death. A HAWC or other vehicle (class >= 100) is never a death by
   itself. Getting out (Backspace, 1942 -> 1943 -> 2241) clears its 77 and 78 on every copy, so
   destroying it empty reaches the kill path with no owner: no death, and in 1997 no frag either (5947
   ends on property 77 = 0; only col 7 counts it). Destroying it manned runs its death script 2278:
   without property 100 that kills the pilot inside through 2078 (killer 0: one death, from the
   pilot's own kill path, and no second frag; the vehicle's frag was scored by the outer 2078), with
   property 100 it puts him out alive through 2241 (no death, and 1997 scored no frag for that
   vehicle either, only col 7). Reset with the table when the lobby opens (7715).

   While F6 is held (not bound by any of the four key-map presets, any key_bind, the gamepad or mouse
   look) the kill message's own text 8080 / sprite 8078 become the board: a panel in the kill-message
   box's black and green (bitmap 8079's colours, index 181 fill, 132 border) with "Pilot Kills Deaths",
   a rule, one line per player, sorted by kills, then fewer deaths, then player id, so every copy lists
   them in the same order, and the frag limit; kills read "3/10" against a deathmatch frag limit. It
   stands on the kill box's left end (x 13-228, its bottom line on the box's top one, y 300; the box is
   not drawn while it is up): 2 players reach up to y 225, 8 up to y 117, clear of the heading gauge in
   every cockpit (y >= 305 in the Sentry-style ones, x >= 265 in the others), of their pitch ladders
   (x >= 240) and of the crosshair. How: the text object's position, width and height (+0x32/+0x36/+0x3A/+0x3E; RTLIB32
   0x10020D8F sizes the bitmap DrawText writes into from them, one pixel more each way, and 0x10020B9E
   places the cel by its centre) are set for the board and put back after, the sprite is shown with
   only its text cel, and the bitmap is painted as it is read back (graphics.c game_getdibits ->
   gnome_board_paint): index 0 (transparent) becomes the fill, the border and rule are drawn. A kill
   message or the King of the Hill timer that was up is shown again when the key is let go.
   GNOME_SCOREBOARD=0 turns it all off. */
#define BOARD_KEY VK_F6
#define BOARD_LINE 18                                              /* text 8080's font height */
#define COL_W 216                                                  /* the board: x 13-228 */
#define BOARD_BOTTOM 297                                           /* its bottom border lands on y 300, the kill box's top */
#define FILL 181
#define EDGE 132
typedef struct { int32_t id; int deaths; } death_t;
static death_t deaths[16];
static int ndeaths;
static int32_t frag_limit;                                         /* 0 = none */
static uint32_t board_obj; static int board_h;                     /* the bitmap gnome_board_paint fills */

static int scoreboard_enabled(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("GNOME_SCOREBOARD"); en = !(e && *e == '0'); }
    return en;
}
static void scoreboard_script(uint32_t id, uint32_t fp) {
    if (id == 7715) { ndeaths = 0; frag_limit = 0; }               /* the lobby clears table 7929 */
    else if (id == 5952) { int32_t n = (int32_t)MEM32(fp); frag_limit = n > 0 && n < 10000 ? n : 0; fprintf(stderr, "[score] frag limit %d\n", n); fflush(stderr); }
}
static int deaths_of(int32_t id) { for (int i = 0; i < ndeaths; i++) if (deaths[i].id == id) return deaths[i].deaths; return 0; }
static void scoreboard_death(const pending_t *p) {
    if (p->kind >= 100) {                                          /* a vehicle: its pilot's own kill path decides */
        fprintf(stderr, "[score] player %d's vehicle %u (class %d, killer %d) destroyed: not a death\n", p->owner, p->unit, p->kind, p->killer); fflush(stderr);
        return;
    }
    int i = 0; while (i < ndeaths && deaths[i].id != p->owner) i++;
    if (i == ndeaths) { if (ndeaths >= 16) return; deaths[ndeaths].id = p->owner; deaths[ndeaths].deaths = 0; ndeaths++; }
    deaths[i].deaths++;
    fprintf(stderr, "[score] player %d lost unit %u (class %d, killer %d): %d deaths\n", p->owner, p->unit, p->kind, p->killer, deaths[i].deaths); fflush(stderr);
}
/* L5 = TableGet(7929, L4, col): st_row with the column at [27] */
static int32_t table_get(uint32_t nfp, int row, uint8_t col) {
    uint8_t st[sizeof st_row]; memcpy(st, st_row, sizeof st); st[27] = col;
    MEM32(nfp - 16) = (uint32_t)row; MEM32(nfp - 20) = 0;
    run(st, sizeof st);
    return (int32_t)MEM32(nfp - 20);
}
static uint32_t text_object(uint32_t id) {                         /* see gnome_texttrace_tick in timertrace.c */
    uint32_t table = MEM32(RT() + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u) + 8u) : 0;
}
static int board_key(void) {
    extern int gnome_key_physical(int vk); extern int gnome_probe_isolated(void);
    if (!gnome_key_physical(BOARD_KEY)) return 0;
    if (gnome_probe_isolated()) return 1;
    DWORD pid = 0; HWND f = GetForegroundWindow(); if (f) GetWindowThreadProcessId(f, &pid);
    return pid == GetCurrentProcessId();
}

/* The board's bitmap as RTLIB32 reads it back (palette indices, 0 = transparent): text moved 3 pixels
   right (where the kill message's text starts in its box), the column and the box filled and edged. */
void gnome_board_paint(uint32_t obj, uint8_t *bits, int w, int h, int stride, int bottom_up, int start, int lines) {
    if (!board_up || obj != board_obj || w != COL_W || h != board_h) return;
    for (int r = 0; r < lines; r++) {
        int y = bottom_up ? h - 1 - (start + r) : start + r;
        if (y < 0 || y >= h) continue;
        uint8_t *row = bits + (size_t)r * (size_t)stride;
        memmove(row + 3, row, (size_t)(w - 3)); row[0] = row[1] = row[2] = 0;
        for (int x = 0; x < w; x++) {
            int edge = y == 0 || y == h - 1 || x == 0 || x == w - 1 || y == BOARD_LINE + 3;   /* + a rule under the header */
            if (edge) row[x] = EDGE; else if (!row[x]) row[x] = FILL;
        }
    }
}

typedef struct { int32_t id, kills, deaths; char name[32]; } row_t;
static char spec_board[512]; static int32_t spec_ids[8]; static char spec_names[8][32]; static int spec_n;
static int build_board(uint32_t nfp, char *out, size_t size, int *lines) {
    row_t r[16]; int n = 0, rows = (int)G(2240);
    for (int i = 0; i < rows && i < 16; i++) {
        int32_t id = table_get(nfp, i, 0);
        if (!id) continue;
        r[n].id = id; r[n].kills = table_get(nfp, i, 6); r[n].deaths = deaths_of(id);
        if (!player_name(nfp, id, r[n].name, sizeof r[n].name)) _snprintf(r[n].name, sizeof r[n].name, "Player %d", n + 1);
        r[n].name[8] = 0;
        n++;
    }
    for (int i = 1; i < n; i++) for (int j = i; j > 0; j--) {     /* the same order on every copy */
        row_t *a = &r[j - 1], *b = &r[j];
        int swap = b->kills > a->kills || (b->kills == a->kills && (b->deaths < a->deaths || (b->deaths == a->deaths && b->id < a->id)));
        if (!swap) break;
        row_t t = *a; *a = *b; *b = t;
    }
    int limit = frag_limit && G(1982) && !G(1983) ? frag_limit : 0;   /* per player only without team play */
    size_t at = 0; *lines = 0;
    at += _snprintf(out + at, size - at, "%-8s %5s %6s", "Pilot", "Kills", "Deaths"); (*lines)++;
    for (int i = 0; i < n && i < 8 && at + 64 < size; i++) {
        char k[16];
        if (limit) _snprintf(k, sizeof k, "%d/%d", r[i].kills, limit); else _snprintf(k, sizeof k, "%d", r[i].kills);
        at += _snprintf(out + at, size - at, "\n%-8s %5s %6d", r[i].name, k, r[i].deaths); (*lines)++;
    }
    if (limit) at += _snprintf(out + at, size - at, "\nFirst to %d kills", limit);
    else if (frag_limit) at += _snprintf(out + at, size - at, "\nTeam frag limit %d", frag_limit);
    else at += _snprintf(out + at, size - at, "\nNo frag limit");
    (*lines)++;
    out[at < size ? at : size - 1] = 0;
    spec_n = 0;                                                    /* the spectator's names (freecam.c) */
    for (int i = 0; i < n && i < 8; i++) { spec_ids[i] = r[i].id; memcpy(spec_names[i], r[i].name, sizeof spec_names[i]); spec_n++; }
    return n;
}

/* The spectator's big scoreboard (freecam.c): the same table, rebuilt twice a second between frames while
   someone watches with it shown, and the players' names for "SPECTATING <name>". */
void gnome_spectate_board_tick(void) {
    extern int gnome_freecam_wants_board(void), gnome_freecam_active(void);
    static DWORD next;
    if (!RT() || !G(982) || !gnome_freecam_active() || (int16_t)MEM16(0x1013CF40u) != 1) return;
    DWORD now = GetTickCount();
    if ((int32_t)(now - next) < 0) return;
    next = now + 500;
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(0); int lines;
    build_board(nfp, spec_board, sizeof spec_board, &lines);
    restore(&s);
}
const char *gnome_spectate_board(void) { return spec_board; }
int gnome_spectate_name(int32_t id, char *out, size_t size) {
    for (int i = 0; i < spec_n; i++) if (spec_ids[i] == id) { _snprintf(out, size, "%s", spec_names[i]); out[size - 1] = 0; return 1; }
    return 0;
}

void gnome_scoreboard_tick(void) {
    static uint32_t obj, geo0[4]; static char shown[256]; static int msg_was;
    if (!scoreboard_enabled() || !RT()) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);
    if (state == 3) return;
    int held = state == 1 && G(982) && board_key();
    if (!held && !board_up) return;
    if (board_up && (!held || text_object(8080) != obj)) {         /* let go (or the mission ended): put the box back */
        board_up = 0; board_obj = 0;
        if (obj && text_object(8080) == obj) {
            for (int i = 0; i < 4; i++) MEM32(obj + 0x32u + 4u * (uint32_t)i) = geo0[i];
            saved_t s; save(&s); stack_top = s.esp;
            if (state == 1 && timer_pending(12)) { run(st_text, sizeof st_text); run(st_show, sizeof st_show); }   /* the kill message (string 35) */
            else run(st_hide, sizeof st_hide);
            restore(&s);
        }
        obj = 0; shown[0] = 0;
        fprintf(stderr, "[score] board hidden\n"); fflush(stderr);
        return;
    }
    uint32_t o = text_object(8080);
    if (!o) return;
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(0);
    char text[256]; int lines;
    build_board(nfp, text, sizeof text, &lines);
    int msg = timer_pending(12);
    char now[256]; int i = 0; for (; i < 255 && MEM8(o + 0x50u + i); i++) now[i] = (char)MEM8(o + 0x50u + i); now[i] = 0;
    /* redraw when the numbers change, when a kill message took the text, or when its hide timer (7961) hid the sprite */
    if (!board_up || strcmp(text, shown) || strcmp(now, text) || (msg_was && !msg)) {
        if (!board_up) { obj = o; for (i = 0; i < 4; i++) geo0[i] = MEM32(o + 0x32u + 4u * (uint32_t)i); }
        int h = BOARD_LINE * lines + 4;                            /* 6 pixels above the first glyphs and below the last */
        MEM32(o + 0x32u) = geo0[0] - 3u;                           /* left edge on the kill box's (x 13) */
        /* the cel is placed by its centre (0x10020B9E, DT_VCENTER): the 24-high kill message's top is at y 300 */
        MEM32(o + 0x36u) = geo0[1] + (uint32_t)(BOARD_BOTTOM - h - 300 + h / 2 - 12);   /* top = 300 + dy - (h - 24) / 2 */
        MEM32(o + 0x3Au) = COL_W - 1;                              /* 0x10020D8F makes the bitmap one pixel wider and taller */
        MEM32(o + 0x3Eu) = (uint32_t)h - 1;
        board_obj = o; board_h = h; board_up = 1;
        uint32_t a35 = 35; g_esp = s.esp - 0x200u;
        uint32_t dest = call(sub_100227EE, 1, &a35);
        if (dest) {
            char keep[256]; for (i = 0; i < 255 && MEM8(dest + i); i++) keep[i] = (char)MEM8(dest + i); keep[i] = 0;
            for (i = 0; text[i]; i++) MEM8(dest + i) = (uint8_t)text[i];
            MEM8(dest + i) = 0;
            run(st_text, sizeof st_text);
            for (i = 0; keep[i]; i++) MEM8(dest + i) = (uint8_t)keep[i];   /* string 35 is the kill message's: put it back */
            MEM8(dest + i) = 0;
            run(st_board, sizeof st_board);
            if (strcmp(text, shown)) {
                fprintf(stderr, "[score] board (%s):\n%s\n", G(2430) == 1 ? "host" : "joiner", text); fflush(stderr);
                strcpy(shown, text);
            }
        }
    }
    msg_was = msg;
    restore(&s);
}
