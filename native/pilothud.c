/* Health of the pilot on foot, on screen.

   In 1997 a pilot on foot (the player's unit G973 has class, property 0, below 100: an ejected
   pilot or a mission that starts on foot) had no health readout at all; only HAWCs have cockpit
   gauges (shield/power bars 873/872, the green damage panel 980). The pilot's helmet HUD (gauge
   table property 93, e.g. 2836: rows of kind 2 compass, 4 crosshair, 26 IFF code, 25 weapons)
   has nothing for it, and the pilot has no shields (properties 94/97/134 are 0).

   A pilot's health is its part table, property 85 (script 2286 fills it; a copy per unit): row 0
   is a header, rows 1..n are the body parts, column 2 = a part's full health, column 3 = what is
   left (2294 takes damage off column 3). Table property 84 column 3 names the script run when a
   part reaches 0 (2291 -> 2294 -> script_L8): 2301 and 2304 return 1 = the pilot dies, 2302 and
   2303 return 0 (no effect). So the pilot dies when the first vital part (any part whose script is
   not 2302/2303; parts with no script kill too) runs out. Shown here: "HEALTH 56%" = the weakest
   vital part's column 3 / column 2, rounded up, so 0% is exactly the moment the pilot dies.

   Drawn with the game's own text machinery: sprite 970 / text 972, the cockpit's target-info text
   (kind 12 gauge, scripts 973/975/974), which a pilot's helmet never uses. The value goes into
   string 3 (975's own scratch string) and text_set 972, text_set_color 0x84 (the HUD green 975
   uses for friends; 0x9A, its enemy red, at 25% and below), the sprite at the right of the visor
   mirroring the compass, level 4 like the IFF code (884), cel 1 = the text only, on a black box
   with a thin green frame like the kill message (the backing, below). Re-read every
   100 ms of real time (any frame rate; healing shows too) and redrawn only when the number
   changes. When the player's unit is no longer a pilot it is hidden (SpriteMsg(970, 8), 974's
   statement), unless the new unit's cockpit has a kind 12 gauge: then the game's own setup (1218 ->
   1220 -> 973) already owns 970. Reads only state every copy keeps and draws locally, so nothing
   new goes on the wire. GNOME_PILOT_HEALTH=0 keeps the 1997 behaviour.
   GNOME_TEST_PILOT_HIT=s:part:dmg[,...] (tests only): s seconds after the player is on foot, the
   game's damage script 2291(G973, part, dmg, 0, 0, 0) hits that part (a negative dmg heals it by
   setting column 3 back up, capped at column 2). */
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
#define LV(i) (0x13FEu + (uint32_t)(i))   /* variable id of local Li */

void sub_1001F1F7(void);    /* ExecStmt(stmt, int *advance) */
void sub_1001FCFE(void);    /* run script(id) */
void sub_100227EE(void);    /* string id -> pointer (string variables are 1-based, 256 bytes) */
void sub_1001182D(void);    /* resource id -> its slot: +0 current data (a text's rendered bitmap), +8 the text object */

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
static uint32_t stack_top, nfp;
/* Copies a statement onto the guest stack (below g_esp, which then moves under it) and runs it. */
static void run(const uint8_t *st, size_t len) {
    uint32_t at = (stack_top - 0x100u - (uint32_t)len) & ~3u, adv = at - 8u;
    for (size_t i = 0; i < len; i++) MEM8(at + i) = st[i];
    g_esp = adv - 16u;
    uint32_t args[2] = {at, adv};
    call(sub_1001F1F7, 2, args);
}

/* Expression statements (0xAF: u16 op, u32 length, stack expression ending in 0): 01 constant,
   04 address of a variable, 0D call builtin/extern (u32 unused, u32 argc), 08 store. */
