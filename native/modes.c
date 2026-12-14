/* Multiplayer game modes: Hijack, Pilots only, Last pilot standing, Hold the beacon.

   What 1997 has (G-NOME.BIN, read 2026-12-14): a deathmatch (G1982 = 1) starts every player ON FOOT:
   the map script (e.g. 9358/9360) gives slot i a pilot from placement row G748[i] (G738[i] = the unit,
   class < 100) and parks one empty HAWC per slot from row G768[i] (G758[i], property 77 = 0). Pilots
   board an empty HAWC with script 2240 (a joiner asks the host: NetDPSendSteal, the host answers
   NetDPSendStole and every copy runs 2240), get out with 1942 -> 1943 -> 2241 (NetDPSendEject). A
   boarded HAWC carries the player in property 77 and the pilot in 78. Kills: every copy runs the kill
   path 2078 (the host directly, the others through NetDPSendDestObj); 5947 scores the frag (7951 ->
   7956: score table 7929 column 6 + "%s killed %s") and counts G2039[slot] down from the frag limit
   (G1986, set by 5953 -> 5952 at mission start; 10000 = none); at 0 the scorer's copy wins (2246) and
   every other copy loses (2249). A dead player respawns from 5950 -> 5948 (a new pilot, G738[slot]),
   a dead HAWC from 5949 when HAWC Regeneration (G1985) is on.
   The setup screen (7543) has two radio arrows, DEATHMATCH (sprite 6062) and COOPERATIVE (6096); both
   run 7547 with the clicked sprite in L0, and 7547 simply flips G1982. The map's description is text
   7594 in sprite 7593 (7555 refills it from list G2188 into string 16). The host sends the setup to
   joiners as message 1008 (7746 on a joiner's request, 7747 when the setup closes): 9 words
   G1981, G2118, G1982, G1983, G1984, G1985, G1986, G2079, G2080 = 36 bytes; a joiner's 7745 receives
   it into G2243 (320 bytes room) and copies words 1..8.

   Here:
   - Setup: with deathmatch on, clicking the DEATHMATCH arrow again steps the deathmatch variant:
     Deathmatch -> Hijack -> Pilots only -> Last pilot standing -> Hold the beacon -> Deathmatch (7547
     is swapped for script 322 (a lone `end`) for that click). COOPERATIVE, or DEATHMATCH from co-op,
     work as before (and co-op is always the plain game). The variant's name and rules replace the
     map description while it is not plain deathmatch.
   - Message 1008 grows by one word (36 -> 40 bytes, patched in 7746/7747's DPSendMsg statement):
     word 9 = 'GNM' << 8 | mode, set just before those scripts fill words 0..8. Joiners read it as
     DPReceiveMsg (NETGN 0x10203D1F) returns a 1008; a 36-byte 1008 (an unpatched host) means plain
     deathmatch. An unpatched joiner gets 40 bytes into its 320-byte buffer and copies words 1..8 as
     always: it plays plain deathmatch rules for itself (see "Unpatched copies" below).
   - In the match, rules are decided by the host only (G2430 == 1) and sent to every copy as an
     in-game message 1090 (NetDPSendMsg(0, 1, ...), NETGN's reliable layer, the same call 7963 makes
     for message 1006): {1090, 'GNMD', kind, a, b, c, d}. Copies pick it up after the game's own
     message dispatcher 7966 has run (it ignores types it does not know, so do unpatched copies).
     Every copy, the host included, applies an event the same way: a point goes into score table
     7929 column 6 of the scorer's row (the column the F6 scoreboard and the end screen show), the
     scorer's G2039 counts down like 5947 does, and at 0 the scorer's copy wins (2246(4000, 0)) and
     the others lose (2249(4000)). Messages show in the kill-message box (string 35, text 8080 in
     sprite 8078, as 7959 does; a running countdown as King of the Hill's in killfeed.c does).
   - Hijack: a HAWC belongs to the player who parked next to it (G758[slot] at mission start) or, after
     that, to whoever last completed a hijack of it. Board a HAWC that belongs to another player (to
     another team with team play) and stay in it for 30 s: one point, and the HAWC is yours. Getting
     out or dying before that ends the attempt. Kills score nothing (5947 is swapped for 322 on every
     patched copy; the "X killed Y" message is still shown through 7956 with 0 points).
   - Pilots only: every HAWC is put out of reach at mission start on every copy: property 77 = -1000
     (2240 refuses such a unit, as it does the Citadel) and parked at (0, 1000, 0) like the game parks
     unused units (5939). Players spawn and respawn on foot as in any deathmatch. Kills score as usual.
   - Last pilot standing: each player has as many lives as the frag limit (Unlimited = 3). The host
     counts deaths from the kill path (2078 reaching 5988 for a player's pilot, like the scoreboard);
     a player with no lives left is out: his copy shows it and leaves the match with a loss (2249).
     (An eliminated host stays in as a ghost - his game carries the session - and no longer counts.)
     A safe zone shrinks around the middle of the spawn points: from past the farthest spawn to 250
     units over 4 minutes. Outside it a unit takes a hit every 2 s (its owner's copy runs the game's
     damage script on it: 2291 on a pilot's torso, or 2078 after 10 s outside in a HAWC); the HUD line
     shows the zone and how far out you are. The last player (or team) with lives wins. Kills still
     show; frags don't end the match (G2039 is set to 10000).
   - Hold the beacon: the beacon is the middle of the spawn points. A player alone within 120 units of it
     earns a point every 10 s there; the HUD shows its distance and bearing and who holds it. Kills
     score nothing.
   Unpatched copies: a joiner without this code plays plain deathmatch for itself; its points still
   arrive in its score table if it is in the game (they are only sent to patched copies' rules, so its
   table differs). All copies should run this version for a mode; the setup text says so.
   GNOME_GAME_MODES=0 keeps the 1997 setup and rules. GNOME_TRACE_MODES=1 logs every decision.
   GNOME_TEST_MODES=act@sec[,act@sec...] (tests only): board:<slot|own|rival> (this pilot boards G758[slot], own = his slot's, rival = the first other player's;
   facing it first: PointAtXZ, then 2240(G973, hawc, 0), the networked request), out (1943, getting
   out), mode:<n> (choose mode n on the setup screen), lives:<n>, zone:<seconds> (last pilot standing: lives, shrink time),
   kill:rival (the host kills the other player's unit, killer -1), die (this copy's unit is killed by an AI, 2078
   with killer -1, run on the host for the host only), go:<x>:<z> (move this copy's unit there). */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"

