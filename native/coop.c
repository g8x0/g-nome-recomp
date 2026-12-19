/* Co-op campaign online: two to eight players in one of the 22 story missions over the network.

   How 1997 loads a mission (G-NOME.BIN, read 2026-12-14; docs in .tools/gnome-reference):
   - Missions and network maps are rows of table 6984 (key, state table, briefing, start script, ...):
     keys 1..22 are the campaign (1-1 .. 4-6), 31..33 training, 41/44/47 the co-op maps, 43/45/46/80
     deathmatch. Script 8317 starts the chosen row: single player looks up G2119, a network game G2118
     (the setup screen's map, sent to joiners in word 1 of message 1008 and copied by 7745). The network
     branch also runs 5941 (G982 = this copy's slot + 1 in G2022, the dpids message 1003 sent), 2562(0),
     script_1() and the row's start script. Nothing stops G2118 from naming a campaign row: the same start
     script then runs on every copy.
   - A start script (8744 for 1-1) places the mission's object table with 2523 (row r -> one object,
     property 11 = r, which is also the object's one-byte network id; G1848 = the table) and its set-up
     script makes G973 (the player's unit) the object of row 1, so on every copy the SAME unit is "mine".
   - A network map's set-up script (9360) does what a campaign one does not: 5942 makes the list G1987 of
     units this copy sends updates for, 5953 -> 5955/5939 gives every player's unit property 77 = his dpid
     and network timers, and 5957 lists G973 (and on the host every vehicle: AI is host-only, 1723 runs
     419 only when !G982 || DPPlayerIsHost()). Without G1987 NetDPListen is never polled (5964 returns at
     once): the two copies play two separate single-player games of the same mission.

   What this does (every copy, when a network game starts a campaign row):
   - Host: GNOME_COOP_MISSION=<key 1..22> (launcher: Multiplayer > Co-op campaign) puts that key in G2118
     (and Cooperative, no team play) whenever the lobby sends settings (7746/7747) and at launch (7753), so
     joiners need nothing: an unpatched copy would load the mission as two single-player games.
   - 2523 (placement): the object table gets 2 spare rows per extra player (+ 1 for player 1's eject pilot), skipped (column 6 = 1), so
     every copy has the same rows and the same ids. The copy goes in through RTLIB32's resource slot
     (RtGetResource 0x1001182D: +0 header, +4 size); TableGet (0x10006798) reads the cells through the
     header's first dword, so the copy's header points at its own cells. TableDim keeps the old row count
     until the spare rows are filled (the start script reads column 1 of every row). The 1997 buffer is put
     back, and the extra objects freed with 2276, when 2520 unloads the mission.
   - After 8317: G1987 is made (5942). Players are ordered by dpid (5946 shuffles G2022; the host made the
     session, so it has the lowest id and is player 1 on every copy). The mission's own player unit H is
     player 1's; each further player gets, in his spare rows, a pilot (H's catalog row when H is on foot, else
     catalog 5) beside H facing the same way, and a copy of a HAWC (the nearest empty friendly vehicle when
     H is on foot, else H's own) beside that one, both through 2527 (the respawn placer 5948 uses) and 2094 (side 115, team
     54, IFF 113 from H). Property 77 = the owner's dpid and the network timers 5939 sets (18/128 =
     5000 + 11 * slot, 19, 143). A copy whose player is not the first switches G973 to its pilot with 2088
     (the respawn switch). Then 5957 lists G973 and, on the host, every vehicle.
   - The host decides the result. A joiner's own scripts may not end the mission (2245, 2246, 2249 and 2243
     are skipped there) except: its own pilot dying (2242 -> 2243(1), the death camera), and the host's
     verdict. The host's 2243 (won 2, lost 1/3/4) sends message 1700 through the game's own 5989 (team,
     win); every joiner's 7966 -> 5991 then runs 2246 or 2249, the network win/lose path, and from then on
     the ending scripts run on the joiner too (2246's timer runs 2245 -> 2243). A player's pilot
     killed on the host's copy (2242 on a unit whose 77 is another player's dpid) loses the mission: in
     1997 the campaign is lost when the pilot dies, and that stays true for every player.
   - A player whose own HAWC is destroyed with nobody aboard (every player in a mission that starts in a
     HAWC) ejects a pilot made in his free row, as single player ejects the pilot it put aboard; see
     eject_pilot(). GNOME_COOP_EJECT=0: no eject, that is his death.
   - G2119 (the campaign row 8318 records objectives in) is the co-op mission while it runs, and is put
     back afterwards.
   - Host: units a mission script adds later (2527 outside the above) are listed too, so their AI runs on
     the host and joiners get updates.
   GNOME_COOP=0 turns all of it off on this copy. [coop] lines in runtime.log: the set-up, the rows, a
   position line every 5 s in play (GNOME_TRACE_COOP=1: every second; =2 also logs every script call), the
   result.
   Joiners' shots need nothing from here (checked 2026-12-14): every copy flies every shot (1682, update script
   1734 -> Projectile_Update -> 2228 -> 1709), but 2291 changes a part's health only on the copy whose G1987 lists
   the unit (AI: the host) and sends NetDPSendDamage, and the kill (2078 with the shooter's dpid) comes from
   there. Seen in tests: a joiner's hits on the host, "Bob killed ..." on the joiner's killfeed. Things that look
   like "no damage" but are not: a held energy weapon fires weak short shots (charge-scaled: the pilot's PRIF44
   at 30% charge flies ~3.5 units, the enemy was 4 away), and a HAWC's flechettes do about 1 per hit, so killing
   a HAWC takes minutes. A joiner boards a HAWC the host owns by the network steal (2240 -> NetDPSendSteal).
   Tests (gnome_test_env, hidden test desktop only): GNOME_TEST_COOP_KILL=s[,s..] destroys the nearest live
   enemy vehicle s seconds into play through the kill script 2078 as this player (host); GNOME_TEST_COOP_NEAR=s
   (every copy) pulls the nearest enemy vehicle to 4 units of the last player's unit (or the HAWC he is in), and
   with GNOME_TEST_COOP_WEAK that enemy's parts keep 1 health; GNOME_TEST_COOP_AIM=s keeps this copy's unit
   facing the nearest enemy vehicle for 60 s; GNOME_TEST_COOP_BOARD=s (joiner) boards the player's spare HAWC;
   GNOME_TEST_COOP_GOD (every copy) keeps players alive; GNOME_TEST_COOP_END=s (host) wins the mission. */
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"
#include "win32hle.h"

const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */
void *hle_alloc(uint32_t n);                    /* graphics.c */
void hle_free(void *p);
void sub_1001186A(void);   /* RTLIB32 load resource (id, type) if its slot is empty: stdcall */
void sub_1001F1F7(void);   /* ExecStmt(stmt, int *advance) */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP_OFF 0x35CFu
#define RET_OFF 0x3E1Fu
#define CTX 0x1013CF38u
#define NETGN_CTX MEM32(0x1021E01Cu)
#define SLOT(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                  MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)

#define LOG(...) do { fprintf(stderr, "[coop] " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } while (0)

