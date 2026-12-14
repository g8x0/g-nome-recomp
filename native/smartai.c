/* Smarter computer units, and computer units that look right on every copy of a network game.

   1997's AI (missions.md): a unit's update script 1723 runs script 419 (target scan, task timer) only
   when !G982 || DPPlayerIsHost(), so in a network game only the host thinks for the computer's units.
   The task step (every p18 ms: 300 attacking, 2000 on guard) aims with 2006 -> 2013 (turret yaw) and
   2014 (gun pitch) and steers with 2032-2038 (MoveInCircle/ToPursue/...). This file changes:

   1. Network sync (host). The host sends a computer unit's state (script 5960: NetDPSendUpdNDO) only when
      its heartbeat p143 runs out, every p128 = ~5 s (5939, 2042); the player's own unit is sent on change
      (NetDPDelta). Joiners never run 419 for computer units: between updates they drive them straight
      on for up to 5 s, into ridges, with frozen turrets. Now the host asks NetDPDelta (the same test
      the player's unit gets: position, heading, speed, turret p24 / gun p27) for each of its computer
      units every time 5960 visits them, at most 4 times a second per unit, and a change zeroes p143 so
      5960 sends the update at once. GNOME_AI_NETSYNC=0 turns this off (and so does GNOME_SMART_AI=0).
   2. Joiner smoothing. When an update moves a computer unit (anything between two of its update runs
      that moved it 0.3 to 30 world units in x/z), it is put back where it was and the difference is
      worked off over 200 ms, instead of jumping. Heading, speed and turret still come straight from
      the update. GNOME_AI_SMOOTH=0 turns this off (and so does GNOME_SMART_AI=0).
   3-5. Smarter computer units ("smart"): in network games every computer vehicle (on the host), in the
      campaign only the player's allies (side code p113 / 10 = the player's team when first seen in the
      mission, so dialling an enemy IFF code later does not make enemies smart). Enemy units in the
      campaign run exactly the 1997 scripts. GNOME_SMART_AI=0 everywhere, GNOME_SMART_ALLIES=0 in the
      campaign, restore 1997.
      - Aiming: the task step passes G1812, the unit's LAST FRAME ms, as the time of one acceleration
        step to turret yaw and gun pitch, once per task step (300 ms). So the turret's turn rate grew by
        accel x 0.03 s per 0.3 s and the gun pitched by rate x 0.03 s per 0.3 s: guns barely elevate (1.6
        degrees in 6 s at 7 deg/s2). Smart units get the time since their last task step instead.
      - Lead: while 2006 and 2014 aim (and measure the angle that decides firing), the target is moved
        to where it will be when a shot gets there (its velocity x distance / the unit's last shot speed,
        measured from its shots in flight, script 1734), then put back.
      - Fire gate: script 1677 fires only on Random(1, 3 - G2114) == 1, so at difficulty 0 (what a
        network game runs at) a unit that is lined up shoots on one task step in three. Smart units
        always may.
      - Terrain: after the task step steers (2037 pursue, 2032 circle), smart units probe ahead with the
        game's own solid footprint test (collide.c gnome_wall_at, FUN_1001d780) and, when the way is
        blocked, turn (SetTargetAxisAngle) to the nearest clear heading, keeping to one side for 1.5 s.
        A unit that wants to move, has moved less than 1 world unit a second for 2 s and has a wall
        right ahead backs off (reverse at a third of top speed) for 1.2 s and turns a quarter.
      - Following the player (task 2018 -> 2008 -> 2037 at the player): allies drive the player's own
        trail (a point every 4 world units the player drove: walkable, over bridges) instead of the
        straight line, as long as the player is more than 12 units away.
   GNOME_TRACE_AI=1 logs every computer vehicle twice a second and a summary every 10 s (shots fired, hits
   on the player, stuck seconds, turns around walls, updates sent, smoothed jumps). */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"