const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */
typedef void (*recomp_func_t)(void);

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP_OFF 0x35CFu      /* current script frame: L0 at fp, L1 at fp-4 ... */
#define RET_OFF 0x3E1Fu     /* a script's return value */
#define LV(i) (0x13FEu + (uint32_t)(i))   /* variable id of local Li */
#define SLOTRES(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                     MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)

void sub_1001F1F7(void);    /* ExecStmt(stmt, int *advance) */
void sub_1001FCFE(void);    /* run script(id) */
void sub_100227EE(void);    /* string id -> pointer */
void sub_1001186A(void);    /* load resource (id, type) if its slot is empty: stdcall */
void sub_10203D1F(void);    /* NETGN DPReceiveMsg */

enum { M_DM, M_HIJACK, M_PILOTS, M_LAST, M_BEACON, M_COUNT };
static const char *kName[M_COUNT] = { "Deathmatch", "Hijack", "Pilots only", "Last pilot standing", "Hold the beacon" };
static const char *kRules[M_COUNT] = { "",
    "HIJACK: board a rival's HAWC and keep it 30 seconds to score; then it's yours. Kills don't score. Frag limit = points.",
    "PILOTS ONLY: no HAWCs, everyone on foot. Kills score as usual.",
    "LAST PILOT STANDING: frag limit = lives (Unlimited: 3). The safe zone shrinks; outside it you take damage.",
    "HOLD THE BEACON: stand alone near the middle of the map; a point every 10 seconds. Frag limit = points." };
#define MAGIC1008 0x474E4D00u           /* 'GNM' << 8 | mode, word 9 of message 1008 */
#define MSG_TYPE 1090
#define MSG_MAGIC 0x474E4D44u           /* 'GNMD' */
enum { EV_START = 1, EV_HIJACK, EV_HIJACK_END, EV_POINT, EV_LIVES, EV_OUT, EV_WIN, EV_ZONE, EV_BEACON };

static int en = -1, trace;
static int setup_mode;                  /* the setup screen's choice (host) or the host's (joiner) */
static int mode;                        /* the running match's */