/* ---------------------------------------------------------------- objects (as smartai.c / collide.c) */
static uint32_t object(uint32_t id) {
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static uint32_t prop_at(uint32_t o, uint32_t p) { return o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p; }
static int32_t prop(uint32_t id, uint32_t p) { uint32_t o = object(id); return o ? (int32_t)MEM32(prop_at(o, p)) : 0; }
static void set_prop(uint32_t id, uint32_t p, int32_t v) { uint32_t o = object(id); if (o) MEM32(prop_at(o, p)) = (uint32_t)v; }
static int pos(uint32_t id, float *x, float *z) {
    uint32_t o = object(id); if (!o) return 0;
    *x = *(float *)ADDR(o + 0x0Cu); *z = *(float *)ADDR(o + 0x14u); return 1;
}
static int net(void) { return RT() && G(982); }
static int is_host(void) { uint32_t nc = NETGN_CTX; return nc && MEM32(nc + 0x64u); }

/* ---------------------------------------------------------------- calling scripts from C
   A frame of 32 locals below the current one; "L0 = script_S(L1, ...)" or "L0 = extern(L1, ...)" built as
   an expr statement (0xAF, u32 length, stack bytecode: 04 &L0, 01 id, 02 Ln.., 0E/0D nlocals argc, 08, 00)
   and run by ExecStmt, as killfeed.c runs the game's own statements. */
typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, cur, fp, ret; } saved_t;
static void save(saved_t *s) { s->eax = g_eax; s->ecx = g_ecx; s->edx = g_edx; s->ebx = g_ebx; s->esp = g_esp; s->ebp = g_ebp; s->esi = g_esi; s->edi = g_edi; s->cur = g_cur_func; s->fp = MEM32(RT() + FP_OFF); s->ret = MEM32(RT() + RET_OFF); }
static void restore(const saved_t *s) { MEM32(RT() + FP_OFF) = s->fp; MEM32(RT() + RET_OFF) = s->ret; g_eax = s->eax; g_ecx = s->ecx; g_edx = s->edx; g_ebx = s->ebx; g_esp = s->esp; g_ebp = s->ebp; g_esi = s->esi; g_edi = s->edi; g_cur_func = s->cur; }

#define LOCAL(i) (0x13FEu + (uint32_t)(i))
static uint32_t vm_call(int script, uint32_t id, int argc, const int32_t *args) {
    if (!RT() || argc > 12) return 0;
    saved_t s; save(&s);
    uint32_t nfp = s.fp - 4u * 64u;
    for (int i = 0; i < 32; i++) MEM32(nfp - 4u * (uint32_t)i) = 0;
    for (int i = 0; i < argc; i++) MEM32(nfp - 4u * (uint32_t)(i + 1)) = (uint32_t)args[i];
    MEM32(RT() + FP_OFF) = nfp;
    uint8_t e[160]; int n = 0;
#define B(v) (e[n++] = (uint8_t)(v))
#define W(v) do { uint32_t w_ = (uint32_t)(v); memcpy(e + n, &w_, 4); n += 4; } while (0)
    B(0xAF); B(0x00); n += 4;
    B(0x04); W(LOCAL(0));
    B(0x01); W(id);
    for (int i = 0; i < argc; i++) { B(0x02); W(LOCAL(i + 1)); }
    B(script ? 0x0E : 0x0D); W(32); W(argc);
    B(0x08); B(0x00);
    if (n & 1) B(0x00);
    { uint32_t len = (uint32_t)n; memcpy(e + 2, &len, 4); }
#undef B
#undef W
    uint32_t at = (s.esp - 0x400u - (uint32_t)n) & ~3u, adv = at - 8u;
    for (int i = 0; i < n; i++) MEM8(at + (uint32_t)i) = e[i];
    g_esp = adv - 16u;
    g_esp -= 4; MEM32(g_esp) = adv;
    g_esp -= 4; MEM32(g_esp) = at;
    g_esp -= 4; MEM32(g_esp) = 0;                                   /* return address */
    sub_1001F1F7();
    uint32_t r = MEM32(nfp);
    restore(&s);
    return r;
}
/* one raw statement (bytes copied from the game's own scripts), run by ExecStmt in a scratch frame */
static void run_stmt(const uint8_t *e, int n) {
    if (!RT() || n <= 0 || n > 64) return;
    saved_t s; save(&s);
    MEM32(RT() + FP_OFF) = s.fp - 4u * 64u;
    uint32_t at = (s.esp - 0x400u - (uint32_t)n) & ~3u, adv = at - 8u;
    for (int i = 0; i < n; i++) MEM8(at + (uint32_t)i) = e[i];
    g_esp = adv - 16u;
    g_esp -= 4; MEM32(g_esp) = adv;
    g_esp -= 4; MEM32(g_esp) = at;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001F1F7();
    restore(&s);
}
static uint32_t ext(uint32_t id, int argc, ...) {
    int32_t a[12]; va_list ap; va_start(ap, argc);
    for (int i = 0; i < argc && i < 12; i++) a[i] = va_arg(ap, int32_t);
    va_end(ap);
    return vm_call(0, id, argc, a);
}
#define EXT_SETPOSITION 0x172u                 /* render.SetPosition(obj, x, y, z), world units */
#define EXT_POINTATXZ   0x14Cu                 /* render.PointAtXZ(obj, target) */
#define EXT_ORIENTMODELS 0x148u                /* render.OrientModels(ref, obj, 0, 0, 0, 0, 1): obj takes ref's place and facing */
#define EXT_NETDPSENDMSG 0x211u                /* netgn.NetDPSendMsg(to 0 = all, reliable, &words, bytes) */
static uint32_t script(uint32_t id, int argc, ...);
/* message {type, a, b} to every other copy, reliable; 7966 on the other side hands it to gnome_coop_leave */
static void send3(int32_t type, int32_t a, int32_t b) {
    static uint32_t *buf; if (!buf) buf = hle_alloc(16);
    buf[0] = (uint32_t)type; buf[1] = (uint32_t)a; buf[2] = (uint32_t)b;
    ext(EXT_NETDPSENDMSG, 4, 0, 1, (int32_t)hle_va(buf), 12);
}
/* for mapmod.c: a script's own return value (ExecScript leaves eax unrelated to it) */
uint32_t gnome_script_ret(uint32_t id, int argc, const int32_t *args) { return vm_call(1, id, argc, args); }
static uint32_t script(uint32_t id, int argc, ...) {
    int32_t a[12]; va_list ap; va_start(ap, argc);
    for (int i = 0; i < argc && i < 12; i++) a[i] = va_arg(ap, int32_t);
    va_end(ap);
    return vm_call(1, id, argc, a);
}