void sub_101170DE(void);   /* RENDER SetTargetAxisAngle(ctx, id, angle, axis) */
void sub_10206839(void);   /* NETGN NetDPDelta(ctx, obj, p3, p4, p5, iffProp, idProp, flagProp) */
uint32_t gnome_wall_at(int32_t x, int32_t y, int32_t z, uint32_t self);   /* collide.c */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP() MEM32(RT() + 0x35CFu)
#define CTX 0x1013CF38u
#define NETGN_CTX MEM32(0x1021E01Cu)

static int env_on(const char *name, int def) { const char *e = getenv(name); return e && *e ? atoi(e) != 0 : def; }
static int cfg_smart = -1, cfg_allies, cfg_sync, cfg_smooth, cfg_trace;
static void config(void) {
    if (cfg_smart >= 0) return;
    cfg_smart = env_on("GNOME_SMART_AI", 1); cfg_allies = env_on("GNOME_SMART_ALLIES", 1);
    cfg_sync = cfg_smart && env_on("GNOME_AI_NETSYNC", 1); cfg_smooth = cfg_smart && env_on("GNOME_AI_SMOOTH", 1);   /* GNOME_SMART_AI=0: all of it off */ cfg_trace = env_on("GNOME_TRACE_AI", 0);
}

static uint32_t object(uint32_t id) {                 /* as collide.c */
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static uint32_t prop_at(uint32_t o, uint32_t p) { return o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p; }
static int32_t prop(uint32_t o, uint32_t p) { return (int32_t)MEM32(prop_at(o, p)); }
static float *fl(uint32_t o, uint32_t off) { return (float *)ADDR(o + off); }

static uint32_t guest(void (*fn)(void), int argc, const uint32_t *argv) {
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    for (int i = argc - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = argv[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;
    fn();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}
static int net(void) { return RT() && G(982); }
static int host(void) { if (!net()) return 1; uint32_t nc = NETGN_CTX; return nc && MEM32(nc + 0x64u); }
static int in_play(void) { int16_t st = RT() ? (int16_t)MEM16(0x1013CF40u) : 0; return st >= 1 && st <= 3; }   /* 2-3: inside a frame */

/* Per unit state. */
typedef struct {
    uint32_t id; int ally;                                 /* -1 not decided yet */
    DWORD step, send, seen;                                 /* last task step, last forced send, last update run */
    uint32_t dt;                                            /* ms the current task step stands for */
    float lx, lz; int have_l; float ox, oz; DWORD blend_until;   /* joiner smoothing */
    float sx, sz; DWORD stime, back_until; int back_dir, stuck_s, backing; int32_t saved_speed;   /* stuck watch */
    int side; DWORD side_until;                             /* which way round a wall */
    float shot_speed;                                       /* world units/s, from its shots */
    int crumb;                                              /* trail index it is heading for */
} unit_t;
static unit_t units[512];
static unit_t *slot(uint32_t id) {
    unsigned k = id % 512u;
    for (int n = 0; n < 512; n++, k = (k + 1) % 512u) {
        if (units[k].id == id) return &units[k];
        if (!units[k].id) { memset(&units[k], 0, sizeof units[k]); units[k].id = id; units[k].ally = -1; return &units[k]; }
    }
    return NULL;
}
#define CRUMBS 96
static float crumb_x[CRUMBS], crumb_z[CRUMBS]; static int crumb_n;   /* the player's trail; crumb_n counts all laid */
static uint32_t mission_player;                               /* G973 the table was made for */
static void mission_check(void) {
    uint32_t me = RT() ? G(973) : 0;
    if (me != mission_player) { memset(units, 0, sizeof units); crumb_n = 0; mission_player = me; }   /* a new mission (or the player's new unit) */
}

/* The player's trail: a point every 4 world units. */
static void lay_crumb(void) {
    uint32_t o = object(G(973));
    if (!o) return;
    float x = *fl(o, 0x0C), z = *fl(o, 0x14);
    if (crumb_n) { int i = (crumb_n - 1) % CRUMBS; float dx = x - crumb_x[i], dz = z - crumb_z[i]; if (dx * dx + dz * dz < 16.0f) return;
                   if (dx * dx + dz * dz > 900.0f) crumb_n = 0; }   /* a jump (respawn, new mission): start again */
    crumb_x[crumb_n % CRUMBS] = x; crumb_z[crumb_n % CRUMBS] = z; crumb_n++;
}

static int smart(uint32_t id, uint32_t o, unit_t **pu) {
    config();
    *pu = NULL;
    if (!cfg_smart || !o || !RT() || id == G(973)) return 0;
    int32_t cls = prop(o, 0);
    if (cls < 100 || cls >= 200 || prop(o, 77) >= 0) return 0;          /* computer-driven vehicles only */
    unit_t *u = slot(id);
    if (!u) return 0;
    *pu = u;
    if (net()) return host();
    if (!cfg_allies) return 0;
    if (u->ally < 0) {
        uint32_t p = object(G(973));
        if (!p) return 0;
        u->ally = prop(o, 113) / 10 == prop(p, 113) / 10;               /* team * 10 + n (407/409) */
    }
    return u->ally;
}

/* ---- trace counters ---- */
static unsigned n_timed, n_hit_any, n_fired, n_hits, n_stuck, n_avoid, n_send, n_blend, n_back, n_crumb;
static void trace_tick(void) {
    static DWORD next_sum, next_pos;
    if (!cfg_trace || !in_play()) return;
    DWORD now = timeGetTime();
    if ((int32_t)(now - next_pos) >= 0) {
        next_pos = now + 500;
        uint32_t list = G(1816), arr = list && list < 0x10000u ? MEM32(0x1014026Cu + 4u * list) : 0, len = arr ? MEM32(arr) : 0;
        uint32_t me = G(973), po = object(me);
        if (po) fprintf(stderr, "[ai] t=%lu player %u at %.1f %.1f\n", (unsigned long)now, me, *fl(po, 0x0C), *fl(po, 0x14));
        for (uint32_t i = 0; len < 1000u && i < len; i++) {
            uint32_t id = MEM32(arr + 4u + 4u * i), o = object(id);
            if (!o || id == me || prop(o, 0) < 100 || prop(o, 0) >= 200 || prop(o, 77) >= 0) continue;
            unit_t *u; int s = smart(id, o, &u);
            fprintf(stderr, "[ai] t=%lu unit %u%s at %.1f %.1f speed %d/%d aim %d face %d range %d turret %d gun %d task %d\n", (unsigned long)now, id, s ? " smart" : "",
                    *fl(o, 0x0C), *fl(o, 0x14), prop(o, 34), prop(o, 12), prop(o, 105), prop(o, 107), prop(o, 108), prop(o, 24), prop(o, 27),
                    prop(o, 60) >= 0 ? prop(o, 60) : -1);
        }
        fflush(stderr);
    }
    if ((int32_t)(now - next_sum) >= 0) {
        if (next_sum) fprintf(stderr, "[ai-sum] 10s: fired %u, hits %u, on player %u, stuck unit-seconds %u, wall turns %u, back-offs %u, trail steers %u, AI updates: timed %u + on change %u, smoothed %u\n",
                              n_fired, n_hit_any, n_hits, n_stuck, n_avoid, n_back, n_crumb, n_timed, n_send, n_blend);
        fflush(stderr);
        n_timed = n_fired = n_hit_any = n_hits = n_stuck = n_avoid = n_send = n_blend = n_back = n_crumb = 0;
        next_sum = now + 10000;
    }
}

/* ---- terrain ---- */
static int blocked(uint32_t id, float x, float z, float dx, float dz, float look, float rad) {
    const float d[3] = { rad + 1.0f, look * 0.55f, look };
    for (int i = 0; i < 3; i++) {
        float px = x + dx * d[i], pz = z + dz * d[i];
        if (gnome_wall_at((int32_t)lrintf(px * 100), -1, (int32_t)lrintf(pz * 100), id)) return 1;
        if (i && (gnome_wall_at((int32_t)lrintf((px - dz * rad) * 100), -1, (int32_t)lrintf((pz + dx * rad) * 100), id) ||
                  gnome_wall_at((int32_t)lrintf((px + dz * rad) * 100), -1, (int32_t)lrintf((pz - dx * rad) * 100), id))) return 1;
    }
    return 0;
}
static void turn_to(uint32_t id, uint32_t o, float dx, float dz) {   /* relative yaw, + towards the right vector */
    float ax = *fl(o, 0x30), az = *fl(o, 0x38), rx = *fl(o, 0x3C), rz = *fl(o, 0x44);
    float la = sqrtf(ax * ax + az * az); if (la < 1e-4f) return;
    float c = (ax * dx + az * dz) / la; if (c > 1) c = 1; if (c < -1) c = -1;
    float a = acosf(c) * 57.29578f; if (rx * dx + rz * dz < 0) a = -a;
    uint32_t args[4] = { CTX, id, (uint32_t)(int32_t)lrintf(a * 100), 2 };
    guest(sub_101170DE, 4, args);
}
/* Steer for (dx, dz) (unit vector), round walls. Returns 1 when it set a heading. */
static int steer(uint32_t id, uint32_t o, unit_t *u, float dx, float dz, int force) {
    float x = *fl(o, 0x0C), z = *fl(o, 0x14), rad = *fl(o, 0x58);
    float vx = *fl(o, 0x18), vz = *fl(o, 0x20), spd = sqrtf(vx * vx + vz * vz);
    if (rad < 1) rad = 1; if (rad > 6) rad = 6;
    float look = spd * 1.5f; if (look < 7) look = 7; if (look > 20) look = 20;
    if (!blocked(id, x, z, dx, dz, look, rad)) { if (force) turn_to(id, o, dx, dz); return force; }
    DWORD now = timeGetTime();
    int first = (int32_t)(now - u->side_until) < 0 ? u->side : 1;
    for (int k = 1; k <= 10; k++) for (int s = 0; s < 2; s++) {
        int side = s ? -first : first;
        float a = side * k * 0.2618f, cx = dx * cosf(a) - dz * sinf(a), cz = dx * sinf(a) + dz * cosf(a);
        if (blocked(id, x, z, cx, cz, look, rad)) continue;
        u->side = side; u->side_until = now + 1500; n_avoid++;
        turn_to(id, o, cx, cz);
        return 1;
    }
    return 0;
}
/* The trail point a follower should drive for: from the crumb nearest it, as far along as is in reach. */
static int trail(uint32_t id, uint32_t o, unit_t *u, float *dx, float *dz) {
    int have = crumb_n < CRUMBS ? crumb_n : CRUMBS, first = crumb_n - have;
    if (have < 3) return 0;
    float x = *fl(o, 0x0C), z = *fl(o, 0x14), best = 1e9f; int bi = -1;
    for (int i = first; i < crumb_n; i++) {
        float ddx = crumb_x[i % CRUMBS] - x, ddz = crumb_z[i % CRUMBS] - z, d = ddx * ddx + ddz * ddz;
        if (d < best) { best = d; bi = i; }
    }
    if (bi < 0 || best > 400.0f) return 0;                          /* more than 20 units off the trail: straight line */
    if (u->crumb > bi && u->crumb < crumb_n && u->crumb - bi < 8) bi = u->crumb;   /* never go back along it */
    int ti = bi + 2 < crumb_n ? bi + 2 : crumb_n - 1;               /* 8 units ahead along the trail */
    u->crumb = bi;
    float tx = crumb_x[ti % CRUMBS] - x, tz = crumb_z[ti % CRUMBS] - z, l = sqrtf(tx * tx + tz * tz);
    if (l < 0.5f) return 0;
    *dx = tx / l; *dz = tz / l;
    return 1;
}

/* ---- update runs (1723) ---- */
static void update_enter(uint32_t id, uint32_t ms) {
    uint32_t o = object(id);
    if (!o || prop(o, 0) < 100 || prop(o, 0) >= 200 || prop(o, 77) >= 0) return;
    DWORD now = timeGetTime();
    if (net() && !host()) {                                         /* a joiner: smooth the host's corrections */
        unit_t *u = slot(id);
        if (!u || !cfg_smooth) return;
        float x = *fl(o, 0x0C), z = *fl(o, 0x14), tx, tz;           /* x, z hold what is shown; true = shown - (ox, oz) */
        float jx = u->lx - x, jz = u->lz - z, j2 = jx * jx + jz * jz;
        if (u->have_l && now - u->seen < 500 && j2 > 0.09f) {       /* moved since its last run: an update from the host */
            tx = x; tz = z;
            if (j2 < 900.0f) { u->ox = jx; u->oz = jz; u->blend_until = now + 200; n_blend++; } else u->ox = u->oz = 0;
        } else { tx = x - u->ox; tz = z - u->oz; }
        if (u->ox == 0 && u->oz == 0) return;
        int32_t left = (int32_t)(u->blend_until - now);
        float k = left <= (int32_t)ms ? 1.0f : (float)ms / (float)left;
        if (k >= 1.0f) u->ox = u->oz = 0; else { u->ox -= u->ox * k; u->oz -= u->oz * k; }
        float sx = tx + u->ox, sz = tz + u->oz;
        *fl(o, 0x0C) = sx; *fl(o, 0x14) = sz; *fl(o, 0x24) = sx; *fl(o, 0x2C) = sz;
        return;
    }
    unit_t *u;
    if (!smart(id, o, &u)) return;
    if (u->backing) {                                               /* backing off a wall: reverse at a third of top speed */
        if ((int32_t)(now - u->back_until) < 0) MEM32(prop_at(o, 12)) = (uint32_t)(-(prop(o, 35) / 3));
        else { MEM32(prop_at(o, 12)) = (uint32_t)u->saved_speed; u->backing = 0; }   /* the speed the task step asked for */
    }
}
static void update_leave(uint32_t id) {
    uint32_t o = object(id);
    if (!o || prop(o, 0) < 100 || prop(o, 0) >= 200 || prop(o, 77) >= 0) return;
    DWORD now = timeGetTime();
    unit_t *u = slot(id);
    if (!u) return;
    u->lx = *fl(o, 0x0C); u->lz = *fl(o, 0x14); u->have_l = 1; u->seen = now;
    if (net() && !host()) return;
    /* Stuck watch (all computer vehicles, for the trace; only smart ones are helped). */
    if (!u->stime) { u->stime = now; u->sx = u->lx; u->sz = u->lz; return; }
    if (now - u->stime < 1000) return;
    float mx = u->lx - u->sx, mz = u->lz - u->sz;
    int wants = prop(o, 12) > 0, moved = mx * mx + mz * mz >= 1.0f;
    u->stime = now; u->sx = u->lx; u->sz = u->lz;
    if (!wants || moved || u->backing) { u->stuck_s = 0; return; }
    n_stuck++;
    unit_t *su;
    if (!smart(id, o, &su)) return;
    float ax = *fl(o, 0x30), az = *fl(o, 0x38), al = sqrtf(ax * ax + az * az), rad = *fl(o, 0x58);
    if (al < 1e-3f) return;
    ax /= al; az /= al; if (rad < 1) rad = 1; if (rad > 6) rad = 6;
    if (!blocked(id, u->lx, u->lz, ax, az, rad + 3.0f, rad) || ++u->stuck_s < 2) return;   /* two seconds against a wall */
    u->stuck_s = 0; u->backing = 1; u->saved_speed = prop(o, 12); u->back_until = now + 1200; n_back++;
    float s = u->side ? (float)u->side : 1.0f;
    turn_to(id, o, -az * s, ax * s);                               /* a quarter turn, the side it was going round */
    if (cfg_trace) { fprintf(stderr, "[ai] unit %u stuck at %.1f %.1f: backing off\n", id, u->lx, u->lz); fflush(stderr); }
}

/* ---- lead: move the target while the unit aims ---- */
typedef struct { uint32_t o; float x, y, z; } moved_t;
static moved_t lead_stack[8]; static int lead_n;
static int lead(uint32_t unit, uint32_t o, unit_t *u, uint32_t target) {
    uint32_t t = object(target);
    if (!t || lead_n >= 8) return 0;
    float vx = *fl(t, 0x18), vy = *fl(t, 0x1C), vz = *fl(t, 0x20);
    if (vx * vx + vz * vz < 0.25f) return 0;
    float s = u->shot_speed > 5 ? u->shot_speed : 60.0f;
    float dx = *fl(t, 0x0C) - *fl(o, 0x0C), dz = *fl(t, 0x14) - *fl(o, 0x14), d = sqrtf(dx * dx + dz * dz);
    float tt = d / s;
    for (int i = 0; i < 2; i++) { float ex = dx + vx * tt, ez = dz + vz * tt; tt = sqrtf(ex * ex + ez * ez) / s; }
    if (tt > 3.0f) tt = 3.0f;
    moved_t *m = &lead_stack[lead_n++];
    m->o = t; m->x = *fl(t, 0x0C); m->y = *fl(t, 0x10); m->z = *fl(t, 0x14);
    *fl(t, 0x0C) = m->x + vx * tt; *fl(t, 0x10) = m->y + vy * tt * 0.0f; *fl(t, 0x14) = m->z + vz * tt;
    (void)unit;
    return 1;
}
static void unlead(void) { moved_t *m = &lead_stack[--lead_n]; *fl(m->o, 0x0C) = m->x; *fl(m->o, 0x10) = m->y; *fl(m->o, 0x14) = m->z; }

/* ---- the hooks: around every script run (timertrace.c gnome_exec_script) ---- */
typedef struct { int kind; uint32_t a, b, c, d; } token_t;
static token_t tokens[64]; static int ntok;
int gnome_smartai_enter(uint32_t id) {
    config();
    if (ntok >= 64) ntok = 0;                                       /* a script that never came back */
    token_t *t = &tokens[ntok]; t->kind = 0;
    if (!RT()) return -1;
    if (cfg_trace) { static int told; if (!told++) { fprintf(stderr, "[ai] script hook live (first script %u)\n", id); fflush(stderr); } }
    if (id == 1723 || id == 5960 || id == 2006 || id == 2014 || (id >= 2032 && id <= 2038) || id == 1677 || id == 1734 || id == 1709 || id == 1678) mission_check();
    uint32_t fp = FP(), L0 = MEM32(fp), L1 = MEM32(fp - 4);
    unit_t *u; uint32_t o;
    switch (id) {
    case 1723:
        { static DWORD crumb_t; DWORD now = timeGetTime(); if (now - crumb_t >= 50) { crumb_t = now; lay_crumb(); trace_tick(); } }
        update_enter(L0, L1); t->kind = 1; t->a = L0; break;
    case 5960:                                                      /* (1) send computer units on change */
        if (cfg_trace && net() && host() && L0 != G(973) && (o = object(L0)) && prop(o, 77) < 0 && prop(o, 0) < 300 && prop(o, 143) <= 0) n_timed++;   /* the game's own 5 s send */
        if (!cfg_sync || !net() || !host() || L0 == G(973) || !(o = object(L0)) || prop(o, 77) >= 0 || prop(o, 0) >= 300 || prop(o, 143) <= 0) break;
        if (!(u = slot(L0)) || timeGetTime() - u->send < 250) break;
        { uint32_t nc = NETGN_CTX; if (!nc) break;
          uint32_t args[8] = { nc, L0, 12, 24, 27, 113, 11, 77 };
          if (guest(sub_10206839, 8, args)) { MEM32(prop_at(o, 143)) = 0; u->send = timeGetTime(); n_send++; } }
        break;
    case 2006: case 2014:                                           /* (4) aim: dt of the task step, lead */
        if (!smart(L0, o = object(L0), &u)) break;
        if (id == 2006) { DWORD now = timeGetTime(); uint32_t dt = u->step ? now - u->step : 300; u->step = now; u->dt = dt < 30 ? 30 : dt > 500 ? 500 : dt; }
        t->kind = 2; t->a = G(1812); G(1812) = u->dt ? u->dt : 300;
        t->b = lead(L0, o, u, L1);
        break;
    case 2032: case 2033: case 2034: case 2035: case 2036: case 2037: case 2038:
        if (!smart(L0, o = object(L0), &u)) break;
        t->kind = 3; t->a = G(1812); G(1812) = u->dt ? u->dt : 300; t->b = L0; t->c = L1; t->d = id;
        break;
    case 1677:                                                      /* fire gate: always may */
        if (!smart(L0, object(L0), &u)) break;
        t->kind = 4; t->a = G(2114); G(2114) = 2;
        break;
    case 1678: if ((o = object(L0)) && prop(o, 77) < 0) n_fired++; break;   /* a computer unit fires */
    case 1734:                                                      /* a shot in flight: its owner's shot speed */
        if ((o = object(L0)) && (u = NULL, 1)) {
            uint32_t owner = (uint32_t)prop(o, 42), oo = object(owner);
            if (oo && prop(oo, 77) < 0 && (u = slot(owner))) { float vx = *fl(o, 0x18), vy = *fl(o, 0x1C), vz = *fl(o, 0x20); float s = sqrtf(vx * vx + vy * vy + vz * vz); if (s > 5) u->shot_speed = s; }
        }
        break;
    case 1709:                                                      /* damage (target, part, shot) */
        { uint32_t so = object(MEM32(fp - 8)), owner = so ? (uint32_t)prop(so, 42) : 0, oo = object(owner), to = object(L0);
          if (oo && prop(oo, 77) < 0) { n_hit_any++; if (L0 == G(973)) n_hits++;
            if (cfg_trace) { fprintf(stderr, "[ai] hit: unit %u hit %u (class %d, player %d)\n", owner, L0, to ? prop(to, 0) : -1, to ? prop(to, 77) : 0); fflush(stderr); } } }
        break;
    }
    return t->kind ? ntok++ : -1;
}
void gnome_smartai_leave(uint32_t id, int tok) {
    if (tok < 0) return;
    token_t *t = &tokens[tok]; ntok = tok;
    if (!RT()) return;
    switch (t->kind) {
    case 1: update_leave(t->a); break;
    case 2: G(1812) = t->a; if (t->b) unlead(); break;
    case 3: {                                                       /* after the task step steered: walls, the trail */
        G(1812) = t->a;
        uint32_t unit = t->b, target = t->c, o = object(unit), to = object(target); unit_t *u;
        if (!smart(unit, o, &u) || !u || prop(o, 12) <= 0) break;
        float x = *fl(o, 0x0C), z = *fl(o, 0x14), dx, dz;
        if (t->d == 2037 && to) {
            dx = *fl(to, 0x0C) - x; dz = *fl(to, 0x14) - z;
            float l = sqrtf(dx * dx + dz * dz); if (l < 0.5f) break;
            dx /= l; dz /= l;
            float tx, tz;
            if (!net() && target == G(973) && l > 12.0f && trail(unit, o, u, &tx, &tz)) { n_crumb++; steer(unit, o, u, tx, tz, 1); break; }
            steer(unit, o, u, dx, dz, 0);
        } else if (t->d == 2032) {
            dx = *fl(o, 0x30); dz = *fl(o, 0x38);
            float l = sqrtf(dx * dx + dz * dz); if (l < 1e-3f) break;
            steer(unit, o, u, dx / l, dz / l, 0);
        }
        break; }
    case 4: G(2114) = t->a; break;
    }
}