/* ---- calling into the game (as killfeed.c / pilothud.c do) ---- */
typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, cur, fp, ret; } saved_t;
static void save(saved_t *s) { s->eax = g_eax; s->ecx = g_ecx; s->edx = g_edx; s->ebx = g_ebx; s->esp = g_esp; s->ebp = g_ebp; s->esi = g_esi; s->edi = g_edi; s->cur = g_cur_func; s->fp = MEM32(RT() + FP_OFF); s->ret = MEM32(RT() + RET_OFF); }
static void restore(const saved_t *s) { MEM32(RT() + FP_OFF) = s->fp; MEM32(RT() + RET_OFF) = s->ret; g_eax = s->eax; g_ecx = s->ecx; g_edx = s->edx; g_ebx = s->ebx; g_esp = s->esp; g_ebp = s->ebp; g_esi = s->esi; g_edi = s->edi; g_cur_func = s->cur; }
static uint32_t call(void (*fn)(void), int n, const uint32_t *args) {
    for (int i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;                                  /* return address: the callee's ret pops it */
    fn();
    return g_eax;
}
static uint32_t stack_top, nfp;
static void run(const uint8_t *st, size_t len) {                   /* a statement copied below the guest stack */
    uint32_t at = (stack_top - 0x100u - (uint32_t)len) & ~3u, adv = at - 8u;
    for (size_t i = 0; i < len; i++) MEM8(at + i) = st[i];
    g_esp = adv - 16u;
    uint32_t args[2] = {at, adv};
    call(sub_1001F1F7, 2, args);
}
/* A frame for our locals (L0..L15) below the current script's. */
static void begin(saved_t *s) {
    save(s); stack_top = s->esp;
    nfp = MEM32(RT() + FP_OFF) - 4u * 64u;
    for (int i = 0; i < 16; i++) MEM32(nfp - 4u * (uint32_t)i) = 0;
    MEM32(RT() + FP_OFF) = nfp;
}
/* Expression statements (0xAF: u16 op, u32 length, stack expression ending in 0): 01 constant,
   02 variable, 04 address of a variable, 0D call builtin/extern (u32 unused, u32 argc), 08 store. */
static uint8_t eb[160]; static int ebn;
static void e_begin(void) { eb[0] = 0xaf; eb[1] = 0; ebn = 6; }
static void e_u32(uint8_t op, uint32_t v) { eb[ebn++] = op; memcpy(eb + ebn, &v, 4); ebn += 4; }
static void e_end(void) { eb[ebn++] = 0; if (ebn & 1) eb[ebn++] = 0; uint32_t n = (uint32_t)ebn; memcpy(eb + 2, &n, 4); run(eb, (size_t)ebn); }
#define ADDR_ARG 0x40000000             /* an argument given as ADDR_ARG | var: push the variable's address */
static void e_callx(uint32_t fid, int argc, const int32_t *a) {
    e_u32(0x01, fid);
    for (int i = 0; i < argc; i++) {
        if ((a[i] & 0x7F000000) == ADDR_ARG) e_u32(0x04, (uint32_t)a[i] & 0xFFFFFFu); else e_u32(0x01, (uint32_t)a[i]);
    }
    eb[ebn++] = 0x0d; memset(eb + ebn, 0, 4); memcpy(eb + ebn + 4, &argc, 4); ebn += 8;
}
static int32_t fcall(uint32_t fid, int argc, const int32_t *a) {   /* L1 = fn(args) */
    MEM32(nfp - 4) = 0;
    e_begin(); e_u32(0x04, LV(1)); e_callx(fid, argc, a); eb[ebn++] = 0x08; e_end();
    return (int32_t)MEM32(nfp - 4);
}
static void pcall(uint32_t fid, int argc, const int32_t *a) { e_begin(); e_callx(fid, argc, a); e_end(); }
#define F_SPRITEMSG 0xCEu   /* builtins, web/src/names.js */
#define F_TABLEGET 0x52u
#define F_TABLEDIM 0x44u
#define F_TABLESET 0xC1u
#define F_GETPOS 278u       /* render.GetObjectPosition(obj, &x, &y, &z) */
#define F_GETPROP 279u      /* render.GetProperty(obj, prop) */
#define F_POINTATXZ 332u    /* render.PointAtXZ(obj, target) */
#define F_SETPOS 370u       /* render.SetPosition(obj, x, y, z) */
#define F_SETPROP 372u      /* render.SetProperty(obj, prop, value) */
#define F_SENDMSG 529u      /* netgn.NetDPSendMsg(to, reliable, buf, len) */
static int32_t getprop(uint32_t u, int p) { int32_t a[2] = {(int32_t)u, p}; return fcall(F_GETPROP, 2, a); }
static void setprop(uint32_t u, int p, int32_t v) { int32_t a[3] = {(int32_t)u, p, v}; pcall(F_SETPROP, 3, a); }
static int32_t tget(int32_t t, int i, int j) { int32_t a[3] = {t, i, j}; return fcall(F_TABLEGET, 3, a); }
static int32_t tdim(int32_t t, int k) { int32_t a[2] = {t, k}; return fcall(F_TABLEDIM, 2, a); }
static void tset(int32_t t, int32_t v, int i, int j) { int32_t a[4] = {t, v, i, j}; pcall(F_TABLESET, 4, a); }
static void getpos(uint32_t u, int32_t *x, int32_t *y, int32_t *z) {
    int32_t a[4] = {(int32_t)u, ADDR_ARG | (int32_t)LV(2), ADDR_ARG | (int32_t)LV(3), ADDR_ARG | (int32_t)LV(4)};
    MEM32(nfp - 8) = MEM32(nfp - 12) = MEM32(nfp - 16) = 0;
    pcall(F_GETPOS, 4, a);
    *x = (int32_t)MEM32(nfp - 8); *y = (int32_t)MEM32(nfp - 12); *z = (int32_t)MEM32(nfp - 16);
}
static void setpos(uint32_t u, int32_t x, int32_t y, int32_t z) { int32_t a[4] = {(int32_t)u, x, y, z}; pcall(F_SETPOS, 4, a); }
/* run script id with up to 6 arguments in its locals (the run-script call takes the current frame) */
static uint32_t script(uint32_t id, int argc, const int32_t *a) {
    uint32_t fp = MEM32(RT() + FP_OFF), sfp = fp - 4u * 32u;
    for (int i = 0; i < 24; i++) MEM32(sfp - 4u * (uint32_t)i) = 0;
    for (int i = 0; i < argc; i++) MEM32(sfp - 4u * (uint32_t)i) = (uint32_t)a[i];
    MEM32(RT() + FP_OFF) = sfp;
    g_esp = stack_top - 0x400u;
    MEM32(RT() + RET_OFF) = 0;
    call(sub_1001FCFE, 1, &id);
    MEM32(RT() + FP_OFF) = fp;
    return MEM32(RT() + RET_OFF);                                  /* the script's `return` value */
}
static uint32_t load_res(uint32_t id, uint32_t type) {             /* stdcall from the host, as fraglimit.c */
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 4; MEM32(g_esp) = type; g_esp -= 4; MEM32(g_esp) = id; g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001186A();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}
static uint32_t str_ptr(uint32_t id) { g_esp = stack_top - 0x200u; return call(sub_100227EE, 1, &id); }
static void str_put(uint32_t id, const char *s) {
    uint32_t d = str_ptr(id); if (!d) return;
    int i = 0; for (; s[i] && i < 255; i++) MEM8(d + i) = (uint8_t)s[i];
    MEM8(d + i) = 0;
}
static int timer_pending(uint32_t id) {                            /* RTLIB32's timer table, see timertrace.c */
    int n = (int)MEM32(RT() + 0x3D3Bu);
    for (int i = 0; i < n && i < 20; i++) if (MEM32(RT() + 0x3B4Fu + 18u * (uint32_t)i + 8u) == id) return 1;
    return 0;
}
#define LOG(...) do { fprintf(stderr, __VA_ARGS__); fflush(stderr); } while (0)
#define TLOG(...) do { if (trace) LOG(__VA_ARGS__); } while (0)

/* ---- players ---- */
#define T_SCORE 7929
static int host(void) { return G(2430) == 1; }
static int slot_of(int32_t id) { for (int i = 0; i < 8; i++) if ((int32_t)G(2022 + i) == id && id > 0) return i; return -1; }
static int row_of(int32_t id) { int n = (int)G(2240); for (int r = 0; r < n && r < 16; r++) if (tget(T_SCORE, r, 0) == id) return r; return -1; }
/* L4/L5/L7 as killfeed.c's player_name: TableGet(7929, row, 0), run_list_item 7940 item L7 -> string 30 */
static const uint8_t st_name[] = {0xd9,0x00, 0x04,0x1f,0x00,0x00, 0x1d,0x1f,0x00,0x00, 0x05,0x14,0x00,0x00, 0x01,0x00, 0x00,0x00};
static void name_of(int32_t id, char *out, size_t size) {
    int row = id > 0 ? row_of(id) : -1;
    _snprintf(out, size, id > 0 ? "Player" : "Nobody"); out[size - 1] = 0;
    if (row < 0) return;
    MEM32(nfp - 28) = (uint32_t)row;
    run(st_name, sizeof st_name);
    uint32_t p = str_ptr(30); if (!p) return;
    size_t i = 0; for (; i + 1 < size && MEM8(p + i); i++) out[i] = (char)MEM8(p + i);
    if (i) out[i] = 0;
}
static int teams(void) { return G(1983) != 0; }
static int32_t team_of(int32_t id) {                               /* team play: the player's unit's side (property 54) */
    int s = slot_of(id); uint32_t u = s >= 0 ? G(738 + s) : 0;
    return u ? getprop(u, 54) : -1;
}
static int rivals(int32_t a, int32_t b) { return a > 0 && b > 0 && a != b && (!teams() || team_of(a) != team_of(b)); }
/* the unit a player is in: a HAWC whose property 77 names him, else his pilot G738[slot] */
static uint32_t unit_of(int32_t id) {
    for (int j = 0; j < 8; j++) { uint32_t v = G(758 + j); if (v && getprop(v, 77) == id) return v; }
    int s = slot_of(id); return s >= 0 ? G(738 + s) : 0;
}

/* ---- the HUD line: the kill-message box, as King of the Hill's timer in killfeed.c ---- */
static const uint8_t st_text[] = {0xc2,0x00, 0x90,0x1f,0x00,0x00, 0x00,0x00,0x00,0x00, 0x23,0x00,0x00,0x00, 0x00,0x00,0x00,0x00};
static const uint8_t st_show[] = {0xaf,0x00,0x2e,0x00,0x00,0x00, 0x01,0xce,0x00,0x00,0x00, 0x01,0x8e,0x1f,0x00,0x00,
    0x01,0x02,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00, 0x01,0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,0x00,
    0x0d,0x00,0x00,0x00,0x00, 0x05,0x00,0x00,0x00, 0x00};
static const uint8_t st_hide[] = {0xaf,0x00,0x20,0x00,0x00,0x00, 0x01,0xce,0x00,0x00,0x00, 0x01,0x8e,0x1f,0x00,0x00,
    0x01,0x08,0x00,0x00,0x00, 0x0d,0x00,0x00,0x00,0x00, 0x02,0x00,0x00,0x00, 0x00,0x00};
static char flash[96]; static DWORD flash_until;                  /* a one-off message, 3 s */
static char hud_shown[96];
static void hud_flash(const char *msg) {                           /* also logged: the test evidence */
    _snprintf(flash, sizeof flash, "%s", msg); flash[sizeof flash - 1] = 0; flash_until = timeGetTime() + 3000;
    LOG("[modes] %s\n", msg);
}
static void hud_put(const char *msg) {
    if (!strcmp(msg, hud_shown)) return;
    if (!*msg) { run(st_hide, sizeof st_hide); hud_shown[0] = 0; return; }
    str_put(35, msg);
    run(st_text, sizeof st_text);
    run(st_show, sizeof st_show);
    _snprintf(hud_shown, sizeof hud_shown, "%s", msg); hud_shown[sizeof hud_shown - 1] = 0;
    TLOG("[modes] hud: %s\n", msg);
}

/* ---- the setup screen ---- */
/* text_set 7594 <- string 16 and SpriteMsg(7593, 18, 0): 7555 +0x0068, +0x007A */
static const uint8_t st_desc[] = {0xc2,0x00, 0xaa,0x1d,0x00,0x00, 0x00,0x00,0x00,0x00, 0x10,0x00,0x00,0x00, 0x00,0x00,0x00,0x00};
static void show_desc(void) {
    if (!setup_mode || !G(1982)) return;
    uint32_t slot = SLOTRES(7594); if (!slot || !MEM32(slot + 8)) return;   /* the setup screen's text is not up */
    saved_t s; begin(&s);
    char t[256]; _snprintf(t, sizeof t, "%s (all players need G-Nome with game modes)", kRules[setup_mode]); t[255] = 0;
    TLOG("[modes] desc 1\n");
    str_put(16, t);
    TLOG("[modes] desc 2\n");
    run(st_desc, sizeof st_desc);
    TLOG("[modes] desc 3\n");
    int32_t a[3] = {7593, 18, 0}; pcall(F_SPRITEMSG, 3, a);
    TLOG("[modes] desc 4\n");
    restore(&s);
}
static int patched_1008;
static void patch_1008(void) {                                     /* 7746/7747: DPSendMsg(0, 1, 1008, &G2243[0], 36) -> 40 */
    static const uint8_t len36[] = {0x01, 0x24, 0x00, 0x00, 0x00, 0x0d};
    if (patched_1008) return;
    patched_1008 = 1;
    for (uint32_t id = 7746; id <= 7747; id++) {
        uint32_t s = SLOTRES(id);
        if (!s || !load_res(id, 19) || !(s = SLOTRES(id)) || !MEM32(s)) { LOG("[modes] script %u not loaded, 1008 left at 36 bytes\n", id); continue; }
        uint32_t p = MEM32(s), n = MEM32(s + 4), at = 0, hits = 0;
        for (uint32_t i = 0; i + sizeof len36 <= n; i++) if (!memcmp((const void *)ADDR(p + i), len36, sizeof len36)) { at = p + i; hits++; }
        if (hits == 1) { MEM8(at + 1) = 40; LOG("[modes] script %u: message 1008 now carries the game mode (40 bytes)\n", id); }
        else LOG("[modes] script %u: %u length sites, left alone\n", id, hits);
    }
}

/* ---- NETGN DPReceiveMsg: a joiner learns the mode from 1008 ---- */
static void recv_wrap(void) {                                     /* cdecl (ctx, &sys, &from, &type, buf, &len, copy) */
    uint32_t ptype = MEM32(g_esp + 16), buf = MEM32(g_esp + 20), plen = MEM32(g_esp + 24);
    sub_10203D1F();
    if (!g_eax || !ptype || !buf || MEM32(ptype) != 1008) return;
    int old = setup_mode;
    uint32_t w = plen && MEM32(plen) >= 40 ? MEM32(buf + 36) : 0;
    setup_mode = (w & 0xFFFFFF00u) == MAGIC1008 && (w & 0xFF) < M_COUNT ? (int)(w & 0xFF) : 0;
    if (setup_mode != old || trace) LOG("[modes] host's setup (message 1008, %u bytes): %s\n", plen ? MEM32(plen) : 0, kName[setup_mode]);
}
recomp_func_t gnome_modes_lookup(uint32_t va) {
    if (en < 0) { const char *e = getenv("GNOME_GAME_MODES"); en = !(e && *e == '0'); const char *t = getenv("GNOME_TRACE_MODES"); trace = t && *t == '1'; }
    return en && va == 0x10203D1Fu ? recv_wrap : NULL;
}

/* ---- events: host -> every copy ---- */
static void send_event(int kind, int32_t a, int32_t b, int32_t c, int32_t d) {
    uint32_t keep[7]; for (int i = 0; i < 7; i++) keep[i] = G(2243 + i);   /* the game's own message buffer */
    G(2243) = MSG_TYPE; G(2244) = MSG_MAGIC; G(2245) = (uint32_t)kind; G(2246) = (uint32_t)a; G(2247) = (uint32_t)b; G(2248) = (uint32_t)c; G(2249) = (uint32_t)d;
    int32_t args[4] = {0, 1, ADDR_ARG | 2243, 28};
    pcall(F_SENDMSG, 4, args);
    for (int i = 0; i < 7; i++) G(2243 + i) = keep[i];
}
static void apply(int kind, int32_t a, int32_t b, int32_t c, int32_t d);
static void event(int kind, int32_t a, int32_t b, int32_t c, int32_t d) {   /* host: send it and apply it here */
    TLOG("[modes] event %d (%d, %d, %d, %d)\n", kind, a, b, c, d);
    send_event(kind, a, b, c, d);
    apply(kind, a, b, c, d);
}

/* ---- the match ---- */
static DWORD t0;                       /* mission start (real ms) */
static int started, over;
static int32_t limit;                  /* points to win, 0 = none */
static int32_t lives_left[8];          /* by slot (last pilot standing) */
static int out_[8];
static int32_t zone_x, zone_z, zone_r0, zone_r, beacon_holder, beacon_secs, lives0;
static DWORD zone_ms = 4 * 60 * 1000;   /* the zone's shrink time */
/* hijack: who a HAWC belongs to, and the attempt running in it */
typedef struct { uint32_t unit; int32_t owner, thief, victim; DWORD since; } hawc_t;
static hawc_t hawc[24]; static int nhawc;
static int32_t hj_thief, hj_victim; static DWORD hj_until;        /* every copy: the attempt on show */
static uint32_t dead_units[32]; static int ndead;
static int32_t deaths_q[16]; static int ndeaths;   /* counted in the tick: the kill path may be using G2243 (7966) */

static hawc_t *hawc_find(uint32_t u, int add) {
    for (int i = 0; i < nhawc; i++) if (hawc[i].unit == u) return &hawc[i];
    if (!add || nhawc >= 24) return NULL;
    memset(&hawc[nhawc], 0, sizeof hawc[0]); hawc[nhawc].unit = u; return &hawc[nhawc++];
}
static int is_dead(uint32_t u) { for (int i = 0; i < ndead; i++) if (dead_units[i] == u) return 1; return 0; }

static void win_check(int32_t scorer) {                            /* 5947's count-down, for any point */
    int s = slot_of(scorer);
    if (s < 0 || over) return;
    int32_t left = (int32_t)G(2039 + s) - 1;
    G(2039 + s) = (uint32_t)left;
    if (left > 0) return;
    over = 1;
    int32_t a[2] = {4000, 0};
    if (scorer == (int32_t)G(2234)) script(2246, 2, a); else script(2249, 1, a);
    LOG("[modes] %d reached the limit: this copy %s\n", scorer, scorer == (int32_t)G(2234) ? "wins" : "loses");
}
static void add_point(int32_t id) {
    int r = row_of(id); if (r < 0) return;
    tset(T_SCORE, tget(T_SCORE, r, 6) + 1, r, 6);
}
static void apply(int kind, int32_t a, int32_t b, int32_t c, int32_t d) {
    char na[32], nb[32], m[96];
    switch (kind) {
    case EV_START:                     /* a = mode, b = points to win, c = lives */
        mode = a; limit = b;
        if (c > 0) for (int i = 0; i < 8; i++) if (!out_[i]) lives_left[i] = c;
        break;
    case EV_HIJACK:                    /* a = thief, b = victim (the HAWC's owner), c = seconds */
        hj_thief = a; hj_victim = b; hj_until = timeGetTime() + (DWORD)c * 1000u;
        name_of(a, na, sizeof na); name_of(b, nb, sizeof nb);
        _snprintf(m, sizeof m, "%s is hijacking %s's HAWC!", na, nb); m[95] = 0; hud_flash(m);
        break;
    case EV_HIJACK_END:                /* a = thief, b = victim, c = 1 scored / 0 failed */
        hj_thief = 0;
        name_of(a, na, sizeof na); name_of(b, nb, sizeof nb);
        _snprintf(m, sizeof m, c ? "%s hijacked %s's HAWC: +1" : "%s's hijack failed", na, nb); m[95] = 0; hud_flash(m);
        if (c) { add_point(a); win_check(a); }
        break;
    case EV_POINT:                     /* a = player, b = reason */
        add_point(a);
        name_of(a, na, sizeof na);
        if (b == 1) { _snprintf(m, sizeof m, "%s holds the beacon: +1", na); m[95] = 0; hud_flash(m); }
        win_check(a);
        break;
    case EV_LIVES:                     /* a = player, b = lives left */
        { int s = slot_of(a); if (s >= 0) lives_left[s] = b; }
        if (a == (int32_t)G(2234)) { _snprintf(m, sizeof m, b == 1 ? "Last life!" : "%d lives left", b); m[95] = 0; hud_flash(m); }
        break;
    case EV_OUT:                       /* a = player */
        { int s = slot_of(a); if (s >= 0) out_[s] = 1; }
        name_of(a, na, sizeof na);
        _snprintf(m, sizeof m, "%s is out!", na); m[95] = 0; hud_flash(m);
        if (a == (int32_t)G(2234) && !host() && !over) { over = 1; int32_t w[1] = {4000}; script(2249, 1, w); LOG("[modes] out of lives: this copy leaves the match\n"); }
        break;
    case EV_WIN:                       /* a = the winner (a player; with teams, any player of the team) */
        if (over) break;
        over = 1;
        name_of(a, na, sizeof na);
        _snprintf(m, sizeof m, "%s is the last pilot standing!", na); m[95] = 0; hud_flash(m);
        { int me_win = a == (int32_t)G(2234) || (teams() && !rivals(a, (int32_t)G(2234)));
          int32_t w[2] = {4000, 0}; script(me_win ? 2246 : 2249, me_win ? 2 : 1, w);
          LOG("[modes] match over: this copy %s\n", me_win ? "wins" : "loses"); }
        break;
    case EV_ZONE:                      /* a = x, b = z, c = radius */
        zone_x = a; zone_z = b; zone_r = c;
        break;
    case EV_BEACON:                    /* a = holder (0 none, -1 contested), b = seconds held */
        beacon_holder = a; beacon_secs = b;
        break;
    }
}

/* ---- mission start (5953, every copy) ---- */
static int32_t centre_x, centre_z, spread;
static void find_centre(void) {
    int32_t t = (int32_t)G(1848); double sx = 0, sz = 0; int n = 0; int32_t xs[8], zs[8];
    for (int i = 0; i < 8; i++) {
        int32_t r = (int32_t)G(748 + i); if (!t || r <= 0) continue;
        xs[n] = tget(t, r, 2); zs[n] = tget(t, r, 3); sx += xs[n]; sz += zs[n]; n++;
    }
    centre_x = n ? (int32_t)(sx / n) : 0; centre_z = n ? (int32_t)(sz / n) : 0; spread = 0;
    for (int i = 0; i < n; i++) { double d = hypot((double)(xs[i] - centre_x), (double)(zs[i] - centre_z)); if (d > spread) spread = (int32_t)d; }
    LOG("[modes] map middle %d,%d (%d spawn points, farthest %d)\n", centre_x, centre_z, n, spread);
}
static void mission_start(void) {
    mode = G(982) && G(1982) ? setup_mode : 0;
    started = 1; over = 0; t0 = timeGetTime(); nhawc = 0; ndead = 0; ndeaths = 0; hj_thief = 0; beacon_holder = 0; beacon_secs = 0;
    hud_shown[0] = 0; flash[0] = 0; flash_until = 0;
    int32_t fl = (int32_t)G(1986);
    limit = fl > 0 && fl < 10000 ? fl : 0;
    LOG("[modes] mission start: %s (%s, frag limit %d)\n", kName[mode], host() ? "host" : "joiner", fl);
    if (!mode) return;
    saved_t s; begin(&s);
    find_centre();
    for (int i = 0; i < 8; i++) { lives_left[i] = 0; out_[i] = 0; }
    if (mode == M_LAST) {
        int lives = limit ? limit : 3;
        zone_ms = 4 * 60 * 1000;
        { const char *e = gnome_test_env("GNOME_TEST_MODES"), *l = e ? strstr(e, "lives:") : NULL, *z = e ? strstr(e, "zone:") : NULL;
          if (l && atoi(l + 6) > 0) lives = atoi(l + 6);
          if (z && atoi(z + 5) > 0) zone_ms = (DWORD)atoi(z + 5) * 1000u; }
        lives0 = lives;
        for (int i = 0; i < 8; i++) { lives_left[i] = lives; G(2039 + i) = 10000; }
        zone_x = centre_x; zone_z = centre_z; zone_r0 = zone_r = spread + 200;   /* everyone starts inside */
        if (host()) LOG("[modes] %d lives each; safe zone %d around %d,%d, shrinking over %lu s\n", lives, zone_r, zone_x, zone_z, (unsigned long)(zone_ms / 1000));
    }
    if (mode == M_HIJACK) {
        for (int i = 0; i < 8; i++) {
            uint32_t v = G(758 + i); int32_t p = (int32_t)G(2022 + i);
            if (!v) continue;
            hawc_t *h = hawc_find(v, 1); if (h) h->owner = p > 0 ? p : 0;
            TLOG("[modes] HAWC %u (class %d) belongs to %d\n", v, getprop(v, 0), p);
        }
    }
    if (mode == M_PILOTS) {
        int n = 0;
        for (int i = 0; i < 8; i++) {
            uint32_t v = G(758 + i);
            if (!v || getprop(v, 77) != 0) continue;
            setprop(v, 77, -1000);                                  /* 2240 refuses it, like the Citadel */
            setpos(v, 0, 1000, 0);                                  /* parked like an unused unit (5939) */
            n++;
            if (trace) { int32_t x, y, z; getpos(v, &x, &y, &z); LOG("[modes] HAWC %u: property 77 now %d, at %d,%d,%d\n", v, getprop(v, 77), x, y, z); }
        }
        LOG("[modes] pilots only: %d HAWCs put out of reach\n", n);
    }
    restore(&s);
}

/* ---- the host's rules, 4 times a second ---- */
#define HIJACK_SECS 30
static void host_hijack(DWORD now) {
    for (int j = 0; j < 8; j++) { uint32_t v = G(758 + j); if (v && !is_dead(v)) hawc_find(v, 1); }
    for (int i = 0; i < nhawc; i++) {
        hawc_t *h = &hawc[i];
        if (is_dead(h->unit)) { if (h->thief) { event(EV_HIJACK_END, h->thief, h->victim, 0, 0); h->thief = 0; } h->unit = 0; continue; }
        if (!h->unit) continue;
        int in_g758 = 0; for (int j = 0; j < 8; j++) if (G(758 + j) == h->unit) in_g758 = 1;
        if (!in_g758) { if (h->thief) { event(EV_HIJACK_END, h->thief, h->victim, 0, 0); h->thief = 0; } h->unit = 0; continue; }
        int32_t pilot = getprop(h->unit, 77);
        if (h->thief && pilot != h->thief) { event(EV_HIJACK_END, h->thief, h->victim, 0, 0); h->thief = 0; }
        if (pilot <= 0) continue;
        if (!h->owner) { h->owner = pilot; TLOG("[modes] HAWC %u claimed by %d\n", h->unit, pilot); continue; }
        if (!h->thief && rivals(pilot, h->owner)) {
            h->thief = pilot; h->victim = h->owner; h->since = now;
            event(EV_HIJACK, pilot, h->owner, HIJACK_SECS, 0);
        } else if (h->thief && now - h->since >= HIJACK_SECS * 1000u) {
            event(EV_HIJACK_END, h->thief, h->victim, 1, 0);
            h->owner = h->thief; h->thief = 0;
        }
    }
    int k = 0; for (int i = 0; i < nhawc; i++) if (hawc[i].unit) hawc[k++] = hawc[i];
    nhawc = k;
}
static double dist_to(uint32_t u, int32_t x, int32_t z) { int32_t ux, uy, uz; getpos(u, &ux, &uy, &uz); return hypot((double)(ux - x), (double)(uz - z)); }
#define BEACON_R 120
static void host_beacon(DWORD now) {
    static DWORD last_s; static int32_t holder, held;
    if (now - last_s < 1000) return;
    last_s = now;
    int32_t in = 0; int many = 0;
    for (int i = 0; i < 8; i++) {
        int32_t p = (int32_t)G(2022 + i); if (p <= 0) continue;
        uint32_t u = unit_of(p); if (!u || is_dead(u)) continue;
        if (dist_to(u, centre_x, centre_z) <= BEACON_R) { if (in && rivals(in, p)) many = 1; else if (!in) in = p; }
    }
    int32_t now_holder = many ? -1 : in;
    if (now_holder != holder) { holder = now_holder; held = 0; }
    else if (holder > 0) held++;
    event(EV_BEACON, holder, held, 0, 0);
    if (holder > 0 && held > 0 && held % 10 == 0) event(EV_POINT, holder, 1, 0, 0);
}
#define ZONE_MIN 250
static void host_last(DWORD now) {
    static DWORD last_z;
    int32_t r = zone_r0 - (int32_t)((double)(zone_r0 - ZONE_MIN) * (double)(now - t0) / (double)zone_ms);
    if (r < ZONE_MIN) r = ZONE_MIN;
    if (now - last_z >= 2000) { last_z = now; event(EV_ZONE, centre_x, centre_z, r, 0); }
    int alive = 0; int32_t last = 0, team0 = -2; int one_team = 1;
    for (int i = 0; i < 8; i++) {
        int32_t p = (int32_t)G(2022 + i); if (p <= 0 || out_[i]) continue;
        alive++; last = p;
        int32_t t = teams() ? team_of(p) : p;
        if (team0 == -2) team0 = t; else if (t != team0) one_team = 0;
    }
    int players = 0; for (int i = 0; i < 8; i++) if ((int32_t)G(2022 + i) > 0) players++;
    if (players >= 2 && alive >= 1 && one_team && !over) event(EV_WIN, last, 0, 0, 0);
}
static void host_death(int32_t owner) {                             /* a player's pilot died (kill path) */
    int s = slot_of(owner);
    if (mode != M_LAST || s < 0 || out_[s] || !host()) return;
    lives_left[s]--;
    if (lives_left[s] > 0) event(EV_LIVES, owner, lives_left[s], 0, 0);
    else event(EV_OUT, owner, 0, 0, 0);
}

/* ---- every copy: its own unit in the zone, the HUD line ---- */
static void own_zone(DWORD now, char *line, size_t size) {
    static DWORD outside_since, last_hit;
    uint32_t me = G(973);
    if (!me || !zone_r || over) { line[0] = 0; return; }
    int32_t x, y, z; getpos(me, &x, &y, &z);
    double d = hypot((double)(x - zone_x), (double)(z - zone_z));
    int s = slot_of((int32_t)G(2234));
    if (s >= 0 && out_[s]) { _snprintf(line, size, "You are out - watching"); return; }
    if (d <= zone_r) { outside_since = 0; _snprintf(line, size, "Safe zone %d - lives %d", zone_r, s >= 0 ? lives_left[s] : 0); return; }
    if (!outside_since) outside_since = now;
    _snprintf(line, size, "OUTSIDE THE ZONE! %d to go - lives %d", (int)(d - zone_r) + 1, s >= 0 ? lives_left[s] : 0);
    if (now - last_hit < 2000) return;
    last_hit = now;
    int cls = getprop(me, 0);
    if (cls < 100) {                                               /* a pilot: hit a vital part (pilothud.c: table 84 column 3) */
        static uint32_t part_unit; static int part;
        if (part_unit != me) {
            int32_t t84 = getprop(me, 84), n = t84 ? tdim(t84, 0) : 0;
            part = 1;
            for (int r = 1; r < n && r < 64; r++) { int32_t sc = tget(t84, r, 3); if (sc != 2302 && sc != 2303) { part = r; break; } }
            part_unit = me;
        }
        int32_t a[6] = {(int32_t)me, part, 1, 1, 0, 0}; script(2291, 6, a);   /* L5 = 1: L1 is the part itself */
        LOG("[modes] zone: pilot %u hit outside (part %d, %d out)\n", me, part, (int)(d - zone_r));
    } else if (now - outside_since >= 10000) {                     /* a HAWC: destroyed after 10 s out */
        int32_t a[3] = {(int32_t)me, -1, 0}; script(2078, 3, a);
        LOG("[modes] zone: HAWC %u destroyed outside\n", me);
    }
}
static const char *bearing(int32_t dx, int32_t dz) {
    static const char *b[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double a = atan2((double)dx, (double)dz) * 180.0 / 3.14159265358979;   /* 0 = +z */
    int k = (int)floor((a + 360.0 + 22.5) / 45.0) % 8;
    return b[k];
}

/* ---- tests: GNOME_TEST_MODES=act@sec,... ---- */
static DWORD check_at;
static void test_tick(DWORD secs) {
    if (check_at && secs >= check_at) { check_at = 0; uint32_t me = G(973); LOG("[modes-test] now in unit %u, class %d\n", me, me ? getprop(me, 0) : -1); }
    static int parsed; static char acts[8][24]; static DWORD at[8]; static int n, next;
    if (!parsed) {
        parsed = 1; const char *e = gnome_test_env("GNOME_TEST_MODES");
        while (e && *e && n < 8) {
            const char *c = strchr(e, ','), *a = strchr(e, '@');
            size_t len = a && (!c || a < c) ? (size_t)(a - e) : 0;
            if (len && len < 23) { memcpy(acts[n], e, len); acts[n][len] = 0; at[n] = (DWORD)atoi(a + 1); n++; }
            e = c ? c + 1 : NULL;
        }
    }
    while (next < n && secs >= at[next]) {
        const char *a = acts[next++]; uint32_t me = G(973);
        LOG("[modes-test] second %lu: %s (unit %u)\n", (unsigned long)secs, a, me);
        if (!strncmp(a, "board:", 6)) {
            int me_s = slot_of((int32_t)G(2234)), k = atoi(a + 6) & 7;
            if (!strcmp(a + 6, "own")) k = me_s;
            else if (!strcmp(a + 6, "rival")) for (int i = 0; i < 8; i++) if (i != me_s && (int32_t)G(2022 + i) > 0) { k = i; break; }
            uint32_t v = G(758 + (k & 7));
            int32_t p[2] = {(int32_t)me, (int32_t)v}; pcall(F_POINTATXZ, 2, p);
            int32_t b[3] = {(int32_t)me, (int32_t)v, 0};
            LOG("[modes-test] HAWC %u class %d property 77 %d, 118 %d, facing %d\n", v, getprop(v, 0), getprop(v, 77), getprop(v, 118), getprop(v, 0) ? 0 : 0);
            LOG("[modes-test] 2240(%u, %u, 0) -> %u\n", me, v, script(2240, 3, b));
            LOG("[modes-test] G1989 %d G1990 %d\n", (int)G(1989), (int)G(1990));
            check_at = secs + 2;
        } else if (!strcmp(a, "out")) {
            script(1943, 0, NULL);
            check_at = secs + 2;
        } else if (!strcmp(a, "kill:rival") && host()) {           /* the host kills the first other player's unit (an AI's kill) */
            for (int i = 0; i < 8; i++) { int32_t p = (int32_t)G(2022 + i); if (p > 0 && p != (int32_t)G(2234)) {
                uint32_t u = unit_of(p); int32_t b[3] = {(int32_t)u, -1, 0};
                LOG("[modes-test] killing %d's unit %u -> %u\n", p, u, script(2078, 3, b)); break; } }
        } else if (!strcmp(a, "die") && host()) {
            int32_t b[3] = {(int32_t)me, -1, 0}; script(2078, 3, b);
        } else if (!strncmp(a, "go:", 3)) {
            int32_t x = atoi(a + 3); const char *c = strchr(a + 3, ':'); int32_t z = c ? atoi(c + 1) : 0;
            if (!strcmp(a + 3, "mid")) { x = centre_x; z = centre_z; }
            setpos(me, x, 0, z);
        }
    }
}
static void test_setup(void) {                                     /* mode:<n>: choose it on the setup screen */
    static int done; if (done) return;
    const char *e = gnome_test_env("GNOME_TEST_MODES"), *m = e ? strstr(e, "mode:") : NULL;
    if (!m) { done = 1; return; }
    if (SLOTRES(7594) && MEM32(SLOTRES(7594) + 8) && G(1982)) { done = 1; setup_mode = atoi(m + 5) % M_COUNT; LOG("[modes-test] setup: %s\n", kName[setup_mode]); show_desc(); }
}

void gnome_modes_tick(void) {
    if (en < 0) gnome_modes_lookup(0);
    if (!en || !RT()) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);
    if (state == 3) return;
    if (state != 1 || !G(982)) {
        if (started && state == 0) { started = 0; mode = 0; }
        if (state == 0) test_setup();
        return;
    }
    if (!started) return;                                          /* 5953 has not run: not a network deathmatch start */
    DWORD now = timeGetTime();
    static DWORD last; if (now - last < 250) return;
    last = now;
    saved_t s; begin(&s);
    test_tick((now - t0) / 1000u);
    if (mode && host() && !over) {
        static DWORD announced; if (announced != t0) { announced = t0; event(EV_START, mode, limit, mode == M_LAST ? lives0 : 0, 0); }
        if (mode == M_HIJACK) host_hijack(now);
        if (mode == M_BEACON) host_beacon(now);
        if (mode == M_LAST) { for (int i = 0; i < ndeaths; i++) host_death(deaths_q[i]); ndeaths = 0; host_last(now); }
    }
    if (mode) {
        char line[96] = "";
        if (now < flash_until) _snprintf(line, sizeof line, "%s", flash);
        else if (now - t0 < 6000) _snprintf(line, sizeof line, "%s", kName[mode]);
        else if (mode == M_HIJACK && hj_thief && now < hj_until) {
            char na[32], nb[32]; name_of(hj_thief, na, sizeof na); name_of(hj_victim, nb, sizeof nb);
            int left = (int)((hj_until - now + 999) / 1000);
            _snprintf(line, sizeof line, "%s hijacking %s's HAWC - 0:%02d", na, nb, left);
        } else if (mode == M_LAST) own_zone(now, line, sizeof line);
        else if (mode == M_BEACON && G(973)) {
            int32_t x, y, z; getpos(G(973), &x, &y, &z);
            int d = (int)hypot((double)(centre_x - x), (double)(centre_z - z));
            char who[40] = "nobody";
            if (beacon_holder == -1) strcpy(who, "contested");
            else if (beacon_holder > 0) { char n[32]; name_of(beacon_holder, n, sizeof n); _snprintf(who, sizeof who, "%s %d s", n, beacon_secs % 10); }
            if (d <= BEACON_R) _snprintf(line, sizeof line, "AT THE BEACON - %s", who);
            else _snprintf(line, sizeof line, "Beacon %d %s - %s", d, bearing(centre_x - x, centre_z - z), who);
        }
        line[sizeof line - 1] = 0;
        extern int gnome_scoreboard_up(void);
        if (timer_pending(12) || gnome_scoreboard_up() || G(2367) || G(1828)) hud_shown[0] = 0;   /* the game's message or the board has the box */
        else hud_put(line);
    }
    restore(&s);
}

/* ---- script hooks (timertrace.c gnome_exec_script): return a script to run instead, or 0 ---- */
static int32_t k_unit, k_killer; static int k_pending;
typedef struct { uint32_t unit; int32_t owner, cls; int killed; } kpend_t;
static kpend_t kpend[8]; static int npend;   /* open 2078 calls (they nest) */
uint32_t gnome_modes_enter(uint32_t sid) {
    if (en < 0) gnome_modes_lookup(0);
    if (!en || !RT()) return 0;
    uint32_t fp = MEM32(RT() + FP_OFF);
    switch (sid) {
    case 7547:                                                     /* DEATHMATCH clicked with deathmatch on: next variant */
        if (MEM32(fp) == 6062 && G(1982) && !G(2190)) {
            setup_mode = (setup_mode + 1) % M_COUNT;
            LOG("[modes] setup: %s\n", kName[setup_mode]);
            return 322;
        }
        break;
    case 7746: case 7747:
        patch_1008();
        G(2252) = MAGIC1008 | (uint32_t)(G(1982) ? setup_mode : 0);   /* G2243[9] */
        break;
    case 5947:                                                     /* a frag: not in Hijack and Hold the beacon */
        if (mode == M_HIJACK || mode == M_BEACON) { k_unit = (int32_t)MEM32(fp); k_killer = (int32_t)MEM32(fp - 4); k_pending = 1; return 322; }
        break;
    case 2078:                                                     /* a unit may die: note its player, as killfeed.c does */
        if (npend < 8) {
            kpend_t *q = &kpend[npend++];
            q->unit = MEM32(fp); q->owner = 0; q->cls = 0; q->killed = 0;
            if (mode == M_LAST && host()) { saved_t s; begin(&s); q->owner = getprop(q->unit, 77); q->cls = getprop(q->unit, 0); restore(&s); }
        }
        break;
    case 5988:                                                     /* 2078's kill path is running: L0 = the unit */
        if (ndead < 32) dead_units[ndead++] = MEM32(fp);
        for (int i = 0; i < npend; i++) if (kpend[i].unit == MEM32(fp)) kpend[i].killed = 1;
        break;
    }
    return 0;
}
void gnome_modes_leave(uint32_t sid) {
    if (!en || !RT()) return;
    if (sid == 7547) TLOG("[modes] leave 7547\n");
    switch (sid) {
    case 2078:                                                     /* the kill path is over: queue a player's pilot death for the tick */
        if (npend > 0) {
            kpend_t q = kpend[--npend];
            if (q.killed && q.owner > 0 && q.cls < 100 && ndeaths < 16) { TLOG("[modes] player %d's pilot %u died\n", q.owner, q.unit); deaths_q[ndeaths++] = q.owner; }
        }
        break;
    case 7543: case 7555: case 7556: show_desc(); break;
    case 7547: if (!G(1982)) setup_mode = 0; show_desc(); break;
    case 5953: { saved_t s; save(&s); stack_top = s.esp; mission_start(); restore(&s); } break;
    case 5947:
        if (k_pending) {                                           /* the kill message without the point: 7956(killer, 0, 6, victim) */
            k_pending = 0;
            saved_t s; begin(&s);
            int32_t victim = getprop((uint32_t)k_unit, 77);
            if (victim && victim != -1000 && victim != k_killer && k_killer > 0) { int32_t a[4] = {k_killer, 0, 6, victim}; script(7956, 4, a); }
            restore(&s);
        }
        break;
    case 7966:                                                     /* the in-game message dispatcher: ours? */
        if (G(2243) == MSG_TYPE && G(2244) == MSG_MAGIC) {
            int32_t k = (int32_t)G(2245), a = (int32_t)G(2246), b = (int32_t)G(2247), c = (int32_t)G(2248), d = (int32_t)G(2249);
            G(2243) = 0;
            saved_t s; begin(&s);
            TLOG("[modes] received event %d (%d, %d, %d, %d)\n", k, a, b, c, d);
            if (!host()) apply(k, a, b, c, d);
            restore(&s);
        }
        break;
    }
}