/* ---------------------------------------------------------------- state */
static int cfg = -1;                       /* GNOME_COOP: 0 off */
static int want_mission = -1;              /* host: GNOME_COOP_MISSION */
static int active;                         /* a co-op campaign mission is loaded or loading */
static int nplayers, me_ord;               /* players in dpid order; this copy's ordinal (0 = the host, owns H) */
static unsigned net_creates, ai_hits, coll_other, coll_other_ai, hit_other, coll_own, coll_own_ai, made_other, made_other_ok;
static uint32_t shooter_1682;
static unsigned hits_any;      /* objects other players created here (5966: shots), damage to AI (2291) */
static uint32_t dpids[8], slots[8];        /* per ordinal: dpid, slot index into G2022 */
static uint32_t table_id, orig_ptr, orig_size, old_rows, cols;
static uint8_t *big;                       /* the enlarged table (guest-visible) */
static uint32_t extra_unit[8][2];          /* per ordinal 1..: pilot, vehicle */
static uint32_t h_unit;                    /* the mission's own player unit */
static int sent_result, in_adapt;
static int depth_2242, depth_2247, depth_2248, depth_5991;
#define MSG_OBJECTIVE 1750                     /* {1750, objective, state}: host's 8318 */
#define MSG_RADIO     1751                     /* {1751, text, x}: host's 314 */
static int playing;                          /* adapt() done: the mission is being played */
static int from_host;                        /* applying a host message: the joiner's skip lets it through */
static int verdict;
static int won;                              /* this copy's co-op mission ended in a win */                          /* the host's result arrived (5991): the ending scripts may run */
static uint32_t saved_2119; static int have_2119;
static DWORD play_start;
static uint32_t kill_unit_2242;            /* host: a player's unit going through 2242 */
static uint32_t g_pilot_cat; static int hawc_start;   /* adapt(): the pilot catalog; players start in HAWCs */
static int ejected[8];                     /* per ordinal: his eject pilot has been made */

static void config(void) {
    if (cfg >= 0) return;
    const char *e = getenv("GNOME_COOP"); cfg = !(e && *e == '0');
    e = getenv("GNOME_COOP_MISSION"); want_mission = e ? atoi(e) : 0;
    if (want_mission < 0 || want_mission > 22) want_mission = 0;
    if (cfg && want_mission) LOG("host setting: co-op campaign mission %d", want_mission);
}

static int32_t *cell(uint32_t row, uint32_t col) { return (int32_t *)(big + 60 + 4u * (row * cols + col)); }

/* 2523 is about to place table `id`: append the spare rows. */
static uint32_t spare_rows;
static uint32_t prow[8][2];                  /* per extra player: his two rows (pilot, HAWC); prow[0][0]: player 1's eject pilot */
static int32_t porig[8][2][2];               /* what those rows held before (columns 0 and 1) */
static int reused;                           /* 1: the rows are borrowed scenery rows, not appended ones */

/* a type 11 table's header in guest memory, loaded if need be (as TableGet does) */
static uint32_t res_table(uint32_t id) {
    uint32_t sl = SLOT(id);
    if (!sl) return 0;
    if (!MEM32(sl)) {
        uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
        g_esp -= 4; MEM32(g_esp) = 11; g_esp -= 4; MEM32(g_esp) = id; g_esp -= 4; MEM32(g_esp) = 0;
        sub_1001186A();
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    }
    return MEM32(sl);
}
/* class of catalog row c (table 5843 column 3), -1 if unknown */
static int32_t catalog_class(int32_t c) {
    uint32_t h = res_table(5843);
    if (!h || c < 0 || (uint32_t)c >= MEM32(h + 0x28u) || MEM32(h + 0x2Cu) < 4) return -1;
    return (int32_t)MEM32(MEM32(h) + 4u * ((uint32_t)c * MEM32(h + 0x14u) + 3u));
}
static void enlarge(uint32_t id) {
    uint32_t sl = SLOT(id);
    if (!sl) { LOG("table %u has no resource slot; no extra players", id); return; }
    if (!MEM32(sl)) {                                               /* load it, as TableGet would */
        uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
        g_esp -= 4; MEM32(g_esp) = 11; g_esp -= 4; MEM32(g_esp) = id; g_esp -= 4; MEM32(g_esp) = 0;
        sub_1001186A();
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    }
    uint32_t p = MEM32(sl), size = MEM32(sl + 4u);
    if (!p || MEM32(p + 0x10u) != 2) { LOG("table %u is not a 2-D table; no extra players", id); return; }
    uint32_t rows = MEM32(p + 0x28u), c = MEM32(p + 0x2Cu), stride = MEM32(p + 0x14u);
    uint32_t add = 2u * (uint32_t)(nplayers - 1) + 1u;             /* + player 1's eject row (see eject_pilot) */
    if (stride != c || c < 7 || 60u + 4u * rows * c > size) { LOG("table %u: unexpected layout (%u x %u, stride %u, %u bytes)", id, rows, c, stride, size); return; }
    if (MEM32(p) != p + 60u) { LOG("table %u: data is not after its header; no extra players", id); return; }
    /* Units are named on the wire by their row, one byte. A table that has no room below 256 (4-3 War Zone:
       268 rows) lends rows instead: ground decals (catalog class 250/251, the roads and craters 2523 lays
       flat with SetLevel) are placed once and never send or receive a network message, so their row number
       is free to name a player's unit; the decal itself stays where it is. */
    reused = rows + add > 256u;
    { const char *e = getenv("GNOME_COOP_LEND_ROWS");                /* 4-3 tested 2026-12-14; =0 turns it off */
      if (reused && e && *e == '0') { LOG("table %u has %u rows: no room for %u more under the one-byte network id (GNOME_COOP_LEND_ROWS=0)", id, rows, add); return; } }
    if (reused) {
        uint32_t need = add, got = 0, top = rows < 256u ? rows : 256u;
        const uint32_t *cells = (const uint32_t *)ADDR(p + 60u);
        for (uint32_t r = top - 1u; r >= 1u && got < need; r--) {
            int32_t k = catalog_class((int32_t)cells[r * c]);
            if ((k == 250 || k == 251) && cells[r * c + 6u] == 0) { if (got + 1u == need) prow[0][0] = r; else prow[1 + got / 2u][got % 2u] = r; got++; }
        }
        if (got < need) { LOG("table %u has %u rows and too few decal rows to lend (%u of %u)", id, rows, got, need); return; }
        add = 0;
    } else {
        for (int k = 1; k < nplayers; k++) { prow[k][0] = rows + 2u * (uint32_t)(k - 1); prow[k][1] = prow[k][0] + 1u; }
        prow[0][0] = rows + add - 1u;
    }
    uint32_t nsize = 60u + 4u * (rows + add) * c;
    big = hle_alloc(nsize);
    memcpy(big, (const void *)ADDR(p), 60u + 4u * rows * c);
    cols = c; old_rows = rows;
    for (uint32_t r = rows; r < rows + add; r++) *cell(r, 6) = 1;  /* skipped by 2523: placed later */
    for (int k = 0; k < nplayers; k++) for (int j = 0; j < 2; j++) if (k || !j) { porig[k][j][0] = *cell(prow[k][j], 0); porig[k][j][1] = *cell(prow[k][j], 1); }
    MEM32(hle_va(big)) = hle_va(big) + 60u;                         /* header +0 = where the cells are (TableGet reads it) */
    MEM32(hle_va(big) + 0x04u) = nsize - 60u;
    /* the rows stay hidden (TableDim = the old count) until adapt() fills them: the start script and the
       mission's own loops read column 1 of every row and would hand unit 0 to GetProperty */
    MEM32(hle_va(big) + 0x28u) = rows;
    spare_rows = add;
    table_id = id; orig_ptr = p; orig_size = size;
    MEM32(sl) = hle_va(big); MEM32(sl + 4u) = nsize;
    if (reused) LOG("table %u: %u rows, over the one-byte id: player 2 gets decal rows %u and %u", id, rows, prow[1][0], prow[1][1]);
    else LOG("table %u: %u rows + %u spare rows (%u, %u..) for %d more player(s)", id, rows, add, rows, rows, nplayers - 1);
}

