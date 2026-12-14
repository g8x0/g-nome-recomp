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

typedef struct { uint32_t unit; int32_t owner; int killed; } pending_t;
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

int gnome_killfeed_enter(uint32_t id) {
    if (on < 0) { const char *e = getenv("GNOME_AI_KILL_MSG"); on = !(e && *e == '0'); }
    if (!on || !RT() || !G(982)) return 0;
    uint32_t fp = MEM32(RT() + FP_OFF);
    if (id == 5988) {                                              /* 2078's kill path is running */
        for (int i = 0; i < npend; i++) if (pend[i].unit == MEM32(fp)) pend[i].killed = 1;
        return 0;
    }
    if (id != 2078 || (int32_t)MEM32(fp - 4) != -1 || npend >= 8) return 0;
    uint32_t unit = MEM32(fp);
    saved_t s; save(&s); stack_top = s.esp;
    uint32_t nfp = frame(unit);
    run(st_owner, sizeof st_owner);
    int32_t owner = (int32_t)MEM32(nfp - 4);
    restore(&s);
    if (owner <= 0) return 0;                                      /* not a player's unit */
    pend[npend].unit = unit; pend[npend].owner = owner; pend[npend].killed = 0; npend++;
    return 1;
}

void gnome_killfeed_leave(void) {
    pending_t p = pend[--npend];
    if (!p.killed || !RT()) return;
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
    if (board == -2) { const char *e = getenv("GNOME_TEST_KOTH"); board = -1; if (e && *e) { board = atoi(e); const char *c = strchr(e, ','); if (c) leave = atoi(c + 1); } }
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

void gnome_koth_tick(void) {
    static int on = -1, shown;
    static int32_t last_now = -1, last_due = -2; static uint32_t last_pilot = 1;
    if (on < 0) { const char *e = getenv("GNOME_KOTH_TIMER"); on = !(e && *e == '0'); }
    if (!on || !RT()) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);                  /* 1 in a mission, 3 while it draws a frame */
    if (state == 3) return;
    if (state != 1 || !G(982) || G(984) != 9432u || !G(397)) { shown = 0; last_now = -1; last_due = -2; return; }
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