static uint8_t eb[96]; static int en;
static void e_begin(void) { eb[0] = 0xaf; eb[1] = 0; en = 6; }
static void e_u32(uint8_t op, uint32_t v) { eb[en++] = op; memcpy(eb + en, &v, 4); en += 4; }
static void e_call(uint32_t fid, int argc, const int32_t *a) {
    e_u32(0x01, fid);
    for (int i = 0; i < argc; i++) e_u32(0x01, (uint32_t)a[i]);
    eb[en++] = 0x0d; memset(eb + en, 0, 4); memcpy(eb + en + 4, &argc, 4); en += 8;
}
static void e_end(void) { eb[en++] = 0; if (en & 1) eb[en++] = 0; uint32_t n = (uint32_t)en; memcpy(eb + 2, &n, 4); run(eb, (size_t)en); }
/* L1 = fn(args): the result through our frame's L1 */
static int32_t fcall(uint32_t fid, int argc, const int32_t *a) {
    MEM32(nfp - 4) = 0;
    e_begin(); e_u32(0x04, LV(1)); e_call(fid, argc, a); eb[en++] = 0x08; e_end();
    return (int32_t)MEM32(nfp - 4);
}
#define F_SPRITEMSG 0xCEu   /* builtins, web/src/names.js */
#define F_TABLEDIM 0x44u
#define F_TABLEGET 0x52u
#define F_TABLESET 0xC1u
#define F_GETPROP 0x117u    /* render.GetProperty */
static int32_t getprop(uint32_t unit, int p) { int32_t a[2] = {(int32_t)unit, p}; return fcall(F_GETPROP, 2, a); }
static int32_t tget(int32_t t, int i, int j) { int32_t a[3] = {t, i, j}; return fcall(F_TABLEGET, 3, a); }
static int32_t tdim(int32_t t, int k) { int32_t a[2] = {t, k}; return fcall(F_TABLEDIM, 2, a); }
static void tset(int32_t t, int32_t v, int i, int j) { int32_t a[4] = {t, v, i, j}; fcall(F_TABLESET, 4, a); }
static void spritemsg(int argc, const int32_t *a) { e_begin(); e_call(F_SPRITEMSG, argc, a); e_end(); }

#define SPRITE 970
/* text_set 972 <- string 3: script 975 +0x03B6 */
static const uint8_t st_text[] = {0xc2,0x00, 0xcc,0x03,0x00,0x00, 0x00,0x00,0x00,0x00, 0x03,0x00,0x00,0x00, 0x00,0x00,0x00,0x00};
/* text_set_color 972, 0x84: script 975 +0x0404 (colour at [6]) */
static const uint8_t st_color[] = {0xc3,0x00, 0xcc,0x03,0x00,0x00, 0x84,0x00,0x00,0x00, 0x00,0x00};
/* sprite_set_level 970, 4: script 884 +0x0058 with 881 -> 970 */
static const uint8_t st_level[] = {0x71,0x00, 0xca,0x03,0x00,0x00, 0x04,0x00,0x00,0x00, 0x00,0x00};
#define HUD_X 152           /* relative to the screen centre; text 972 sits 40 below its sprite: x 472, y 314, the compass (kind 2 at 168, 320) mirrored, the box kept clear of the visor edge */
#define HUD_Y 34

/* The backing: the kill message's look (bitmap 8079: black index 181 inside a 1-pixel green index 132
   frame) behind the text, so it reads over bright sand and green grass alike. Type 21 texts have no
   background, and no free sprite has such a box, so the text's own bitmap becomes the box: RTLIB32
   renders a text (0x10020B1A -> 0x10020C60 -> 0x10020D8F, DrawTextA) into a bitmap the size of its
   box, the text object's +0x3A width / +0x3E height (0 = just the text, 972's case), with its
   +0x42 DrawText flags, maps it to palette indices (0 = transparent) and stores it as the resource's
   data (slot +0; the slot's +8 is the text object, from text_set's handler 0x1001B274). So for our
   own text_set the box is set to BOX_W x BOX_H with DT_SINGLELINE (DT_CENTER | DT_VCENTER centre it
   then), and afterwards the transparent pixels become black and the edge the green frame (bitmap
   +4 width, +8 row bytes, +0xC height, +0x20 pixels). The text object is put back at once, so the
   cockpit's target panel draws 972 as it always did. */