static void put_back(void) {
    if (!big) return;
    for (int k = 0; k < nplayers; k++) for (int j = 0; j < 2; j++) {
        if (!k && j) continue;
        uint32_t r = prow[k][j], u = (uint32_t)*cell(r, 1);
        if (u && (int32_t)u != porig[k][j][1] && object(u)) script(2276, 2, (int32_t)u, 1);
        *cell(r, 0) = porig[k][j][0]; *cell(r, 1) = porig[k][j][1];
    }
    uint32_t sl = SLOT(table_id);
    if (sl && MEM32(sl) == hle_va(big)) { MEM32(sl) = orig_ptr; MEM32(sl + 4u) = orig_size; hle_free(big); }
    LOG("mission over: table %u put back", table_id);
    big = NULL; table_id = 0;
}

static uint32_t catalog_of(uint32_t unit) {
    int32_t row = prop(unit, 11);
    if (big && row > 0 && (uint32_t)row < old_rows) return (uint32_t)*cell((uint32_t)row, 0);
    return 0xFFFFFFFFu;
}

/* After 8317: give every player his unit and turn the network game on. */
static void face_like(uint32_t u, uint32_t ref);
static void adapt(void) {
    in_adapt = 1;
    h_unit = G(973);
    if (!h_unit || !object(h_unit)) { LOG("no player unit after the start script"); in_adapt = 0; return; }
    script(5942, 0);                                                /* G1987 */
    int32_t cls = prop(h_unit, 0), team = prop(h_unit, 54), side = prop(h_unit, 115), iff = prop(h_unit, 113);
    uint32_t pilot_cat = cls < 100 ? catalog_of(h_unit) : 5u;
    if (pilot_cat == 0xFFFFFFFFu) pilot_cat = 5u;
    g_pilot_cat = pilot_cat; hawc_start = cls >= 100; memset(ejected, 0, sizeof ejected);
    /* the HAWC a pilot gets: H itself, or the nearest empty vehicle on the player's side */
    uint32_t veh = 0, veh_cat = 0xFFFFFFFFu;
    if (cls >= 100 && cls < 200) { veh = h_unit; veh_cat = catalog_of(h_unit); }
    else if (big) {
        float hx, hz, best = 1e30f; pos(h_unit, &hx, &hz);
        for (uint32_t r = 1; r < old_rows; r++) {
            uint32_t u = (uint32_t)*cell(r, 1); if (!u || u == h_unit || !object(u)) continue;
            int32_t c = prop(u, 0);
            if (c < 100 || c >= 200 || prop(u, 77) > 0 || prop(u, 78) != 0) continue;   /* an empty HAWC */
            if (prop(u, 115) != side && prop(u, 54) != team) continue;                  /* on the player's side */
            float x, z; pos(u, &x, &z); float d = (x - hx) * (x - hx) + (z - hz) * (z - hz);
            if (d < best) { best = d; veh = u; veh_cat = (uint32_t)*cell(r, 0); }
        }
    }
    if (!veh && big) for (uint32_t r = 1; r < old_rows; r++) {
        uint32_t u = (uint32_t)*cell(r, 1); if (!u || !object(u) || prop(u, 0) < 100 || prop(u, 0) >= 200) continue;
        LOG("  no HAWC: row %u unit %u class %d 77=%d 78=%d side %d team %d", r, u, prop(u, 0), prop(u, 77), prop(u, 78), prop(u, 115), prop(u, 54));
    }
    LOG("player unit %u (class %d, team %d, side %d, iff %d), pilot catalog %u, HAWC %u (catalog %d)",
        h_unit, cls, team, side, iff, pilot_cat, veh, (int)veh_cat);
    /* H: the first player's */
    set_prop(h_unit, 77, (int32_t)dpids[0]);
    { uint32_t in = (uint32_t)prop(h_unit, 78); if (in && cls >= 100) set_prop(in, 77, (int32_t)dpids[0]); }
    set_prop(h_unit, 18, 5000 + 11 * (int32_t)slots[0]); set_prop(h_unit, 128, 5000 + 11 * (int32_t)slots[0]);
    if (big) MEM32(hle_va(big) + 0x28u) = old_rows + spare_rows;  /* the spare rows exist from now on */
    for (int k = 1; k < nplayers && big; k++) {
        uint32_t rp = prow[k][0], rv = prow[k][1];
        porig[k][0][1] = *cell(rp, 1); porig[k][1][1] = *cell(rv, 1);   /* a lent row's decal, placed by 2523 */
        /* 2527(row, table, catalog, near, dx, dz, orient, 0): dx/dz world units from near, orient 2 = as the
           catalog has it; face_like() then turns it the way H (or the mission's HAWC) faces */
        /* on foot (1-1): a pilot beside H and an empty HAWC beside the mission's one. In a HAWC (3-2, 4-1..):
           a network game puts no pilot aboard (2094's pilot-aboard branch is single player only), so H is the
           HAWC itself, and so is everyone else's unit: no pilot, the HAWC copy is the player's unit */
        int in_hawc = cls >= 100;
        uint32_t p = in_hawc ? 0 : script(2527, 8, (int32_t)rp, (int32_t)table_id, (int32_t)pilot_cat, (int32_t)h_unit, 260 * k, 120, 2, 0);
        uint32_t v = 0;
        if (veh && veh_cat != 0xFFFFFFFFu) v = script(2527, 8, (int32_t)rv, (int32_t)table_id, (int32_t)veh_cat, (int32_t)veh, in_hawc ? 900 * k : 520 * k, in_hawc ? 0 : -260, 2, 0);
        face_like(p, h_unit); face_like(v, veh);
        if (in_hawc) { p = v; v = 0; rp = rv; }
        if (p) {
            *cell(rp, 1) = (int32_t)p; *cell(rp, 0) = (int32_t)(in_hawc ? veh_cat : pilot_cat);
            script(2094, 4, (int32_t)p, side, team, 1);              /* as the mission's own player unit */
            set_prop(p, 113, iff); set_prop(p, 47, 2242);
            set_prop(p, 77, (int32_t)dpids[k]);
            set_prop(p, 18, 5000 + 11 * (int32_t)slots[k]); set_prop(p, 128, 5000 + 11 * (int32_t)slots[k]);
            set_prop(p, 19, 0); set_prop(p, 143, 0);
        }
        if (v) {
            *cell(rv, 1) = (int32_t)v; *cell(rv, 0) = (int32_t)veh_cat;
            script(2094, 4, (int32_t)v, side, team, 0);              /* empty, the player's side */
            set_prop(v, 113, iff);
        }
        extra_unit[k][0] = p; extra_unit[k][1] = v;
        float x = 0, z = 0; pos(p, &x, &z);
        LOG("player %d (dpid %u, slot %u): %s %u in row %u at %.0f,%.0f, spare HAWC %u", k + 1, dpids[k], slots[k], in_hawc ? "HAWC" : "pilot", p, rp, x, z, v);
    }
    if (me_ord > 0 && extra_unit[me_ord][0]) {
        script(2088, 2, (int32_t)extra_unit[me_ord][0], 1);
        LOG("this copy plays player %d: G973 = %u", me_ord + 1, G(973));
    }
    script(5957, 0);                                                /* G973 (+ vehicles on the host) into G1987 */
    LOG("network on: G1987 = %u with %u units listed, host %d", G(1987), G(1988), is_host());
    play_start = timeGetTime();
    in_adapt = 0; playing = 1;
}

