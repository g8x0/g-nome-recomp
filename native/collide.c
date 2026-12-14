/* Units inside walls.

   RENDER.R32 has no collision of its own: a unit's update script (1723 -> 1728) moves it, then asks
   Process_Sector_Collisions (script 437) for the solid footprint hotspot it is in (ridges, buildings: kind 9
   from script 439, and the other kinds script 2231 hands to DeflectHotspot) and slides it back out
   (DeflectHotspot, FUN_1001e608). That only works for a unit that walked in: a unit that is *put* inside one
   has no edge crossing, and the fallback (FUN_1001e95e) only looks 8 units along its last step and 1 unit
   across, and skips footprint edges that lie on the 12-unit grid. A ridge piece's edges all do, so a unit put
   inside one is put back where it is, every tick, for good (measured 2026-12-14, mission 1-4: the pilot moves
   at speed 71 and stays at the same spot).

   The eject flight puts the pilot there. Script 2199 moves the pilot with SetPosition, +6 x and +6 z per run
   whatever way the vehicle faces (measured +2.7 x / +3.4 z world units over a 30 ms flight), and lands it with SetPosition(x, 0,
   z): nothing tests a wall. Ejecting in mission 1-4's canyon at the original 30 ms landed the pilot 2.5 units
   inside ridge 9711's footprint (box x 59.8..72.2, z -47.3..-36.7), stuck for good; before gn_tick_hold, 15/7
   ms flew it 2-4x as far.

   Two fixes, both with the game's own inside test (FUN_1001d780 = 0x1011D780, the even-odd footprint test
   ObjectPositionCollision and CheckPositionCollision use; CheckPositionCollision itself only takes types 1
   and 8, ridges are type 2) and SetPosition (0x10116C76):
   - gnome_collide_flight (after every 2199 run): a pilot whose new spot is inside a solid footprint below its
     height (or on landing, at any height) goes back to the last spot of its flight that was clear, so it
     stops at the wall, drops and lands outside. Clear flights are not touched.
     It runs for every pilot flying, on every copy of a network game (each copy runs 2241 -> 2196 for an eject,
     the remote ones through NetDPSendEject -> script 5977), and all copies get the same answer.
   - gnome_collide_tick (service): a unit that has been inside a solid footprint for a second (the game's
     slide-out had its chance) goes to the nearest clear spot: the player's own unit, and the computer's units
     and empty vehicles (in a network game, on the host only). GNOME_UNSTICK=0 turns both off (=2: only the
     second, for tests).
   Both log [collide] lines. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"
#include "recomp_trace.h"

void sub_1011D780(void);   /* RENDER footprint test (vertices, count, float xyz *point): nonzero = inside */
void sub_10116C76(void);   /* RENDER SetPosition(ctx, id, x, y, z) */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define CTX 0x1013CF38u
#define HS_BASE MEM32(0x10137BF8u)          /* AllocHotspots table, 0x44-byte records */
#define HS_COUNT MEM32(0x10137BFCu)

static int enabled(void) {                         /* 0 off, 1 both, 2 only gnome_collide_tick (tests) */
    static int on = -1;
    if (on < 0) { const char *e = getenv("GNOME_UNSTICK"); on = e && *e ? atoi(e) : 1; }
    return on;
}

/* Call a RENDER function (cdecl) from the host, keeping the guest registers. An argument of SCRATCH is
   replaced by a pointer to 16 bytes on the guest stack holding *scratch (a float x, y, z point). */