#define BOX_W 107
#define BOX_H 17
static uint32_t box_bitmap;                 /* the bitmap we framed; re-rendered by anyone else = not ours */
static uint32_t text_slot(void) { uint32_t id = 972; g_esp = stack_top - 0x200u; return call(sub_1001182D, 1, &id); }
static void boxed_text(int col) {
    uint32_t slot = text_slot(), obj = slot ? MEM32(slot + 8) : 0;
    if (slot && !obj) {                     /* the first text_set creates 972's text object: make it, then size the box */
        run(st_text, sizeof st_text);
        slot = text_slot(); obj = slot ? MEM32(slot + 8) : 0;
    }
    uint32_t ow = 0, oh = 0, of = 0;
    if (obj) { ow = MEM32(obj + 0x3A); oh = MEM32(obj + 0x3E); of = MEM32(obj + 0x42); MEM32(obj + 0x3A) = BOX_W; MEM32(obj + 0x3E) = BOX_H; MEM32(obj + 0x42) = of | 0x20u; }
    uint8_t c[sizeof st_color]; memcpy(c, st_color, sizeof c); c[6] = (uint8_t)col;
    run(c, sizeof c);
    run(st_text, sizeof st_text);
    if (obj) { MEM32(obj + 0x3A) = ow; MEM32(obj + 0x3E) = oh; MEM32(obj + 0x42) = of; }
    uint32_t bm = slot ? MEM32(slot) : 0;
    box_bitmap = 0;
    if (!bm) return;
    uint32_t w = MEM32(bm + 4), stride = MEM32(bm + 8), h = MEM32(bm + 0xC), px = MEM32(bm + 0x20);
    if (getenv("GNOME_TRACE_PILOT")) { fprintf(stderr, "[pilot-trace] box bitmap %ux%u (obj width was %u, set %d)\n", w, h, ow, BOX_W); fflush(stderr); }
    if (!px || w < 3 || h < 3 || w > 640 || h > 64 || stride < w) return;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t a = px + y * stride + x;
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1) MEM8(a) = 132;
            else if (!MEM8(a)) MEM8(a) = 181;
        }
    box_bitmap = bm;
}

static int env_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("GNOME_PILOT_HEALTH"); on = !(e && *e == '0'); }
    return on;
}

/* GNOME_TEST_PILOT_HIT */
typedef struct { int at, part, dmg; } hit_t;
static hit_t hits[8]; static int nhits = -1;
static void test_hits(uint32_t unit, int32_t t85, DWORD on_foot_ms) {
    if (nhits < 0) {
        nhits = 0;
        const char *e = gnome_test_env("GNOME_TEST_PILOT_HIT");
        while (e && *e && nhits < 8) {
            hit_t h = {0, 1, 0};
            if (sscanf(e, "%d:%d:%d", &h.at, &h.part, &h.dmg) == 3) hits[nhits++] = h;
            e = strchr(e, ','); if (e) e++;
        }
    }
    for (int i = 0; i < nhits; i++) {
        if (hits[i].at < 0 || on_foot_ms < (DWORD)hits[i].at * 1000u) continue;
        hit_t h = hits[i]; hits[i].at = -1;
        if (h.dmg >= 0) {
            fprintf(stderr, "[pilot-test] %lu ms on foot: script_2291(%u, part %d, damage %d)\n", (unsigned long)on_foot_ms, unit, h.part, h.dmg);
            MEM32(nfp) = unit; MEM32(nfp - 4) = (uint32_t)h.part; MEM32(nfp - 8) = (uint32_t)h.dmg;
            for (int k = 3; k < 8; k++) MEM32(nfp - 4u * (uint32_t)k) = 0;
            uint32_t id = 2291; g_esp = stack_top - 0x200u;
            call(sub_1001FCFE, 1, &id);
        } else if (t85) {
            int32_t full = tget(t85, h.part, 2), now = tget(t85, h.part, 3) - h.dmg;
            if (now > full) now = full;
            fprintf(stderr, "[pilot-test] %lu ms on foot: part %d healed to %d of %d\n", (unsigned long)on_foot_ms, h.part, now, full);
            tset(t85, now, h.part, 3);
        }
        fflush(stderr);
    }
}