/* unit u turns to face the way ref faces and stays where it is. 2527's own "orient 1" is OrientModels(new,
   near), which moves NEAR onto the new unit (as 2243 moves its death camera onto the player), so it would
   carry the mission's player off his start: call it the other way round and put u back. */
static void face_like(uint32_t u, uint32_t ref) {
    uint32_t o = object(u); if (!o || !object(ref)) return;
    float x = *(float *)ADDR(o + 0x0Cu), y = *(float *)ADDR(o + 0x10u), z = *(float *)ADDR(o + 0x14u);
    ext(EXT_ORIENTMODELS, 7, (int32_t)ref, (int32_t)u, 0, 0, 0, 0, 1);
    ext(EXT_SETPOSITION, 4, (int32_t)u, (int32_t)lroundf(x * 100.0f), (int32_t)lroundf(y * 100.0f), (int32_t)lroundf(z * 100.0f));
}

/* Progress, per player: a co-op win unlocks the next mission in this player's own campaign, as a single
   player win does in 6008: G2428 (the highest mission the PDA offers) = mission + 2, written to
   7THLEVEL.INI with 6008's own ini_write statement. A network game never reaches 6008 (its end is the
   score screen), so without this a co-op win counted for nobody. */
static void save_progress(void) {
    static const uint8_t ini_write_2428[14] = { 0xE4, 0x00, 0x7C, 0x09, 0x00, 0x00, 0x07, 0x85, 0x00, 0x00, 0xEC, 0x81, 0x00, 0x00 };
    uint32_t k = G(2118);
    if (k < 1 || k > 22) return;
    if (k + 2u > G(2428)) {
        uint32_t was = G(2428);
        G(2428) = k + 2u;
        run_stmt(ini_write_2428, sizeof ini_write_2428);
        LOG("progress: mission %u won, this player's campaign now offers up to %u (was %u)", k, G(2428), was);
    } else LOG("progress: mission %u won, already unlocked (G2428 %u)", k, G(2428));
}

/* the dpid of the player driving unit (a HAWC carries its pilot in 78 and has no 77 of its own) */
static int32_t owner_of(uint32_t unit) {
    int32_t o = prop(unit, 77);
    if (o <= 0 && prop(unit, 0) >= 100) { uint32_t in = (uint32_t)prop(unit, 78); if (in) o = prop(in, 77); }
    return o;
}
static int is_player_unit(uint32_t unit) {
    int32_t o = prop(unit, 77);
    if (o <= 0) return 0;
    for (int i = 0; i < nplayers; i++) if ((uint32_t)o == dpids[i]) return 1;
    return 0;
}

/* A player's own HAWC is destroyed with nobody aboard. In single player the mission's HAWC carries a pilot
   (2094's pilot-aboard branch, single player only), so 2242 -> 2278 -> 2241 ejects him and he plays on foot.
   In a network game nobody is aboard: 2241 had no pilot to eject, 2276 freed the HAWC, and G973 still named
   it, so the HUD (1216 -> 1217 -> 1219 -> 582) read the freed unit and the copy crashed (1-5, the joiner).
   So every copy makes that player's pilot in his free row (player 1: the extra row enlarge() adds; others:
   their pilot row, unused when they start in a HAWC), the same row and id on every copy, and puts him
   aboard (78) before 2278 runs: 2241 then ejects him, and on the owner's copy 2088 makes him G973 and he is
   listed in G1987. Once only: if the pilot is gone too, the HAWC goes the single-player no-eject way
   (property 100 = 0: 2242 -> 2243(1), the death camera), which is the player's death (see 2242 below). */
static int ord_of(int32_t dpid) { for (int i = 0; i < nplayers; i++) if ((uint32_t)dpid == dpids[i]) return i; return -1; }
static uint32_t eject_made;                /* the pilot eject_pilot() made for the 2242 running now */
static uint32_t g973_2242;                 /* G973 when the outermost 2242 began */
static void eject_pilot(uint32_t hawc) {
    int k = ord_of(prop(hawc, 77));
    uint32_t r = k < 0 ? 0 : prow[k][0];
    if (k < 0 || !big || !r || !hawc_start || ejected[k] || (getenv("GNOME_COOP_EJECT") && *getenv("GNOME_COOP_EJECT") == '0')) {
        set_prop(hawc, 100, 0);
        LOG("player %d's HAWC %u destroyed with nobody aboard: no pilot to eject, his death", k + 1, hawc);
        return;
    }
    ejected[k] = 1;
    uint32_t p = script(2527, 8, (int32_t)r, (int32_t)table_id, (int32_t)g_pilot_cat, (int32_t)hawc, 0, 0, 2, 0);
    if (!p || !object(p)) { set_prop(hawc, 100, 0); LOG("player %d's HAWC %u: the eject pilot was not made (row %u), his death", k + 1, hawc, r); return; }
    *cell(r, 1) = (int32_t)p; *cell(r, 0) = (int32_t)g_pilot_cat;
    script(2094, 4, (int32_t)p, prop(hawc, 115), prop(hawc, 54), 1);
    set_prop(p, 113, prop(hawc, 113)); set_prop(p, 47, 2242);
    set_prop(p, 77, prop(hawc, 77));
    set_prop(p, 18, 5000 + 11 * (int32_t)slots[k]); set_prop(p, 128, 5000 + 11 * (int32_t)slots[k]);
    set_prop(p, 19, 0); set_prop(p, 143, 0);
    set_prop(hawc, 78, (int32_t)p);
    eject_made = p;
    LOG("player %d's HAWC %u destroyed with nobody aboard: pilot %u (row %u) ejects", k + 1, hawc, p, r);
}

static void send_result(int win, const char *why) {
    if (sent_result) return;
    sent_result = 1; won = win;
    int32_t team = (int32_t)script(2081, 2, (int32_t)G(973), 54);
    script(5989, 2, team, win);                                     /* message 1700 to every copy */
    LOG("host result: %s (%s), team %d sent to every player", win ? "WON" : "LOST", why, team);
}

/* GNOME_TEST_COOP_GOD (tests, every copy): players' units take no damage and cannot be killed */
static int test_god(void) { static int g = -1; if (g < 0) g = gnome_test_env("GNOME_TEST_COOP_GOD") != NULL; return g; }