#define SCRATCH 0xFFFFFFFFu
static uint32_t guest(void (*fn)(void), int argc, const uint32_t *argv, const float *scratch) {
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 16; uint32_t buf = g_esp;
    if (scratch) for (int i = 0; i < 3; i++) *(float *)ADDR(buf + 4u * i) = scratch[i];
    for (int i = argc - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = argv[i] == SCRATCH ? buf : argv[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;                                    /* return address: the callee's ret pops it */
    fn();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}

/* RENDER object by id, as GetProperty/SetPosition find it: RtGetResource(MEM32(ctx+0x4A8), id), read
   without calling it (it sets RTLIB32's current list). */
static uint32_t object(uint32_t id) {
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static int32_t prop(uint32_t o, uint32_t p) { return (int32_t)MEM32(o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p); }
static int32_t coord(uint32_t o, uint32_t off) { return (int32_t)lrintf(*(float *)ADDR(o + off) * 100.0f); }   /* script units */

/* The solid footprint hotspots: enabled, a footprint (not round), and a kind script 2231 slides units off
   (7 gates via 2234; 1, 2, 4, 5, 6, 9, 10, 13, 14, 16 via 2233; 11 when its owner's property 42 is 1).
   Like Process_Sector_Collisions: no triggers (class 500 and up), no wrecks (below 240 with property 133). */
static int solid(uint32_t e, uint32_t self) {
    if (!(MEM32(e + 0x14u) & 1u) || MEM32(e + 0x18u) == 0x10u || MEM32(e + 0x18u) == 8u || !MEM32(e + 0x2Cu) || !MEM32(e + 0x34u)) return 0;
    uint32_t kind = MEM32(e + 0x24u), owner = MEM32(e + 0x20u), o = object(owner);
    if (owner == self) return 0;
    if (o) {
        int32_t cls = prop(o, 0);
        if (cls >= 500 || (cls < 240 && prop(o, 133))) return 0;
        if (kind == 11) return prop(o, 42) == 1;
    }
    switch (kind) { case 1: case 2: case 4: case 5: case 6: case 7: case 9: case 10: case 13: case 14: case 16: return 1; }
    return 0;
}

/* The first solid footprint hotspot (1-based) that (x, z) is in, at height y (ObjectPositionCollision's height
   test: 0 <= y <= height, any y when height is 0; y < 0 tests any height). 0 when clear. Type 8 (stay inside)
   is not a wall. */
static uint32_t wall_at(int32_t x, int32_t y, int32_t z, uint32_t self) {
    uint32_t base = HS_BASE, n = HS_COUNT;
    if (!base || n > 4096u) return 0;
    for (uint32_t i = 1; i <= n; i++) {
        uint32_t e = base + 0x44u * (i - 1);
        if (!solid(e, self)) continue;
        uint32_t v = MEM32(e + 0x2Cu), vc = MEM32(e + 0x34u);  /* bounding box first: one guest call per near footprint */
        if (vc > 256u) continue;
        float fx = x / 100.0f, fz = z / 100.0f, x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (uint32_t k = 0; k < vc; k++) {
            float vx = *(float *)ADDR(v + 12u * k), vz = *(float *)ADDR(v + 12u * k + 8u);
            if (vx < x0) x0 = vx; if (vx > x1) x1 = vx; if (vz < z0) z0 = vz; if (vz > z1) z1 = vz;
        }
        if (fx < x0 || fx > x1 || fz < z0 || fz > z1) continue;
        if (y >= 0) { float h = *(float *)ADDR(e + 0x10u) * 100.0f; if (h > 0 && (float)y > h) continue; }
        float pt[3] = { x / 100.0f, 0.0f, z / 100.0f };
        uint32_t a[3] = { MEM32(e + 0x2Cu), MEM32(e + 0x34u), SCRATCH };
        if (guest(sub_1011D780, 3, a, pt)) return i;
    }
    return 0;
}
/* For smartai.c: the same test, for probing ahead. */
uint32_t gnome_wall_at(int32_t x, int32_t y, int32_t z, uint32_t self) { return wall_at(x, y, z, self); }
/* Clear for a unit of radius r: the centre and four points r away. */
static int clear(int32_t x, int32_t z, int32_t r, uint32_t self) {
    return !wall_at(x, 0, z, self) && !wall_at(x + r, 0, z, self) && !wall_at(x - r, 0, z, self) && !wall_at(x, 0, z + r, self) && !wall_at(x, 0, z - r, self);
}
static void put(uint32_t id, int32_t x, int32_t y, int32_t z) {
    uint32_t a[5] = { CTX, id, (uint32_t)x, (uint32_t)y, (uint32_t)z };
    guest(sub_10116C76, 5, a, NULL);
}

/* Eject flight (script 2199), called by main.c's RtRunMsg hook around each run of it. */
static struct { uint32_t id; int32_t x, z; int ok, told; DWORD seen; } flight[8];
static int slot(uint32_t id, int make) {
    DWORD now = timeGetTime(); int old = 0;
    for (int i = 0; i < 8; i++) {
        if (flight[i].id == id && now - flight[i].seen < 1000) return i;
        if (flight[i].seen < flight[old].seen || !flight[i].id) old = i;
    }
    if (!make) return -1;
    flight[old].id = id; flight[old].ok = flight[old].told = 0; flight[old].seen = now;
    return old;
}
void gnome_collide_flight(uint32_t id, int after) {
    if (enabled() != 1) return;
    uint32_t o = object(id);
    if (!o) return;
    int32_t x = coord(o, 0x0C), y = coord(o, 0x10), z = coord(o, 0x14), r = coord(o, 0x58) + 2;
    int s = slot(id, !after);
    if (s < 0) return;
    flight[s].seen = timeGetTime();
    if (!after) {                                   /* before a run: the start of a flight is its first clear spot */
        if (!flight[s].ok && clear(x, z, r, id)) { flight[s].x = x; flight[s].z = z; flight[s].ok = 1; }
        return;
    }
    int landed = MEM32(o + 0xF0u) != 2199u;       /* the run that lands puts the unit's own update script back */
    uint32_t w = wall_at(x, landed ? 0 : y, z, id);
    if (!w) {                                      /* above a low ridge it flies on; only spots clear on the ground count */
        if (clear(x, z, r, id)) { flight[s].x = x; flight[s].z = z; flight[s].ok = 1; }
        return;
    }
    if (!flight[s].ok) return;                    /* never clear since take-off: gnome_collide_tick frees it */
    if (!flight[s].told++) {                      /* once a flight: it is held at the wall every run after */
        fprintf(stderr, "[collide] eject: unit %u at (%d, %d, %d) is inside hotspot %u%s: held at (%d, %d)\n",
                id, x, y, z, w, landed ? " on landing" : "", flight[s].x, flight[s].z);
        fflush(stderr);
    }
    put(id, flight[s].x, landed ? 0 : y, flight[s].z);
}

/* Units stuck inside a wall for a second: move them to the nearest clear spot. Checked: the player's own unit
   (G973), and the units nobody plays (property 77 -1 = computer, 0 = an empty vehicle) from the scripts' unit
   list G1816 (ListCreate(150) in script 7014; RENDER list n = MEM32(0x1014026C + 4n): length, then elements),
   but in a network game only on the host, which runs the computer's units (script 1723: script_419 only
   when !G982 || DPPlayerIsHost(), NETGN 0x102037C2 = MEM32(MEM32(0x1021E01C) + 0x64)), so the new position
   goes out with its normal updates. Other players' units (property 77 > 0) are never moved here: their own
   copy frees them. Four units per 100 ms. */
static struct { uint32_t id; int32_t fx, fz; int have_free; DWORD since; } stuck[160];
static void unstick(uint32_t id, DWORD now) {
    uint32_t o = object(id);
    if (!o) return;
    int k = (int)(id % 160u), n = 0;
    while (stuck[k].id && stuck[k].id != id && n++ < 160) k = (k + 1) % 160;
    if (n >= 160) return;
    if (stuck[k].id != id) { stuck[k].id = id; stuck[k].have_free = 0; stuck[k].since = 0; }
    int32_t cls = prop(o, 0);
    if (cls >= 200 || MEM32(o + 0xF0u) == 2199u) { stuck[k].since = 0; return; }   /* 200+ never collide; 2199 is gnome_collide_flight's */
    int32_t x = coord(o, 0x0C), y = coord(o, 0x10), z = coord(o, 0x14);
    uint32_t w = wall_at(x, y, z, id);
    if (!w) { stuck[k].since = 0; if (!wall_at(x, 0, z, id)) { stuck[k].fx = x; stuck[k].fz = z; stuck[k].have_free = 1; } return; }
    if (!stuck[k].since) { stuck[k].since = now; return; }
    if (now - stuck[k].since < 1000) return;
    stuck[k].since = 0;
    int32_t r = coord(o, 0x58) + 2, tx = x, tz = z, found = 0;
    if (stuck[k].have_free && abs(stuck[k].fx - x) + abs(stuck[k].fz - z) <= 1500 && clear(stuck[k].fx, stuck[k].fz, r, id)) { tx = stuck[k].fx; tz = stuck[k].fz; found = 1; }
    for (int32_t d = 25; !found && d <= 3000; d += 25)       /* rings of 16 directions, nearest first */
        for (int j = 0; j < 16 && !found; j++) {
            int32_t cx = x + (int32_t)lrint(d * cos(j * 0.39269908)), cz = z + (int32_t)lrint(d * sin(j * 0.39269908));
            if (clear(cx, cz, r, id)) { tx = cx; tz = cz; found = 1; }
        }
    fprintf(stderr, "[collide] unit %u (class %d, player %d) inside hotspot %u at (%d, %d, %d) for 1 s: %s (%d, %d)\n",
            id, cls, prop(o, 77), w, x, y, z, found ? "moved to" : "no clear spot within 30 units of", tx, tz);
    fflush(stderr);
    if (found) put(id, tx, y, tz);
}
void gnome_collide_tick(void) {
    static DWORD last; static uint32_t next;
    if (!enabled() || !RT() || (int16_t)MEM16(0x1013CF40u) != 1) return;
    DWORD now = timeGetTime();
    if (now - last < 100) return;
    last = now;
    uint32_t me = G(973);
    unstick(me, now);
    if (G(982)) { uint32_t nc = MEM32(0x1021E01Cu); if (!nc || !MEM32(nc + 0x64u)) return; }   /* a network game's computer units are the host's */
    uint32_t list = G(1816), arr = list && list < 0x10000u ? MEM32(0x1014026Cu + 4u * list) : 0;
    uint32_t len = arr ? MEM32(arr) : 0;
    if (!len || len > 1000u) return;
    for (int done = 0, tries = 0; done < 4 && tries < (int)len; tries++) {
        if (next >= len) next = 0;
        uint32_t id = MEM32(arr + 4u + 4u * next++), o = id && id != me ? object(id) : 0;
        if (!o) continue;
        int32_t owner = prop(o, 77);
        if (owner > 0) continue;                          /* a player's unit */
        unstick(id, now); done++;
    }
}