void gnome_pilothud_tick(void) {
    static int shown;                       /* our text is on screen */
    static int last_pct = -1, last_col = -1;
    static uint32_t last_unit, vital_unit;
    static uint32_t vital[2];               /* bit r: part row r is vital (rows < 64) */
    static DWORD last_check, foot_since;
    if (!env_on() || !RT()) return;
    int16_t state = (int16_t)MEM16(0x1013CF40u);                  /* 1 in a mission, 3 while it draws a frame */
    if (state == 3 || state == 5) return;                          /* drawing a frame / a fade within the mission (boarding) */
    if (state != 1) {                                              /* menus, pause, the mission's end */
        if (shown) { fprintf(stderr, "[pilot] render state %d: health no longer tracked\n", state); fflush(stderr); }
        shown = 0; last_pct = -1; last_unit = 0; vital_unit = 0; return;
    }
    DWORD now = timeGetTime();
    uint32_t unit = G(973);
    if (unit == last_unit && now - last_check < 100) return;
    last_check = now;
    saved_t s; save(&s); stack_top = s.esp;
    nfp = MEM32(RT() + FP_OFF) - 4u * 64u;
    for (int i = 0; i < 8; i++) MEM32(nfp - 4u * (uint32_t)i) = 0;
    MEM32(RT() + FP_OFF) = nfp;

    int on_foot = unit && !G(2367) && !G(1828) && getprop(unit, 0) < 100;
    int32_t t85 = on_foot ? getprop(unit, 85) : 0;
    {   /* GNOME_TRACE_PILOT=1: what the readout sees, whenever it changes */
        static int tr = -1; static uint32_t lu, l2367, l1828; static int32_t lcls = -2, lt85 = -2;
        if (tr < 0) { const char *e = getenv("GNOME_TRACE_PILOT"); tr = e && *e == '1'; }
        int32_t cls = unit ? getprop(unit, 0) : -1;
        if (tr && (unit != lu || G(2367) != l2367 || G(1828) != l1828 || cls != lcls || t85 != lt85)) {
            fprintf(stderr, "[pilot-trace] unit %u class %d G2367 %u G1828 %u t85 %d shown %d\n", unit, cls, G(2367), G(1828), t85, shown); fflush(stderr);
            lu = unit; l2367 = G(2367); l1828 = G(1828); lcls = cls; lt85 = t85;
        }
    }
    if (on_foot && t85) {
        if (unit != last_unit) { foot_since = now; shown = 0; }   /* a new pilot (a respawn): the game reset the HUD sprites, so draw it all again */
        test_hits(unit, t85, now - foot_since);
        int rows = tdim(t85, 0), first = rows > 1 ? 1 : 0;
        if (rows > 64) rows = 64;
        if (unit != vital_unit) {                                  /* which parts kill the pilot (table 84 column 3) */
            int32_t t84 = getprop(unit, 84);
            vital[0] = vital[1] = 0;
            for (int r = first; r < rows; r++) {
                int32_t sc = t84 && r < tdim(t84, 0) ? tget(t84, r, 3) : 0;
                if (sc != 2302 && sc != 2303) vital[r >> 5] |= 1u << (r & 31);
            }
            vital_unit = unit;
        }
        int pct = 100, weak = -1, wfull = 0, wnow = 0;
        for (int r = first; r < rows; r++) {
            if (!(vital[r >> 5] & (1u << (r & 31)))) continue;
            int32_t full = tget(t85, r, 2), left = tget(t85, r, 3);
            if (full <= 0) continue;
            if (left < 0) left = 0;
            int p = (int)((left * 100 + full - 1) / full);
            if (p > 100) p = 100;
            if (p < pct || weak < 0) { pct = p; weak = r; wfull = full; wnow = left; }
        }
        int col = pct <= 25 ? 0x9a : 0x84;
        int redo = shown && box_bitmap && MEM32(text_slot()) != box_bitmap;   /* someone re-rendered 972 */
        if (!shown || pct != last_pct || col != last_col || redo) {
            char msg[32]; _snprintf(msg, sizeof msg - 1, "HEALTH %d%%", pct); msg[sizeof msg - 1] = 0;
            uint32_t a3 = 3; g_esp = stack_top - 0x200u;
            uint32_t dest = call(sub_100227EE, 1, &a3);
            if (dest) {
                int i = 0; for (; msg[i]; i++) MEM8(dest + i) = (uint8_t)msg[i];
                MEM8(dest + i) = 0;
                boxed_text(col);
                if (!shown) {
                    int32_t mv[5] = {SPRITE, 12, HUD_X, HUD_Y, 0};
                    spritemsg(5, mv);
                    run(st_level, sizeof st_level);
                }
                int32_t show[3] = {SPRITE, 18, 1};                 /* cel 1 = text 972 */
                spritemsg(3, show);
                if (pct != last_pct || !shown) { fprintf(stderr, "[pilot] unit %u: %s (weakest vital part %d: %d of %d)\n", unit, msg, weak, wnow, wfull); fflush(stderr); }
                shown = 1; last_pct = pct; last_col = col;
            }
        }
    } else if (shown) {
        int game_owns = 0;                                         /* the new cockpit has a kind 12 gauge: 973 set 970 up */
        int32_t t93 = unit ? getprop(unit, 93) : 0;
        if (t93) { int n = tdim(t93, 0); for (int r = 0; r < n && r < 64 && !game_owns; r++) if (tget(t93, r, 0) == 12) game_owns = 1; }
        if (!game_owns) { int32_t hide[2] = {SPRITE, 8}; spritemsg(2, hide); }
        fprintf(stderr, "[pilot] unit %u is not on foot: health hidden%s\n", unit, game_owns ? " (the cockpit's target panel owns sprite 970)" : ""); fflush(stderr);
        shown = 0; last_pct = -1;
    }
    last_unit = unit;
    restore(&s);
}