/* ---------------------------------------------------------------- hooks (timertrace.c gnome_exec_script) */
/* Before script `sid` runs. 1 = skip it (the caller returns 1 for it). */
int gnome_coop_enter(uint32_t sid) {
    config();
    if (!cfg || !RT()) return 0;
    uint32_t fp = MEM32(RT() + FP_OFF), L0 = MEM32(fp), L1 = MEM32(fp - 4);
    { static int tr = -1; static unsigned cnt; if (tr < 0) { const char *e = getenv("GNOME_TRACE_COOP"); tr = e && *e == '2'; }
      if (tr && active && cnt < 20000) { cnt++; fprintf(stderr, "[coop-s] %u (%d, %d)\n", sid, (int32_t)L0, (int32_t)L1); fflush(stderr); } }
    switch (sid) {
    case 7746: case 7747: case 7753:                                /* host: settings to joiners, launch */
        if (want_mission && G(2430) == 1) {
            if (G(2118) != (uint32_t)want_mission) LOG("host: G2118 %u -> campaign mission %d (co-op)", G(2118), want_mission);
            G(2118) = G(2141) = (uint32_t)want_mission; G(1982) = 0; G(1983) = 0;
        }
        return 0;
    case 8317:
        if (want_mission && G(982) && G(2430) == 1) { G(2118) = G(2141) = (uint32_t)want_mission; }
        if (!G(982) || G(2118) < 1 || G(2118) > 22) { active = 0; return 0; }
        active = 1; sent_result = 0; nplayers = 0; me_ord = 0; big = NULL; table_id = 0;
        depth_2242 = depth_2247 = depth_2248 = depth_5991 = 0; verdict = 0; won = 0; playing = 0; net_creates = ai_hits = coll_other = coll_other_ai = hit_other = coll_own = coll_own_ai = made_other = made_other_ok = hits_any = 0;
        memset(extra_unit, 0, sizeof extra_unit);
        for (uint32_t i = 0; i < 8; i++) if (G(2022 + i)) { dpids[nplayers] = G(2022 + i); slots[nplayers] = i; nplayers++; }
        /* 5946 shuffled G2022, so order the players by DirectPlay id instead: the session's creator (the host)
           gets the first id, so player 1 = the host on every copy, and every copy agrees on who is who */
        for (int a = 1; a < nplayers; a++) for (int b = a; b > 0 && dpids[b] < dpids[b - 1]; b--) {
            uint32_t d = dpids[b]; dpids[b] = dpids[b - 1]; dpids[b - 1] = d; d = slots[b]; slots[b] = slots[b - 1]; slots[b - 1] = d;
        }
        for (int a = 0; a < nplayers; a++) if (dpids[a] == G(2234)) me_ord = a;
        if (nplayers < 1) nplayers = 1;
        saved_2119 = G(2119); have_2119 = 1; G(2119) = G(2118);   /* 8318 records the co-op mission's objectives */
        LOG("network game starts campaign mission %u: %d player(s), this copy is player %d (dpid %u)", G(2118), nplayers, me_ord + 1, G(2234));
        return 0;
    case 2523:
        if (active && !big && nplayers > 1) enlarge(L1);
        return 0;
    case 2520:
        if (active) {
            if (won) save_progress();
            put_back();
            if (have_2119) { G(2119) = saved_2119; have_2119 = 0; }
            active = 0;
        }
        return 0;
    }
    if (!active || !net()) return 0;
    int host = is_host();
    switch (sid) {
    case 2276:                                                      /* (unit, ..): frees the unit */
        /* RENDER's object slot keeps pointing at the freed memory, so object() cannot tell: forget the id
           here (the game's own 2276 clears its row's cell) or the position line reads freed memory */
        if (h_unit == L0) h_unit = 0;
        for (int k = 0; k < 8; k++) for (int j = 0; j < 2; j++) if (extra_unit[k][j] == L0) extra_unit[k][j] = 0;
        return 0;
    case 2241:                                                      /* (vehicle, ..): its pilot (78) gets out */
        { int k = ord_of(prop(L0, 77)); uint32_t in = (uint32_t)prop(L0, 78);
          if (playing && k >= 0 && in && prop(L0, 0) >= 100) { if (k == 0) h_unit = in; else extra_unit[k][0] = in; } }
        return 0;
    case 2242:
        if (!depth_2242++) g973_2242 = G(973);
        if (playing && prop(L0, 0) >= 100 && prop(L0, 0) < 200 && !prop(L0, 78) && is_player_unit(L0)) eject_pilot(L0);
        if (host && L0 != G(973) && is_player_unit(L0) && !prop(L0, 100) && (prop(L0, 0) < 100 || !prop(L0, 78))) kill_unit_2242 = L0;
        return 0;
    case 2247: depth_2247++; return 0;
    case 2248: depth_2248++; return 0;
    case 5966: net_creates++; return 0;
    case 2228: {                                                    /* a projectile touches something */
        int32_t o = owner_of((uint32_t)prop(L0, 42));
        if (o > 0 && (uint32_t)o != G(2234)) { coll_other++; if (L1 && prop(L1, 77) == -1) coll_other_ai++; }
        if (o > 0 && (uint32_t)o == G(2234)) { coll_own++; if (L1 && prop(L1, 77) == -1) coll_own_ai++; }
        return 0; }
    case 1709: {                                                    /* (target, part, projectile): damage */
        uint32_t L2 = MEM32(fp - 8); int32_t o = owner_of((uint32_t)prop(L2, 42));
        if (o > 0 && (uint32_t)o != G(2234)) hit_other++;
        hits_any++;
        return 0; }
    case 1682: shooter_1682 = L0; return 0;
    case 2078:                                                      /* kill(unit, killer's dpid, from network) */
        if (test_god() && is_player_unit(L0)) return 1;
        if (prop(L0, 77) == -1 && prop(L0, 0) >= 100 && prop(L0, 0) < 200)
            LOG("enemy %u (row %d) destroyed, killer dpid %d%s", L0, prop(L0, 11), (int32_t)L1, (int32_t)L1 > 0 && (uint32_t)L1 != G(2234) ? " (another player)" : "");
        return 0;
    case 2291:                                                      /* (unit, part, damage, ..): a part loses health */
        if (test_god() && is_player_unit(L0)) return 1;
        if (prop(L0, 77) == -1 && prop(L0, 0) >= 100 && prop(L0, 0) < 200) ai_hits++;
        return 0;
    /* objectives and the mission's radio messages: the host's are everyone's. 8318(objective, state)
       records an objective, 314(text, x) is the mission scripts' message line (only mission scripts call
       it). The host forwards both (1750, 1751); a joiner shows only what the host sends. */
    case 8318: case 314:
        if (!playing) return 0;                                     /* the start script's own: the same on every copy */
        if (host) { send3(sid == 8318 ? MSG_OBJECTIVE : MSG_RADIO, (int32_t)L0, (int32_t)L1); return 0; }
        if (from_host) return 0;
        { static unsigned said; if (said++ < 20) LOG("joiner: own %s (%d, %d) skipped (the host's arrives)", sid == 8318 ? "objective" : "message", (int32_t)L0, (int32_t)L1); }
        return 1;
    case 5991: depth_5991++; verdict = 1; won = L1 && (int32_t)script(2081, 2, (int32_t)G(973), 54) == (int32_t)L0; LOG("host's verdict arrived: team %d, %s", (int32_t)L0, L1 ? "won" : "lost"); return 0;
    case 2243:
        if (host) { send_result((int32_t)L0 == 2, L0 == 2 ? "objectives complete" : L0 == 1 ? "own pilot died" : "mission failed"); return 0; }
        if (verdict || depth_2242 || depth_2247 || depth_2248) return 0;
        LOG("joiner: mission end %d from its own scripts skipped (the host decides)", (int32_t)L0); return 1;
    case 2245:
        if (host || verdict || depth_2248) return 0;   /* the verdict's 2246 timer runs 2245 */
        LOG("joiner: objectives-complete 2245 skipped (the host decides)"); return 1;
    case 2246: case 2249:
        if (host || verdict) return 0;
        LOG("joiner: %s %u skipped (the host decides)", sid == 2246 ? "win" : "lose", sid); return 1;
    }
    return 0;
}

void gnome_coop_leave(uint32_t sid, uint32_t ret) {
    if (!cfg || !RT()) return;
    switch (sid) {
    case 8317:
        if (active) adapt();
        return;
    case 1682: {                                                    /* (shooter, weapon, ..): the projectile or 0 */
        int32_t o = owner_of(shooter_1682);
        if (active && o > 0 && (uint32_t)o != G(2234)) { made_other++; if (MEM32(RT() + RET_OFF)) made_other_ok++; }
        return; }
    case 7966:                                                      /* a game message was read into G2243 */
        if (active && net() && !is_host() && (G(2243) == MSG_OBJECTIVE || G(2243) == MSG_RADIO)) {
            int32_t a = (int32_t)G(2244), b = (int32_t)G(2245);
            from_host = 1; script(G(2243) == MSG_OBJECTIVE ? 8318 : 314, 2, a, b); from_host = 0;
            LOG("host's %s arrived: (%d, %d)", G(2243) == MSG_OBJECTIVE ? "objective" : "message", a, b);
        }
        return;
    case 2242:
        if (depth_2242) depth_2242--;
        if (!depth_2242 && playing && G(973) != g973_2242 && G(973) && prop(G(973), 0) < 100 && prop(G(973), 77) == (int32_t)G(2234)) {
            uint32_t p = G(973);                                    /* this player got out of his HAWC: his pilot */
            script(5958, 1, (int32_t)p);                            /* is listed, so this copy sends his updates */
            set_prop(p, 18, 5000 + 11 * (int32_t)slots[me_ord]); set_prop(p, 128, 5000 + 11 * (int32_t)slots[me_ord]);
            LOG("ejected: this player is pilot %u now (was %u)", p, g973_2242);
        }
        if (eject_made) { uint32_t p = eject_made; eject_made = 0; if (!object(p)) LOG("eject: pilot %u is gone", p); }
        if (kill_unit_2242) {
            uint32_t u = kill_unit_2242; kill_unit_2242 = 0;
            LOG("host: player pilot %u (dpid %d) died", u, prop(u, 77));
            if (!sent_result && G(1828) != 1) { script(2249, 1, 1000); }   /* lost, as for the host's own pilot */
        }
        return;
    case 2247: if (depth_2247) depth_2247--; return;
    case 2248: if (depth_2248) depth_2248--; return;
    case 5991: if (depth_5991) depth_5991--; return;
    case 2527:                                                      /* host: a mission script's new unit */
        (void)ret;   /* ExecScript's eax is the statement status; a script's return value is at rt+0x3E1F */
        /* only once adapt() has made G1987: a start script that places units with 2527 itself (4-2) runs before
           that, and 5958 on the missing list crashed the host; 5957 lists those units in adapt() anyway */
        if (active && playing && !in_adapt && net() && is_host() && MEM32(RT() + RET_OFF)) {
            uint32_t u = MEM32(RT() + RET_OFF); int32_t c = prop(u, 0);
            if (((c >= 100 && c < 231) || c == 232 || c == 234) && prop(u, 77) <= 0) {
                script(5958, 1, (int32_t)u);
                LOG("host: unit %u (class %d) added by the mission is now synced", u, c);
            }
        }
        return;
    }
}

/* ---------------------------------------------------------------- service tick: log, tests */
void gnome_coop_tick(void) {
    if (!cfg || !active || !RT() || !net() || in_adapt) return;
    if ((int16_t)MEM16(0x1013CF40u) != 1) return;
    static int trace = -1; if (trace < 0) { const char *e = getenv("GNOME_TRACE_COOP"); trace = e && *e == '1'; }
    static DWORD next; DWORD now = timeGetTime();
    if ((int32_t)(now - next) >= 0) {
        next = now + (trace ? 1000u : 5000u);
        char line[512]; int n = 0;
        n += _snprintf(line + n, sizeof line - n, "t=%lus me=%u", (unsigned long)((now - play_start) / 1000u), G(973));
        uint32_t units[8]; int nu = 0;
        units[nu++] = h_unit;
        for (int k = 1; k < nplayers && nu < 8; k++) units[nu++] = extra_unit[k][0];
        for (int i = 0; i < nu; i++) {
            float x, z; uint32_t u = units[i]; if (!u) continue;
            /* a pilot in a HAWC: the HAWC carries him (its 78 is the pilot) */
            if (big) for (uint32_t r = 1; r < old_rows + spare_rows; r++) { uint32_t w = (uint32_t)*cell(r, 1); if (w && w != u && (uint32_t)prop(w, 78) == u) { u = w; break; } }
            if (pos(u, &x, &z)) n += _snprintf(line + n, sizeof line - n, " | P%d unit %u (77=%d) %.0f,%.0f", i + 1, u, prop(u, 77), x, z);
        }
        int alive = 0;
        if (big) for (uint32_t r = 1; r < old_rows; r++) { uint32_t u = (uint32_t)*cell(r, 1); if (u && object(u) && prop(u, 77) == -1 && prop(u, 0) >= 100 && prop(u, 0) < 200) alive++; }
        { int shown = 0;                                            /* the first live enemies, as this copy sees them */
          if (big) for (uint32_t r = 1; r < old_rows && shown < 3; r++) { uint32_t u = (uint32_t)*cell(r, 1); float x, z;
            if (u && object(u) && prop(u, 77) == -1 && prop(u, 0) >= 100 && prop(u, 0) < 200 && pos(u, &x, &z)) { n += _snprintf(line + n, sizeof line - n, " | E%u %.1f,%.1f", u, x, z); shown++; } } }
        n += _snprintf(line + n, sizeof line - n, " | AI vehicles %d, kills G707=%d/%d | shots from others %u (made %u/%u, touching %u, AI %u, damage calls %u), own touching %u (AI %u), damage calls any %u, hits on AI %u",
                       alive, (int32_t)G(707), (int32_t)G(2432), net_creates, made_other_ok, made_other, coll_other, coll_other_ai, hit_other, coll_own, coll_own_ai, hits_any, ai_hits);
        LOG("%s", line);
    }
    /* GNOME_TEST_COOP_KILL=s[,s..] (tests) */
    static int armed = -1, nk, next_k; static DWORD at[8];
    if (armed < 0) {
        const char *e = gnome_test_env("GNOME_TEST_COOP_KILL"); nk = 0;
        while (e && *e && nk < 8) { int v = atoi(e); if (v > 0) at[nk++] = (DWORD)v * 1000u; e = strchr(e, ','); if (e) e++; }
        armed = nk > 0;
    }
    if (armed == 1 && next_k < nk && (int32_t)(now - (play_start + at[next_k])) >= 0 && big) {
        next_k++;
        float mx, mz, best = 1e30f; uint32_t target = 0;
        if (!pos(G(973), &mx, &mz)) return;
        for (uint32_t r = 1; r < old_rows; r++) {
            uint32_t u = (uint32_t)*cell(r, 1); if (!u || !object(u)) continue;
            int32_t c = prop(u, 0);
            if (c < 100 || c >= 200 || prop(u, 77) != -1 || prop(u, 54) == prop(G(973), 54)) continue;
            float x, z; pos(u, &x, &z); float d = (x - mx) * (x - mx) + (z - mz) * (z - mz);
            if (d < best) { best = d; target = u; }
        }
        if (!target) { LOG("test kill: no enemy vehicle left"); return; }
        LOG("test kill: destroying enemy %u (row %d) as player dpid %u", target, prop(target, 11), G(2234));
        uint32_t r = script(2078, 3, (int32_t)target, (int32_t)G(2234), 0);
        LOG("test kill: 2078 returned %u, kills G707=%d/%d", r, (int32_t)G(707), (int32_t)G(2432));
    }
    /* GNOME_TEST_COOP_NEAR=s (tests, set it on every copy): s seconds into play the nearest enemy vehicle is
       pulled to 400 units of the last player's unit, so a joiner's real weapons can be tried without a long
       walk. Every copy moves it the same way: an AI unit that stands still sends only the short "stopped"
       update (kind 12, no position), so a teleport on the host alone would never reach the joiner. */
    static int near_s = -1;
    if (near_s < 0) { const char *e = gnome_test_env("GNOME_TEST_COOP_NEAR"); near_s = e ? atoi(e) : 0; }
    if (near_s > 0 && big && nplayers > 1 && (int32_t)(now - (play_start + (DWORD)near_s * 1000u)) >= 0) {
        near_s = 0;
        uint32_t pu = extra_unit[nplayers - 1][0], target = 0; float px, pz, best = 1e30f;
        if (big) for (uint32_t r = 1; r < old_rows + spare_rows; r++) { uint32_t w = (uint32_t)*cell(r, 1); if (w && w != pu && (uint32_t)prop(w, 78) == pu) { pu = w; break; } }
        if (pu && pos(pu, &px, &pz)) {
            for (uint32_t r = 1; r < old_rows; r++) {
                uint32_t u = (uint32_t)*cell(r, 1); if (!u || !object(u) || prop(u, 77) != -1) continue;
                int32_t c = prop(u, 0); if (c < 100 || c >= 200 || prop(u, 54) == prop(pu, 54)) continue;
                float x, z; pos(u, &x, &z); float d = (x - px) * (x - px) + (z - pz) * (z - pz);
                if (d < best) { best = d; target = u; }
            }
            if (target) {
                /* pulled in along the line between them, to 400 units: it comes from where it was, so nothing the
                   mission placed (a hill, a wall) stands between them that was not there already */
                float y = *(float *)ADDR(object(target) + 0x10u), ex, ez; pos(target, &ex, &ez);
                float dx = ex - px, dz = ez - pz, d = sqrtf(dx * dx + dz * dz); if (d < 1.0f) d = 1.0f;
                ext(EXT_SETPOSITION, 4, (int32_t)target, (int32_t)lroundf((px + dx / d * 4.0f) * 100.0f), (int32_t)lroundf(y * 100.0f),
                    (int32_t)lroundf((pz + dz / d * 4.0f) * 100.0f));
                LOG("test near: enemy %u moved next to player %d's unit %u", target, nplayers, pu);
                /* GNOME_TEST_COOP_WEAK (tests, every copy): that enemy's parts keep 1 health point (column 3 of its
                   part table, property 85), so one real hit of any weapon destroys a part through 1709 -> 2291 */
                uint32_t t = (uint32_t)prop(target, 85), sl = t ? SLOT(t) : 0, h = sl ? MEM32(sl) : 0;
                if (gnome_test_env("GNOME_TEST_COOP_WEAK") && h && MEM32(h + 0x10u) == 2) {
                    uint32_t rows = MEM32(h + 0x28u), cs = MEM32(h + 0x14u);
                    for (uint32_t r = 0; r < rows; r++) { MEM32(MEM32(h) + 4u * (r * cs + 1u)) = 0; MEM32(MEM32(h) + 4u * (r * cs + 3u)) = 1; }
                    LOG("test weak: enemy %u's %u parts now have no armour and 1 health", target, rows);
                }
            }
        }
    }
    /* GNOME_TEST_COOP_END=s (tests, host): s seconds into play the host wins the mission (2243(2), as when its
       objectives are complete), so the end path can be checked on every mission without playing it */
    static int end_s = -1;
    if (end_s < 0) { const char *e = gnome_test_env("GNOME_TEST_COOP_END"); end_s = e ? atoi(e) : 0; }
    if (end_s > 0 && is_host() && (int32_t)(now - (play_start + (DWORD)end_s * 1000u)) >= 0) {
        end_s = 0;
        LOG("test end: host ends the mission as won");
        script(2243, 1, 2);
    }
    /* GNOME_TEST_COOP_BOARD=s (tests): s seconds into play a joiner's pilot boards his spare HAWC (2240, as walking into its hatch) */
    static int board_s = -1;
    if (board_s < 0) { const char *e = gnome_test_env("GNOME_TEST_COOP_BOARD"); board_s = e ? atoi(e) : 0; }
    if (board_s > 0 && me_ord > 0 && (int32_t)(now - (play_start + (DWORD)board_s * 1000u)) >= 0) {
        board_s = 0;
        uint32_t p = extra_unit[me_ord][0], v = extra_unit[me_ord][1];
        if (p && v) ext(EXT_POINTATXZ, 2, (int32_t)p, (int32_t)v);  /* 2240 boards only a HAWC the pilot faces */
        uint32_t r = (p && v) ? script(2240, 3, (int32_t)p, (int32_t)v, 0) : 0;   /* the network way: steal request to the owner */
        LOG("test board: pilot %u -> HAWC %u: 2240 returned %u, G973 = %u, HAWC 78 = %d", p, v, r, G(973), prop(v, 78));
    }
    /* GNOME_TEST_COOP_AIM=s (tests): from s seconds on, for 60 s, this copy's unit keeps facing the nearest
       enemy vehicle (PointAtXZ), so held fire keys hit it. */
    static int aim_s = -1; static DWORD aim_next;
    if (aim_s < 0) { const char *e = gnome_test_env("GNOME_TEST_COOP_AIM"); aim_s = e ? atoi(e) : 0; }
    if (aim_s > 0 && big) {
        DWORD from = play_start + (DWORD)aim_s * 1000u;
        if ((int32_t)(now - from) >= 0 && (int32_t)(now - (from + 60000u)) < 0 && (int32_t)(now - aim_next) >= 0) {
            aim_next = now + 250u;
            uint32_t me = G(973), target = 0; float mx, mz, best = 1e30f;
            if (pos(me, &mx, &mz)) {
                for (uint32_t r = 1; r < old_rows; r++) {
                    uint32_t u = (uint32_t)*cell(r, 1); if (!u || !object(u) || prop(u, 77) != -1) continue;
                    int32_t c = prop(u, 0); if (c < 100 || c >= 200 || prop(u, 54) == prop(me, 54)) continue;
                    float x, z; pos(u, &x, &z); float d = (x - mx) * (x - mx) + (z - mz) * (z - mz);
                    if (d < best) { best = d; target = u; }
                }
                if (target) ext(EXT_POINTATXZ, 2, (int32_t)me, (int32_t)target);
                static int said; if (!said++) LOG("test aim: unit %u faces enemy %u", me, target);
            }
        }
    }
}
