#include "env.h"
/* Photo mode (F7) and spectator camera (F8). GNOME_FREECAM=0 turns both off.

   How the game drives its camera: every rendered mission frame RENDER.R32 0x10106198 puts the main camera
   (ctx 0x1013CF38 +0x20 = MEM32(0x1013CF58)) on the view object's clump: RwTransformCamera(camera, clump LTM
   moved by an eye offset, REPLACE), then RwPanCamera / RwTiltCamera by ctx +0xB0 / +0xAC; 0x10105BD1 then
   scrolls the sky backdrop from the camera's look-at (battlefield.md: 1328-pixel panorama, horizon at
   at.y * 2.25 * h/2 + h/2), and the scene is drawn between RwBeginCameraUpdate and RwEndCameraUpdate into
   the 8-bit screen bitmap MEM32(0x1013D3D8), through a 640x480 raster whose pixel pointer starts at the
   windshield (or visor) and a viewport the size of it (576x270 on foot). The cockpit, HUD and helmet are
   sprites composed over that bitmap. Both renderers take the same path: Original draws the polygons in
   software, Hardware 3D (rw_gpu_live.c) takes RenderWare's projected polygons to the GPU and keys the
   composed 2D frame over them.

   Free camera: 0x10106198's call sites are patched (tools/patch_lift.py) to gnome_view_camera, which runs
   it and then writes this file's camera into the camera's matrix (RwMatrix at camera+4: row 0 = -LookRight,
   row 1 up, row 2 look-at, row 3 position; +0x214 version, +0xF1 dirty, as RwTransformCamera does). The game
   puts its own camera back every frame, so nothing needs restoring and nothing but the picture changes
   (ctx +0x94, the camera position 0x10106198 stores, is moved too: the frame sorts objects back to front
   by their distance from it, 0x10106446 / 0x10106A8D; left stale, objects vanished as the camera flew
   away, 209 draws a frame down to 0):
   camera, viewport and backdrop are only read by drawing (no script reads them), and nothing of it goes on
   the network.

   No HUD, whole screen: around the main camera's begin/end (graphics.c) the raster pointer is moved to the
   bitmap's origin, the viewport set to 640x480 (RwSetCameraViewport, so RenderWare rebuilds its own
   state), the view window made 4:3 with the game's horizontal field of view (times the zoom), and the game's
   own backdrop code 0x10105BD1 run for a full-screen view rect. After the end the bitmap is copied out as
   the picture and the game's bitmap, raster, viewport, view window and backdrop are put back, so the game's
   own 2D composition never sees any of it. Original renderer: graphics.c presents that picture instead of
   the composed frame. Hardware 3D: the 2D layer is keyed out completely, leaving the GPU's world.

   Photo mode (F7, any mission): in single player the world stops: RENDER's per-object update 0x10128FB2
   (movement and update scripts, called once per object per frame from 0x101299D0 / 0x10129C01, patched to
   gnome_object_update) is skipped, and the script timers and delayed runs are paused with the game's own
   TimersPause (RTLIB32 0x10021E7B, builtin 0x8D; the same call the PAUSE screen makes). Each object's
   last-update time keeps moving (its caller sets it), so nothing jumps on release. In a network game
   nothing stops: only this copy's camera moves. Mouse looks, W/A/S/D move, Q/E down/up, Shift x4, Ctrl x1/4,
   Z/X zoom, F5 saves a PNG (see below), F7 or Esc leaves. The camera stays above the ground and slides
   along ridges and buildings instead of flying into them.

   Spectator (F8, network games): the same camera, plus following players: Space the next player's unit,
   Backspace back to the free camera, Tab hides/shows the big scoreboard (killfeed.c's table, read twice a
   second through gnome_spectate_board). Following orbits with the mouse, W/S closer/further; walls pull
   the camera in, and a unit backed against one is watched from above ("keeping the camera out"). The player's
   own unit stays where it is (it gets no input while watching); nothing is sent that a player would not send.

   While either mode is on, the game gets no keyboard or mouse (DispatchMessageA and GetKeyState /
   GetAsyncKeyState answers, probe_input.c) and MechWarrior-style controls step aside (mouselook.c forwards
   the raw mouse here). F7/F8 never reach the game. Any change of render state (menu, pause, loading, end of
   the mission) leaves the mode.

   Screenshots (F5): a PNG named "G-Nome <date> <time>.png" in Pictures\G-Nome (GNOME_SHOT_DIR overrides;
   test runs use <user data>\Screenshots). Hardware 3D: the GPU's back buffer at the window's size through
   gpu3d_shot (a BMP, converted to PNG by WIC on a worker thread, the black 4:3 bars trimmed). Original
   renderer: the 640x480 picture.
   Without the overlay in both. GNOME_TRACE_FREECAM=1 logs poses, the follow list and walls; =2 every follow frame. */
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native32.h"
#include "win32hle.h"

void sub_10106198(void);   /* RENDER: put the main camera on the view object */
void sub_10128FB2(void);   /* RENDER: one object's update (movement, update script) */
int gnome_key_physical(int vk);
int gnome_probe_isolated(void);
int gnome_mouselook_on(void);
int gnome_gpu_live_on(void);
void gnome_widescreen_game_window(uint32_t camera, uint32_t *w, uint32_t *h);
const char *gnome_user_root(void);
const char *gnome_spectate_board(void);
int gnome_spectate_name(int32_t id, char *out, size_t n);
void gpu3d_shot(const char *path);
int gpu3d_shot_pending(void);
const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define CTX 0x1013CF38u
#define STATE() ((int16_t)MEM16(0x1013CF40u))
#define CAMERA() MEM32(0x1013CF58u)
#define W 640
#define H 480
#define PI 3.14159265f

static int enabled = -1, trace;
static volatile LONG req_photo, req_spec, req_shot, req_next, req_free, req_board, req_leave;
static int mode;                       /* 0 off, 1 photo, 2 spectator */
static int frozen, paused_timers, need_pose, board_on = 1;
static float pos[3], yaw, pitch, zoom = 1, sens = 0.15f;
static float game_left_sign = 1;       /* row 0 = sign * normalize(cross(world up, at)) */
static volatile LONG mdx, mdy;
static DWORD last_ms;
static int follow;                     /* 0 free, else following follow_owner's unit */
static int32_t follow_owner; static float orbit_yaw, orbit_pitch = -0.30f, follow_dist = 1.6f;
static float follow_part = 1;          /* how much of follow_dist the eye has: walls pull it in (clear_part) */
static int last_hit = -1;
static HWND view_hwnd;
/* GNOME_TEST_SPECTATE=yaw,pitch,dist[,deg/s] (hidden test desktop only): F8 works in single player, and Space
   follows the unit nearest the player's (the player's own is the view object, never drawn) at that orbit (degrees,
   units); each further Space turns the orbit 45 degrees. Two more numbers x,z (world units, after the fourth)
   follow the unit nearest that point instead. A fourth number turns the orbit by itself (degrees a
   second), for showreels. GNOME_TEST_CAPTURE=<folder>[,frames] then saves every presented frame while following
   (Hardware 3D, no overlay) as f<n>_<ms>.bmp, the game's millisecond clock in the name so the frames can be put
   back at their real times (tools: ffmpeg concat with those durations); default 1800 frames. */
static int test_on = -1; static float test_yaw, test_pitch = -17, test_dist = 1.6f, test_rate, test_at[2]; static int test_at_on; static uint32_t test_unit;
static int test_spec(void) {
    if (test_on < 0) { const char *e = gnome_test_env("GNOME_TEST_SPECTATE"); test_on = e && *e; if (test_on) test_at_on = sscanf(e, "%f,%f,%f,%f,%f,%f", &test_yaw, &test_pitch, &test_dist, &test_rate, &test_at[0], &test_at[1]) == 6; }
    return test_on;
}
static char cap_dir[MAX_PATH]; static int cap_on = -1, cap_max = 1800, cap_n;
static int capture_on(void) {
    if (cap_on < 0) { const char *e = gnome_test_env("GNOME_TEST_CAPTURE"); cap_on = e && *e;
        if (cap_on) { lstrcpynA(cap_dir, e, MAX_PATH); char *c = strrchr(cap_dir, ','); if (c) { *c = 0; cap_max = atoi(c + 1); } CreateDirectoryA(cap_dir, NULL); } }
    return cap_on;
}

int gnome_freecam_enabled(void) {
    if (enabled < 0) { const char *e = getenv("GNOME_FREECAM"); enabled = !(e && *e == '0'); const char *t = getenv("GNOME_TRACE_FREECAM"); trace = t ? atoi(t) : 0; }
    return enabled;
}
int gnome_freecam_active(void) { return mode != 0; }
int gnome_freecam_wants_board(void) { return mode == 2 && board_on; }

/* A guest call from the game thread, registers and FPU kept. */
static uint32_t guest(uint32_t va, int n, const uint32_t *args) {
    uint32_t regs[] = {g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_cur_func};
    double fp[8]; memcpy(fp, g_st, sizeof fp); int top = g_fp_top; uint16_t cw = g_fpu_cw;
    native32_call_guest(va, n, args); uint32_t r = g_eax;
    g_eax = regs[0]; g_ebx = regs[1]; g_ecx = regs[2]; g_edx = regs[3]; g_esi = regs[4]; g_edi = regs[5]; g_ebp = regs[6]; g_esp = regs[7];
    g_flag_k = regs[8]; g_flag_a = regs[9]; g_flag_b = regs[10]; g_flag_cf = regs[11]; g_cur_func = regs[12]; memcpy(g_st, fp, sizeof fp); g_fp_top = top; g_fpu_cw = cw;
    return r;
}
static float *fv(uint32_t va) { return (float *)(uintptr_t)va; }

/* ---- units: the follow list ---- */
static uint32_t object(uint32_t id) {                 /* as collide.c / smartai.c */
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static int32_t prop(uint32_t o, uint32_t p) { return (int32_t)MEM32(o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p); }
/* The game's object list (as collide.c / smartai.c): G1816 names it, MEM32(0x1014026C + 4 list) is
   {count, ids...}. A player's unit is one whose property 77 is the player and class (property 0) below
   300 (pilots < 100, vehicles 100-299); the vehicle he is in wins over his pilot record. */
static uint32_t list_ids(uint32_t *count) {
    uint32_t list = G(1816), arr = list && list < 0x10000u ? MEM32(0x1014026Cu + 4u * list) : 0, len = arr ? MEM32(arr) : 0;
    *count = len < 1000u ? len : 0; return arr;
}
static uint32_t unit_id;                /* the id of the unit player_unit found last */
static uint32_t player_unit(int32_t owner) {
    uint32_t n, arr = list_ids(&n), best = 0;
    if (owner <= 0) return 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id = MEM32(arr + 4u + 4u * i), o = object(id); if (!o) continue;
        if (prop(o, 77) != owner) continue;
        int32_t cls = prop(o, 0); if (cls < 0 || cls >= 300) continue;
        if (!best || cls >= 100) { best = o; unit_id = id; }
    }
    return best;
}
/* Every player who has a unit, in the order of their ids (the same on every copy). */
static int players(int32_t ids[8]) {
    uint32_t cnt, arr = list_ids(&cnt); int n = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t o = object(MEM32(arr + 4u + 4u * i)); if (!o) continue;
        int32_t own = prop(o, 77), cls = prop(o, 0), seen = 0;
        if (own <= 0 || cls < 0 || cls >= 300) continue;
        for (int k = 0; k < n; k++) seen |= ids[k] == own;
        if (seen || n >= 8) continue;
        int at = n++; while (at > 0 && ids[at - 1] > own) { ids[at] = ids[at - 1]; at--; } ids[at] = own;
    }
    return n;
}

/* ---- the camera ---- */
static void normalize(float v[3]) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static void cross(const float a[3], const float b[3], float o[3]) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static void basis(float y, float p, float at[3], float left[3], float up[3]) {
    at[0] = sinf(y) * cosf(p); at[1] = sinf(p); at[2] = cosf(y) * cosf(p);
    float wu[3] = {0, 1, 0}; cross(wu, at, left); normalize(left);
    left[0] *= game_left_sign; left[1] *= game_left_sign; left[2] *= game_left_sign;
    cross(at, left, up); if (up[1] < 0) { up[0] = -up[0]; up[1] = -up[1]; up[2] = -up[2]; }
}
static void pose_from_camera(uint32_t cam) {
    float *m = fv(cam + 4);
    float at[3] = {m[8], m[9], m[10]}, row0[3] = {m[0], m[1], m[2]};
    normalize(at);
    yaw = atan2f(at[0], at[2]); pitch = asinf(at[1] > 1 ? 1 : at[1] < -1 ? -1 : at[1]);
    float wu[3] = {0, 1, 0}, l[3]; cross(wu, at, l);
    game_left_sign = l[0] * row0[0] + l[1] * row0[1] + l[2] * row0[2] < 0 ? -1.0f : 1.0f;
    pos[0] = m[12]; pos[1] = m[13]; pos[2] = m[14];
    uint32_t me = object(G(973));
    fprintf(stderr, "[freecam] start at %.1f %.1f %.1f yaw %.1f pitch %.1f (left sign %+.0f); player unit at %.1f %.1f %.1f\n", pos[0], pos[1], pos[2],
            yaw * 180 / PI, pitch * 180 / PI, game_left_sign, me ? *fv(me + 0x0C) : 0, me ? *fv(me + 0x10) : 0, me ? *fv(me + 0x14) : 0);
    /* test runs: GNOME_TEST_PHOTO_POSE="x,y,z,yaw,pitch" (degrees) starts photo mode there, for framed shots */
    const char *e = gnome_test_env("GNOME_TEST_PHOTO_POSE"); float tp[5];
    if (e && sscanf(e, "%f,%f,%f,%f,%f", &tp[0], &tp[1], &tp[2], &tp[3], &tp[4]) == 5) {
        pos[0] = tp[0]; pos[1] = tp[1]; pos[2] = tp[2]; yaw = tp[3] * PI / 180; pitch = tp[4] * PI / 180;
        fprintf(stderr, "[freecam] test pose %.2f %.2f %.2f yaw %.1f pitch %.1f\n", pos[0], pos[1], pos[2], tp[3], tp[4]);
    }
    fflush(stderr);
}
static int key(int vk) { return gnome_key_physical(vk); }

/* ---- keeping the camera out of the ground and out of ridges, buildings and rocks ----
   The ground is the plane y = 0; everything that stands on it and that units cannot walk through has a solid
   hotspot (the AllocHotspots table, 0x44-byte records at MEM32(0x10137BF8), count MEM32(0x10137BFC); see
   collide.c and battlefield.md): +0 radius in script units (circles), +4 / +0xC x / z, +0x10 height (0 = any),
   +0x14 flags (1 enabled), +0x18 type (0x10 circle, 8 stay-inside, else a footprint polygon whose world-space
   vertices, 12 bytes each, are at +0x2C, count +0x34), +0x20 owner object id, +0x24 kind. A ridge piece
   (class 250) has a footprint the size of the piece up to its full height (2.4 to 10.7 units), and some add
   smaller, lower footprints for their foothills; trees and rocks are circles. So "inside a solid hotspot's
   prism, below its height" is inside (or within a hair of) the scenery, the same test units collide with.
   Each frame the camera gathers the solid hotspots near the line from what it looks at to where it wants to
   be, then walks that line: the first spot within MARGIN of one (or of the ground) ends it. The follow camera
   moves in to that spot at once and back out smoothly (no frame inside a hill, no pumping along a wall); the
   free camera slides along walls and stays above the ground. */
#define CAM_FLOOR 0.30f                 /* lowest eye height: below ~0.2 the ground tiles nearest the camera drop out (near plane) */
#define MARGIN 0.30f                    /* eye to wall */
typedef struct { float x0, x1, z0, z1, top, cx, cz, r, m; uint32_t v, n, hs; } solid_t;
static solid_t near_s[96]; static int near_n;
static int solid_kind(uint32_t e, uint32_t self) {         /* as collide.c solid(), plus circles */
    uint32_t type = MEM32(e + 0x18u), kind = MEM32(e + 0x24u), owner = MEM32(e + 0x20u), o;
    if (!(MEM32(e + 0x14u) & 1u) || type == 8u || (owner && owner == self)) return 0;
    if (type != 0x10u && (!MEM32(e + 0x2Cu) || !MEM32(e + 0x34u) || MEM32(e + 0x34u) > 256u)) return 0;
    if ((o = object(owner)) != 0) {
        int32_t cls = prop(o, 0);
        if (cls >= 500 || (cls < 240 && prop(o, 133))) return 0;     /* triggers, wrecks */
        if (kind == 11) return prop(o, 42) == 1;
    }
    switch (kind) { case 1: case 2: case 4: case 5: case 6: case 7: case 9: case 10: case 13: case 14: case 16: return 1; }
    return 0;
}
/* the solid hotspots whose box comes within MARGIN of the box x0..x1, z0..z1 */
static void gather(float x0, float x1, float z0, float z1, uint32_t self) {
    uint32_t base = MEM32(0x10137BF8u), n = MEM32(0x10137BFCu);
    near_n = 0;
    if (!base || n > 4096u) return;
    x0 -= MARGIN; x1 += MARGIN; z0 -= MARGIN; z1 += MARGIN;
    for (uint32_t i = 0; i < n && near_n < (int)(sizeof near_s / sizeof *near_s); i++) {
        uint32_t e = base + 0x44u * i;
        if (!solid_kind(e, self)) continue;
        solid_t s; memset(&s, 0, sizeof s); s.m = MARGIN; s.hs = i + 1;
        float h = *fv(e + 0x10u); s.top = h > 0 ? h : 1e9f;
        if (MEM32(e + 0x18u) == 0x10u) {
            s.cx = *fv(e + 4u); s.cz = *fv(e + 0xCu); s.r = (float)(int32_t)MEM32(e) / 100.0f;
            if (s.r <= 0 || s.r > 50) continue;
            s.x0 = s.cx - s.r; s.x1 = s.cx + s.r; s.z0 = s.cz - s.r; s.z1 = s.cz + s.r;
        } else {
            s.v = MEM32(e + 0x2Cu); s.n = MEM32(e + 0x34u); s.x0 = s.z0 = 1e9f; s.x1 = s.z1 = -1e9f;
            for (uint32_t k = 0; k < s.n; k++) { float *q = fv(s.v + 12u * k); if (q[0] < s.x0) s.x0 = q[0]; if (q[0] > s.x1) s.x1 = q[0]; if (q[2] < s.z0) s.z0 = q[2]; if (q[2] > s.z1) s.z1 = q[2]; }
        }
        if (s.x1 < x0 || s.x0 > x1 || s.z1 < z0 || s.z0 > z1) continue;
        near_s[near_n++] = s;
    }
}
/* squared distance from (x, z) to segment a-b */
static float seg2(float x, float z, const float *a, const float *b) {
    float dx = b[0] - a[0], dz = b[2] - a[2], l = dx * dx + dz * dz, t = l > 1e-9f ? ((x - a[0]) * dx + (z - a[2]) * dz) / l : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t; dx = a[0] + t * dx - x; dz = a[2] + t * dz - z; return dx * dx + dz * dz;
}
/* within MARGIN of solid s at p? (the game's own inside test is even-odd in x/z, FUN_1001d780) */
static int hits(const solid_t *s, const float p[3], float m) {
    if (p[1] - m > s->top || p[0] < s->x0 - m || p[0] > s->x1 + m || p[2] < s->z0 - m || p[2] > s->z1 + m) return 0;
    if (!s->v) { float dx = p[0] - s->cx, dz = p[2] - s->cz, r = s->r + m; return dx * dx + dz * dz < r * r; }
    int in = 0;
    for (uint32_t i = 0, j = s->n - 1; i < s->n; j = i++) {
        const float *a = fv(s->v + 12u * i), *b = fv(s->v + 12u * j);
        if ((a[2] > p[2]) != (b[2] > p[2]) && p[0] < (b[0] - a[0]) * (p[2] - a[2]) / (b[2] - a[2]) + a[0]) in = !in;
        if (m > 0 && seg2(p[0], p[2], a, b) < m * m) return 1;
    }
    return in;
}
/* the distance from (x, z) to solid s outside it */
static float gap(const solid_t *s, const float p[3]) {
    if (!s->v) return sqrtf((p[0] - s->cx) * (p[0] - s->cx) + (p[2] - s->cz) * (p[2] - s->cz)) - s->r;
    float best = 1e9f;
    for (uint32_t i = 0, j = s->n - 1; i < s->n; j = i++) { float g = seg2(p[0], p[2], fv(s->v + 12u * i), fv(s->v + 12u * j)); if (g < best) best = g; }
    return sqrtf(best);
}
static int blocked_at(const float p[3]) {
    for (int i = 0; i < near_n; i++) if (near_s[i].m >= 0 && hits(&near_s[i], p, near_s[i].m)) return (int)near_s[i].hs;
    return 0;
}
/* How far the eye can go from `from` towards `to` (0..1 of the way) before it comes within MARGIN of a wall.
   A wall the start is already inside (a unit on a foothill) does not count; one it is near keeps the eye `keep`
   times as far from it as the start is (a unit beside a ridge: half; the free camera: never closer, so pushing
   into a wall does not creep through it). *hit = the hotspot (1-based), 0 when clear. */
static float clear_part(const float from[3], const float to[3], uint32_t self, float keep, int *hit) {
    gather(fminf(from[0], to[0]), fmaxf(from[0], to[0]), fminf(from[2], to[2]), fmaxf(from[2], to[2]), self);
    for (int i = 0; i < near_n; i++)
        if (hits(&near_s[i], from, MARGIN)) near_s[i].m = hits(&near_s[i], from, 0) ? -1 : keep * gap(&near_s[i], from);
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    int steps = (int)(len / 0.1f) + 1; if (steps > 600) steps = 600;
    *hit = 0;
    for (int k = 1; k <= steps; k++) {
        float t = (float)k / steps, p[3] = {from[0] + d[0] * t, from[1] + d[1] * t, from[2] + d[2] * t};
        if (!(*hit = blocked_at(p))) continue;
        float lo = (float)(k - 1) / steps, hi = t;                   /* the edge itself, so the eye moves smoothly */
        for (int b = 0; b < 6; b++) { float mid = (lo + hi) / 2, q[3] = {from[0] + d[0] * mid, from[1] + d[1] * mid, from[2] + d[2] * mid}; if (blocked_at(q)) hi = mid; else lo = mid; }
        return lo;
    }
    return 1;
}

/* Where the follow camera wants its eye (want) at this orbit, and how much of the way there is clear. Below the
   ground it slides along it at the same distance, looking up at the unit. */
#define NEAR 1.5f                       /* room the follow camera wants behind the unit before it cranes up */
#define CRANE_MAX 1.55f                 /* steepest look down: 89 degrees */
static float crane;                     /* extra downward tilt over a unit backed against a wall (radians) */
static float orbit_eye(const float look[3], float y, float p, float dist, uint32_t self, float want[3], int *hit) {
    float cp = cosf(p);
    want[0] = look[0] - sinf(y) * cp * dist; want[1] = look[1] - sinf(p) * dist; want[2] = look[2] - cosf(y) * cp * dist;
    if (want[1] < CAM_FLOOR) {
        float dy = look[1] - CAM_FLOOR, flat = sqrtf(fmaxf(dist * dist - dy * dy, 0));
        want[0] = look[0] - sinf(y) * flat; want[1] = CAM_FLOOR; want[2] = look[2] - cosf(y) * flat;
    }
    return clear_part(look, want, self, 0.5f, hit);
}

/* gnome_view_camera: 0x10106198's call sites (tools/patch_lift.py). */
void gnome_view_camera(void) {
    sub_10106198();
    if (!mode) return;
    uint32_t cam = CAMERA(); if (!cam) return;
    if (need_pose) { pose_from_camera(cam); need_pose = 0; last_ms = timeGetTime(); }
    DWORD now = timeGetTime(); float dt = (now - last_ms) / 1000.0f; last_ms = now;
    if (dt > 0.1f) dt = 0.1f; if (dt < 0) dt = 0;
    float mx = (float)InterlockedExchange(&mdx, 0), my = (float)InterlockedExchange(&mdy, 0);
    float turn = 1.6f * dt;                                       /* arrow keys: ~90 degrees a second */
    float dyaw = mx * sens * PI / 180 + (key(VK_RIGHT) ? turn : 0) - (key(VK_LEFT) ? turn : 0);
    float dpitch = -my * sens * PI / 180 + (key(VK_UP) ? turn : 0) - (key(VK_DOWN) ? turn : 0);
    if (key('Z')) zoom *= 1.0f + 1.2f * dt; if (key('X')) zoom /= 1.0f + 1.2f * dt;
    if (zoom < 0.5f) zoom = 0.5f; if (zoom > 6) zoom = 6;
    float speed = 2.5f * (key(VK_SHIFT) ? 4.0f : 1.0f) * (key(VK_CONTROL) ? 0.25f : 1.0f);
    float at[3], left[3], up[3], eye[3];
    uint32_t target = follow ? (follow_owner == -7 ? object(unit_id = test_unit) : player_unit(follow_owner)) : 0, follow_id = unit_id;
    if (follow && !target) { follow = 0; fprintf(stderr, "[freecam] player %d has no unit now: free camera\n", follow_owner); fflush(stderr); }
    if (target) {
        orbit_yaw += dyaw; orbit_pitch += dpitch;
        if (follow_owner == -7) orbit_yaw += test_rate * PI / 180 * dt;   /* the showreel turns by itself */
        if (orbit_pitch > 1.2f) orbit_pitch = 1.2f; if (orbit_pitch < -1.4f) orbit_pitch = -1.4f;
        if (key('W')) follow_dist /= 1.0f + 1.5f * dt; if (key('S')) follow_dist *= 1.0f + 1.5f * dt;
        if (follow_dist < 0.6f) follow_dist = 0.6f; if (follow_dist > 40) follow_dist = 40;
        float fx = *fv(target + 0x30), fz = *fv(target + 0x38), l = sqrtf(fx * fx + fz * fz);
        float heading = l > 1e-4f ? atan2f(fx, fz) : 0;
        float look[3] = {*fv(target + 0x0C), *fv(target + 0x10) + 0.35f, *fv(target + 0x14)}, want[3];
        if (look[1] < CAM_FLOOR + 0.1f) look[1] = CAM_FLOOR + 0.1f;
        yaw = heading + orbit_yaw;
        /* Backed against a wall (less than NEAR of room behind the unit), the camera cranes up over the unit
           instead of ending inside it: the least extra downward tilt that gives NEAR of room, eased (0.15 s). */
        int hit; float part = orbit_eye(look, yaw, orbit_pitch, follow_dist, follow_id, want, &hit), crane_want = 0;
        if (part * follow_dist < NEAR && follow_dist > NEAR)
            for (float p = orbit_pitch - 0.15f; ; p -= 0.15f) {          /* down to almost straight above it */
                float w2[3]; int h2; if (p < -CRANE_MAX) p = -CRANE_MAX;
                crane_want = orbit_pitch - p;
                if (orbit_eye(look, yaw, p, follow_dist, follow_id, w2, &h2) * follow_dist >= NEAR || p <= -CRANE_MAX) break;
            }
        crane += (crane_want - crane) * (1.0f - expf(-dt / 0.15f));
        pitch = orbit_pitch - crane; if (pitch < -CRANE_MAX) pitch = -CRANE_MAX;
        /* walls on the line actually used: in at once, out smoothly (0.3 s), never a frame inside a hill */
        part = orbit_eye(look, yaw, pitch, follow_dist, follow_id, want, &hit);
        if (part < follow_part) follow_part = part;
        else follow_part += (part - follow_part) * (1.0f - expf(-dt / 0.3f));
        if (follow_part > 1) follow_part = 1;
        for (int i = 0; i < 3; i++) pos[i] = look[i] + (want[i] - look[i]) * follow_part;
        if (trace > 1) { fprintf(stderr, "[freecam] frame dt %.3f orbit %.1f want %.2f eye %.2f crane %.1f/%.1f hit %d\n", dt, orbit_yaw * 180 / PI, part * follow_dist, follow_part * follow_dist, crane * 180 / PI, crane_want * 180 / PI, hit); }
        if (trace && hit != last_hit) { last_hit = hit; fprintf(stderr, "[freecam] follow: %s %d, eye %.2f of %.1f units (crane %.0f deg)\n", hit ? "hotspot" : "clear", hit, part * follow_dist, follow_dist, crane_want * 180 / PI); fflush(stderr); }
        /* look at the unit from there (on the ground the view tilts up to it) */
        float dir[3] = {look[0] - pos[0], look[1] - pos[1], look[2] - pos[2]}, dl = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        if (dl > 0.05f) { yaw = atan2f(dir[0], dir[2]); pitch = asinf(fmaxf(-1, fminf(1, dir[1] / dl))); }
        basis(yaw, pitch, at, left, up);
    } else {
        yaw += dyaw; pitch += dpitch;
        if (pitch > 1.5f) pitch = 1.5f; if (pitch < -1.5f) pitch = -1.5f;
        basis(yaw, pitch, at, left, up);
        float step = speed * dt;
        int f = key('W') - key('S'), s = key('D') - key('A'), v = key('E') - key('Q');
        /* LookRight is -row 0; RenderWare's left is ours with the game's handedness */
        float right[3] = {-left[0], -left[1], -left[2]};
        float mv[3];
        for (int i = 0; i < 3; i++) mv[i] = (at[i] * f + right[i] * s) * step;
        mv[1] += v * step;
        /* into a wall: keep the part of the move along it (one axis at a time), never into it */
        if (pos[1] < CAM_FLOOR) pos[1] = CAM_FLOOR;
        for (int a = 0; a < 3; a++) {
            if (mv[a] == 0) continue;
            float to[3] = {pos[0], pos[1], pos[2]}; to[a] += mv[a];
            if (to[1] < CAM_FLOOR) to[1] = CAM_FLOOR;
            int hit; float part = clear_part(pos, to, 0, 1.0f, &hit);
            for (int i = 0; i < 3; i++) pos[i] += (to[i] - pos[i]) * part;
        }
        follow_part = 1; crane = 0;
    }
    if (pos[1] < CAM_FLOOR) pos[1] = CAM_FLOOR;              /* the ground is the plane y = 0 */
    eye[0] = pos[0]; eye[1] = pos[1]; eye[2] = pos[2];
    float *m = fv(cam + 4);
    m[0] = left[0]; m[1] = left[1]; m[2] = left[2];
    m[4] = up[0]; m[5] = up[1]; m[6] = up[2];
    m[8] = at[0]; m[9] = at[1]; m[10] = at[2];
    m[12] = eye[0]; m[13] = eye[1]; m[14] = eye[2];
    MEM32(cam + 0x214)++; MEM8(cam + 0xF1) = 1;
    /* ctx +0x94: the camera position as 0x10106198 left it (RwGetCameraPosition); the frame sorts objects
       back to front by their distance from it (0x10106446, 0x10106A8D) */
    *fv(CTX + 0x94) = eye[0]; *fv(CTX + 0x98) = eye[1]; *fv(CTX + 0x9C) = eye[2];
    if (trace) { static DWORD t; if (now - t > 1000) { t = now; fprintf(stderr, "[freecam] pose %.1f %.1f %.1f yaw %.1f pitch %.1f zoom %.2f follow %d\n", eye[0], eye[1], eye[2], yaw * 180 / PI, pitch * 180 / PI, zoom, follow ? follow_owner : 0); fflush(stderr); } }
}

/* gnome_object_update: 0x10128FB2's call sites (tools/patch_lift.py). cdecl (object, now). */
void gnome_object_update(void) {
    if (frozen) { g_esp += 4; return; }                          /* the world stands still; pop the return address only */
    sub_10128FB2();
}

/* ---- whole screen, no HUD: around the main camera's begin and end (graphics.c) ---- */
static struct { int on; uint32_t cam, raster, pixels, gw, gh, ctx[12], bd[6]; int32_t vp[4]; } fs;
static uint8_t saved_bitmap[W * H], picture[W * H];
static volatile int picture_ok;
void gnome_freecam_begin(uint32_t cam) {
    fs.on = 0;
    if (!mode || !cam || cam != CAMERA() || STATE() != 3) return;
    uint32_t r = MEM32(cam + 0xF4), bm = MEM32(0x1013D3D8u);
    if (!r || !bm) return;
    uint32_t base = MEM32(bm + 32);
    if (!base || MEM32(r + 4) != W || MEM32(r + 8) != H || MEM32(r + 12) != 8 || MEM32(r + 16) != W) return;
    if (MEM32(r) < base || MEM32(r) >= base + W * H) return;
    fs.cam = cam; fs.raster = r; fs.pixels = MEM32(r);
    for (int i = 0; i < 4; i++) fs.vp[i] = (int32_t)MEM32(cam + 0x54 + 4u * (uint32_t)i);
    for (int i = 0; i < 6; i++) fs.bd[i] = MEM32(cam + 0x98 + 4u * (uint32_t)i);
    gnome_widescreen_game_window(cam, &fs.gw, &fs.gh);
    {static int said; if (!said++) { fprintf(stderr, "[freecam] whole screen: raster offset %u (x %u y %u), viewport %d,%d %dx%d, z-buffer pitch %u\n",
        fs.pixels - base, (fs.pixels - base) % W, (fs.pixels - base) / W, fs.vp[0], fs.vp[1], fs.vp[2], fs.vp[3], MEM32(0x1084CA10u)); fflush(stderr); }}
    memcpy(saved_bitmap, (void *)(uintptr_t)base, sizeof saved_bitmap);
    MEM32(r) = base;
    { uint32_t a[5] = {cam, 0, 0, W, H}; guest(0x1040A3F0u, 5, a); }      /* RwSetCameraViewport */
    { float w; memcpy(&w, &fs.gw, 4); w *= zoom; float h = w * (float)W / (float)H; memcpy((void *)(uintptr_t)(cam + 0x84), &w, 4); memcpy((void *)(uintptr_t)(cam + 0x88), &h, 4);
      MEM32(cam + 0x214)++; MEM8(cam + 0xF1) = 1; }
    /* the game's backdrop code for a full-screen view rect (ctx +0x30..+0x5C; +0x50..+0x5C are margins) */
    for (int i = 0; i < 12; i++) fs.ctx[i] = MEM32(CTX + 0x30 + 4u * (uint32_t)i);
    static const uint32_t full[12] = {0, 0, W, H, 0, 0, W - 1, H - 1, 0, 0, 0, 0};
    for (int i = 0; i < 12; i++) MEM32(CTX + 0x30 + 4u * (uint32_t)i) = full[i];
    guest(0x10105BD1u, 0, NULL);
    for (int i = 0; i < 12; i++) MEM32(CTX + 0x30 + 4u * (uint32_t)i) = fs.ctx[i];
    fs.on = 1;
}
void gnome_freecam_end(uint32_t cam) {
    if (!fs.on || cam != fs.cam) return;
    fs.on = 0;
    uint32_t base = MEM32(MEM32(0x1013D3D8u) + 32);
    memcpy(picture, (void *)(uintptr_t)base, sizeof picture); picture_ok = 1;
    memcpy((void *)(uintptr_t)base, saved_bitmap, sizeof saved_bitmap);
    MEM32(fs.raster) = fs.pixels;
    { uint32_t a[5] = {cam, (uint32_t)fs.vp[0], (uint32_t)fs.vp[1], (uint32_t)fs.vp[2], (uint32_t)fs.vp[3]}; guest(0x1040A3F0u, 5, a); }
    MEM32(cam + 0x84) = fs.gw; MEM32(cam + 0x88) = fs.gh; MEM32(cam + 0x214)++; MEM8(cam + 0xF1) = 1;
    { uint32_t a[5] = {cam, fs.bd[0], fs.bd[1], fs.bd[2], fs.bd[3]}; guest(0x1040A240u, 5, a); }   /* RwSetCameraBackdropViewportRect */
    { uint32_t a[3] = {cam, fs.bd[4], fs.bd[5]}; guest(0x1040A1A0u, 3, a); }                     /* RwSetCameraBackdropOffset */
}

/* ---- overlay (spectator): drawn with GDI into a 640x480 layer, keyed ---- */
#define CLEAR 0x00FF00FFu
static uint32_t overlay[W * H]; static int overlay_on; static char overlay_text[1024];
static void build_overlay(const char *board, const char *label) {
    char want[1024]; _snprintf(want, sizeof want, "%s|%s", board ? board : "", label ? label : ""); want[sizeof want - 1] = 0;
    if (overlay_on && !strcmp(want, overlay_text)) return;
    strcpy(overlay_text, want);
    static HDC dc; static HBITMAP dib; static uint32_t *bits; static HFONT big, little;
    if (!dc) {
        BITMAPINFO bi = {0}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(NULL); dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0); if (!dib) { dc = NULL; return; }
        SelectObject(dc, dib);
        big = CreateFontA(-17, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, NONANTIALIASED_QUALITY, FIXED_PITCH, "Courier New");
        little = CreateFontA(-14, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, NONANTIALIASED_QUALITY, FIXED_PITCH, "Courier New");
    }
    uint32_t pal[256]; native32_system_palette(pal);
    COLORREF fill = RGB((pal[181] >> 16) & 255, (pal[181] >> 8) & 255, pal[181] & 255), edge = RGB((pal[132] >> 16) & 255, (pal[132] >> 8) & 255, pal[132] & 255);
    if (!(pal[132] & 0xFFFFFF)) edge = RGB(0, 200, 0);
    for (int i = 0; i < W * H; i++) bits[i] = CLEAR;
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, edge);
    HBRUSH fb = CreateSolidBrush(fill), eb = CreateSolidBrush(edge);
    if (board && *board) {
        SelectObject(dc, big);
        RECT t = {0, 0, W, H}; DrawTextA(dc, board, -1, &t, DT_CALCRECT | DT_NOPREFIX);
        int bw = t.right + 28, bh = t.bottom + 24, x0 = (W - bw) / 2, y0 = 36;
        RECT box = {x0, y0, x0 + bw, y0 + bh}; FillRect(dc, &box, fb); FrameRect(dc, &box, eb);
        RECT in = {x0 + 14, y0 + 12, x0 + bw - 14, y0 + bh - 12}; DrawTextA(dc, board, -1, &in, DT_NOPREFIX);
        RECT rule = {x0 + 6, y0 + 12 + 19, x0 + bw - 6, y0 + 12 + 20}; FillRect(dc, &rule, eb);
    }
    if (label && *label) {
        SelectObject(dc, little);
        RECT t = {0, 0, W, H}; DrawTextA(dc, label, -1, &t, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
        int bw = t.right + 20, bh = t.bottom + 10, x0 = (W - bw) / 2, y0 = H - 22 - bh;
        RECT box = {x0, y0, x0 + bw, y0 + bh}; FillRect(dc, &box, fb); FrameRect(dc, &box, eb);
        RECT in = {x0 + 10, y0 + 5, x0 + bw - 10, y0 + bh - 5}; DrawTextA(dc, label, -1, &in, DT_NOPREFIX | DT_SINGLELINE);
    }
    DeleteObject(fb); DeleteObject(eb); GdiFlush();
    int any = 0;
    for (int i = 0; i < W * H; i++) { uint32_t c = bits[i] & 0xFFFFFF; overlay[i] = c == CLEAR ? CLEAR : c; any |= c != CLEAR; }
    overlay_on = any;
}
static void draw_overlay(uint32_t *rgb) { if (overlay_on) for (int i = 0; i < W * H; i++) if (overlay[i] != CLEAR) rgb[i] = overlay[i]; }

/* ---- screenshots ---- */
static IWICImagingFactory *factory(void) {
    IWICImagingFactory *f = NULL;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))) return NULL;
    return f;
}
static int write_png(IWICImagingFactory *f, const wchar_t *path, IWICBitmapSource *src) {
    IWICStream *st = NULL; IWICBitmapEncoder *enc = NULL; IWICBitmapFrameEncode *fr = NULL; IPropertyBag2 *bag = NULL; IWICFormatConverter *cv = NULL; int ok = 0;
    UINT w = 0, h = 0; WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    if (SUCCEEDED(IWICBitmapSource_GetSize(src, &w, &h)) && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cv, src, &GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(f, &st)) && SUCCEEDED(IWICStream_InitializeFromFilename(st, path, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &enc)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream *)st, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, &bag)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(fr, bag)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(fr, w, h)) && SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(fr, &fmt)) &&
        IsEqualGUID(&fmt, &GUID_WICPixelFormat24bppBGR) &&
        SUCCEEDED(IWICBitmapFrameEncode_WriteSource(fr, (IWICBitmapSource *)cv, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc))) ok = 1;
    if (cv) IWICFormatConverter_Release(cv); if (bag) IPropertyBag2_Release(bag); if (fr) IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc); if (st) IWICStream_Release(st);
    return ok;
}
typedef struct { wchar_t png[MAX_PATH], bmp[MAX_PATH]; uint32_t *rgb; int w, h; } shot_job;
/* a column / row that is black all the way (letterbox bars around the 4:3 picture) */
static int dark_col(const uint32_t *px, UINT w, UINT h, UINT x) { for (UINT y = 0; y < h; y += 2) if (px[y * w + x] & 0xF0F0F0) return 0; return 1; }
static int dark_row(const uint32_t *px, UINT w, UINT y) { for (UINT x = 0; x < w; x += 2) if (px[y * w + x] & 0xF0F0F0) return 0; return 1; }
static volatile LONG saved_at, entered_at; static char saved_dir[MAX_PATH];
static DWORD WINAPI shot_worker(void *p) {
    shot_job *j = p; int ok = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IWICImagingFactory *f = factory();
    if (f && j->rgb) {
        IWICBitmap *b = NULL;
        if (SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, j->w, j->h, &GUID_WICPixelFormat32bppBGR, j->w * 4, j->w * j->h * 4, (BYTE *)j->rgb, &b))) { ok = write_png(f, j->png, (IWICBitmapSource *)b); IWICBitmap_Release(b); }
    } else if (f) {
        for (int i = 0; i < 600 && gpu3d_shot_pending(); i++) Sleep(10);   /* written at the next present */
        IWICBitmapDecoder *d = NULL; IWICBitmapFrameDecode *fr = NULL;
        if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(f, j->bmp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d)) && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr))) {
            UINT w = 0, h = 0; IWICBitmapFrameDecode_GetSize(fr, &w, &h); j->w = (int)w; j->h = (int)h;
            /* the back buffer has the window's shape: trim the black bars beside (or above) the picture */
            IWICFormatConverter *cv = NULL; uint32_t *px = w && h && w <= 16384 && h <= 16384 ? malloc((size_t)w * h * 4) : NULL;
            if (px && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv)) &&
                SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(IWICFormatConverter_CopyPixels(cv, NULL, w * 4, w * h * 4, (BYTE *)px))) {
                UINT x0 = 0, x1 = w, y0 = 0, y1 = h;
                UINT bx = w * 3 > h * 4 ? (w - h * 4 / 3) / 2 + 2 : 0, by = h * 4 > w * 3 ? (h - w * 3 / 4) / 2 + 2 : 0;   /* at most the 4:3 bars */
                while (x0 < bx && dark_col(px, w, h, x0)) x0++;
                while (x1 > w - bx && dark_col(px, w, h, x1 - 1)) x1--;
                while (y0 < by && dark_row(px, w, y0)) y0++;
                while (y1 > h - by && dark_row(px, w, y1 - 1)) y1--;
                int cw = (int)(x1 - x0), ch = (int)(y1 - y0);
                j->rgb = malloc((size_t)cw * ch * 4);
                if (j->rgb) { for (int y = 0; y < ch; y++) memcpy(j->rgb + (size_t)y * cw, px + (size_t)(y + y0) * w + x0, (size_t)cw * 4); j->w = cw; j->h = ch;
                    IWICBitmap *b = NULL;
                    if (SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, cw, ch, &GUID_WICPixelFormat32bppBGR, cw * 4, cw * ch * 4, (BYTE *)j->rgb, &b))) { ok = write_png(f, j->png, (IWICBitmapSource *)b); IWICBitmap_Release(b); } }
            } else ok = write_png(f, j->png, (IWICBitmapSource *)fr);
            if (cv) IWICFormatConverter_Release(cv); free(px);
        }
        if (fr) IWICBitmapFrameDecode_Release(fr); if (d) IWICBitmapDecoder_Release(d);
        DeleteFileW(j->bmp);
    }
    if (f) IWICImagingFactory_Release(f);
    char name[MAX_PATH * 2]; WideCharToMultiByte(CP_UTF8, 0, j->png, -1, name, sizeof name, NULL, NULL);
    if (ok) { size_t len = strlen(name); _snprintf(saved_dir, sizeof saved_dir, "%s%s", len > 58 ? "..." : "", len > 58 ? name + len - 55 : name);   /* fits the label */ InterlockedExchange(&saved_at, (LONG)(GetTickCount() | 1)); }
    fprintf(stderr, "[freecam] screenshot %s: %s (%dx%d)\n", ok ? "saved" : "FAILED", name, j->w, j->h); fflush(stderr);
    free(j->rgb); free(j); CoUninitialize();
    return 0;
}
static int shot_paths(wchar_t *png, wchar_t *bmp) {
    wchar_t dir[MAX_PATH] = L""; const char *e = getenv("GNOME_SHOT_DIR");
    if (e && *e) MultiByteToWideChar(CP_ACP, 0, e, -1, dir, MAX_PATH);
    else {
        PWSTR pics = NULL;
        if (!gnome_probe_isolated() && SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Pictures, 0, NULL, &pics)) && pics) { _snwprintf(dir, MAX_PATH, L"%s\\G-Nome", pics); }
        if (pics) CoTaskMemFree(pics);
        if (!dir[0]) { const char *root = gnome_user_root(); if (!root) return 0; wchar_t r[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, root, -1, r, MAX_PATH); _snwprintf(dir, MAX_PATH, L"%s\\Screenshots", r); }
    }
    dir[MAX_PATH - 1] = 0; CreateDirectoryW(dir, NULL);
    SYSTEMTIME t; GetLocalTime(&t);
    for (int n = 1; n < 100; n++) {
        wchar_t suffix[8] = L""; if (n > 1) _snwprintf(suffix, 8, L" %d", n);
        _snwprintf(png, MAX_PATH, L"%s\\G-Nome %04u-%02u-%02u %02u-%02u-%02u%s.png", dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, suffix);
        if (GetFileAttributesW(png) == INVALID_FILE_ATTRIBUTES) break;
    }
    png[MAX_PATH - 1] = 0; _snwprintf(bmp, MAX_PATH, L"%s.bmp", png); bmp[MAX_PATH - 1] = 0;
    return 1;
}
static void start_job(shot_job *j) { HANDLE t = CreateThread(NULL, 0, shot_worker, j, 0, NULL); if (t) CloseHandle(t); else { free(j->rgb); free(j); } }

/* Original renderer (graphics.c show_bitmap): the picture instead of the composed frame. */
int gnome_freecam_present_sw(uint32_t *rgb, int w, int h) {
    if (!mode || !picture_ok || w != W || h != H) return 0;
    uint32_t pal[256]; native32_system_palette(pal);
    for (int i = 0; i < W * H; i++) rgb[i] = pal[picture[i]] & 0xFFFFFF;
    if (InterlockedExchange(&req_shot, 0)) {
        shot_job *j = calloc(1, sizeof *j);
        if (j && shot_paths(j->png, j->bmp) && (j->rgb = malloc(W * H * 4))) { memcpy(j->rgb, rgb, W * H * 4); j->w = W; j->h = H; start_job(j); }
        else if (j) { free(j->rgb); free(j); }
    } else draw_overlay(rgb);
    return 1;
}
/* Hardware 3D (rw_gpu_live.c gnome_gpu_display): the whole 2D layer keyed out but the overlay; a shot of
   this present's back buffer when asked (without the overlay). */
int gnome_freecam_present_gpu(uint32_t *over, uint32_t key) {
    if (!mode || !picture_ok) return 0;
    for (int i = 0; i < W * H; i++) over[i] = key;
    if (follow && follow_owner == -7 && capture_on()) {       /* test showreel: every frame, no overlay */
        if (cap_n < cap_max && !gpu3d_shot_pending()) {
            char b[MAX_PATH + 40]; _snprintf(b, sizeof b, "%s\\f%05d_%lu.bmp", cap_dir, cap_n++, (unsigned long)timeGetTime()); b[sizeof b - 1] = 0; gpu3d_shot(b);
            if (cap_n == cap_max) { fprintf(stderr, "[freecam] capture done: %d frames in %s\n", cap_n, cap_dir); fflush(stderr); }
        }
        return 1;
    }
    if (InterlockedExchange(&req_shot, 0) && !gpu3d_shot_pending()) {
        shot_job *j = calloc(1, sizeof *j);
        if (j && shot_paths(j->png, j->bmp)) { char b[MAX_PATH * 2]; WideCharToMultiByte(CP_ACP, 0, j->bmp, -1, b, sizeof b, NULL, NULL); gpu3d_shot(b); start_job(j); }
        else free(j);
    } else draw_overlay(over);
    return 1;
}

/* ---- input ---- */
static void add_motion(LONG dx, LONG dy) { InterlockedExchangeAdd(&mdx, dx); InterlockedExchangeAdd(&mdy, dy); }
int gnome_freecam_mouse(LONG dx, LONG dy) { if (!mode) return 0; add_motion(dx, dy); return 1; }
/* The game's messages (probe_input.c's DispatchMessageA): 1 = swallowed. */
int gnome_freecam_message(const MSG *m) {
    if (!gnome_freecam_enabled() || !m) return 0;
    UINT k = m->message;
    if (k == WM_KEYDOWN || k == WM_KEYUP || k == WM_SYSKEYDOWN || k == WM_SYSKEYUP) {
        int vk = (int)m->wParam & 0xFF, down = k == WM_KEYDOWN || k == WM_SYSKEYDOWN, repeat = (m->lParam >> 30) & 1;
        if (vk == VK_F7 || vk == VK_F8) { if (down && !repeat) InterlockedExchange(vk == VK_F7 ? &req_photo : &req_spec, 1); return 1; }
        if (!mode) return 0;
        if (down && !repeat) {
            if (vk == VK_F5) { InterlockedExchange(&req_shot, 1); if (trace) { fprintf(stderr, "[freecam] F5\n"); fflush(stderr); } }
            else if (vk == VK_ESCAPE) InterlockedExchange(&req_leave, 1);
            else if (mode == 2 && vk == VK_SPACE) InterlockedExchange(&req_next, 1);
            else if (mode == 2 && vk == VK_BACK) InterlockedExchange(&req_free, 1);
            else if (mode == 2 && vk == VK_TAB) InterlockedExchange(&req_board, 1);
        }
        return 1;
    }
    if (!mode) return 0;
    if (k == WM_APP + 0x49) { add_motion((LONG)(INT_PTR)m->wParam, (LONG)m->lParam); return 1; }
    if ((k >= WM_KEYFIRST && k <= WM_KEYLAST) || (k >= WM_MOUSEFIRST && k <= WM_MOUSELAST)) return 1;
    return 0;
}
/* The game's GetKeyState / GetAsyncKeyState: nothing is held while watching; F7/F8 never. */
int gnome_freecam_blocks_key(int vk) { return gnome_freecam_enabled() && (mode || vk == VK_F7 || vk == VK_F8); }

/* Raw mouse for the camera when MechWarrior-style controls (which own raw input otherwise) are off;
   the pointer is held at the picture's centre while a mode is on. */
static HWND game_view(void) {
    if (view_hwnd && IsWindow(view_hwnd)) return view_hwnd;
    HWND h = FindWindowA("VIEW_CLASS", NULL); DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid);
    return view_hwnd = h && pid == GetCurrentProcessId() ? h : NULL;
}
static LRESULT CALLBACK raw_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INPUT && mode) {
        RAWINPUT ri; UINT size = sizeof ri;
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1 && ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            add_motion(ri.data.mouse.lLastX, ri.data.mouse.lLastY);
    }
    return DefWindowProcA(h, m, w, l);
}
static DWORD WINAPI input_thread(void *unused) {
    (void)unused; HWND sink = NULL;
    if (!gnome_mouselook_on()) {
        WNDCLASSA wc = {0}; wc.lpfnWndProc = raw_proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "GNomeFreeCam";
        RegisterClassA(&wc);
        sink = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
        RAWINPUTDEVICE rid = {1, 2, RIDEV_INPUTSINK, sink};
        if (!sink || !RegisterRawInputDevices(&rid, 1, sizeof rid)) fprintf(stderr, "[freecam] raw mouse input unavailable (%lu)\n", GetLastError());
    }
    int held = 0;
    for (;;) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        HWND v = game_view();
        int want = mode && v && !gnome_probe_isolated() && GetForegroundWindow() == v && !IsIconic(v);
        if (want) {
            RECT r; GetClientRect(v, &r); POINT c = {(r.left + r.right) / 2, (r.top + r.bottom) / 2}; ClientToScreen(v, &c);
            RECT clip = {c.x, c.y, c.x + 1, c.y + 1}, have;
            if (!GetClipCursor(&have) || !EqualRect(&have, &clip)) ClipCursor(&clip);
        } else if (held) ClipCursor(NULL);
        held = want;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
    return 0;
}

/* ---- the mode itself: service tick (main.c), the game thread between frames ---- */
static void timers_pause(int on) { uint32_t a = (uint32_t)on; guest(0x10021E7Bu, 1, &a); }
static void leave(const char *why) {
    if (!mode) return;
    if (paused_timers) timers_pause(0);
    paused_timers = 0; frozen = 0; mode = 0; follow = 0; picture_ok = 0; overlay_on = 0;
    fprintf(stderr, "[freecam] off (%s)\n", why); fflush(stderr);
}
/* the test follows the unit nearest the player's own (that one is the view object and is not drawn) */
static void test_pick(void) {
    uint32_t me = object(G(973)), n, arr = list_ids(&n); float best = 1e9f; test_unit = G(973);
    if (!me) return;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id = MEM32(arr + 4u + 4u * i), o = object(id); if (!o || o == me) continue;
        int32_t cls = prop(o, 0); if (cls < 100 || cls >= 300) continue;
        float cx = test_at_on ? test_at[0] : *fv(me + 0x0C), cz = test_at_on ? test_at[1] : *fv(me + 0x14);
        float dx = *fv(o + 0x0C) - cx, dz = *fv(o + 0x14) - cz, d = dx * dx + dz * dz;
        if (d < best) { best = d; test_unit = id; }
    }
    uint32_t o = object(test_unit);
    fprintf(stderr, "[freecam] test follows unit %u class %d at %.2f %.2f %.2f\n", test_unit, o ? prop(o, 0) : -1, o ? *fv(o + 0x0C) : 0, o ? *fv(o + 0x10) : 0, o ? *fv(o + 0x14) : 0); fflush(stderr);
}
static void follow_step(int dir) {
    int32_t ids[8]; int n = players(ids);
    if (!n) { follow = 0; fprintf(stderr, "[freecam] nobody to follow\n"); fflush(stderr); return; }
    int at = -1; for (int i = 0; i < n; i++) if (follow && ids[i] == follow_owner) at = i;
    at = at < 0 ? 0 : (at + dir + n) % n;
    follow = 1; follow_owner = ids[at]; orbit_yaw = 0; orbit_pitch = -0.30f;
    char name[32] = ""; gnome_spectate_name(follow_owner, name, sizeof name);
    uint32_t u = player_unit(follow_owner);
    fprintf(stderr, "[freecam] following player %d (%s), unit class %d at %.1f %.1f %.1f (%d players with units)\n", follow_owner, name, u ? prop(u, 0) : -1,
            u ? *fv(u + 0x0C) : 0, u ? *fv(u + 0x10) : 0, u ? *fv(u + 0x14) : 0, n);
    fflush(stderr);
}
void gnome_freecam_tick(void) {
    if (!gnome_freecam_enabled() || !RT()) return;
    int16_t st = STATE();
    int mission = (st == 1 || st == 3) && MEM32(0x1013CFB0u) && CAMERA();
    if (mode && !mission) { leave("left play"); return; }
    if (mode && (req_shot || gpu3d_shot_pending())) return;     /* a screenshot still to take: leave after it */
    if (InterlockedExchange(&req_leave, 0)) { leave("Esc"); return; }
    int photo = InterlockedExchange(&req_photo, 0), spec = InterlockedExchange(&req_spec, 0);
    if (photo || spec) {
        int want = photo ? 1 : 2;
        if (mode == want) { leave(photo ? "F7" : "F8"); return; }
        if (!mission) { fprintf(stderr, "[freecam] %s: not in a mission\n", photo ? "F7" : "F8"); fflush(stderr); return; }
        if (want == 2 && !G(982) && !test_spec()) { fprintf(stderr, "[freecam] F8: spectating is for network games\n"); fflush(stderr); return; }
        if (!mode) need_pose = 1;
        entered_at = (LONG)GetTickCount();
        if (mode && want == 1) follow = 0;                     /* spectator -> photo keeps the camera where it is */
        mode = want;
        if (!G(982) && want == 1 && !frozen) { frozen = 1; if (!MEM8(RT() + 0x94CFu)) { timers_pause(1); paused_timers = 1; } }
        fprintf(stderr, "[freecam] %s (%s, %s renderer)%s\n", want == 1 ? "photo mode" : "spectator", G(982) ? "network game" : "single player",
                gnome_gpu_live_on() ? "Hardware 3D" : "Original", frozen ? ": world frozen" : ""); fflush(stderr);
        static int thread; if (!thread) { thread = 1; HANDLE t = CreateThread(NULL, 0, input_thread, NULL, 0, NULL); if (t) CloseHandle(t); }
    }
    if (!mode) return;
    if (InterlockedExchange(&req_next, 0)) {
        if (test_spec() && !G(982)) {
            if (!follow) { test_pick(); follow = 1; follow_owner = -7; orbit_yaw = test_yaw * PI / 180; orbit_pitch = test_pitch * PI / 180; follow_dist = test_dist; }
            else orbit_yaw += PI / 4;
            fprintf(stderr, "[freecam] test orbit yaw %.0f pitch %.0f dist %.1f\n", orbit_yaw * 180 / PI, orbit_pitch * 180 / PI, follow_dist); fflush(stderr);
        } else follow_step(1);
    }
    if (InterlockedExchange(&req_free, 0) && follow) { follow = 0; need_pose = 0; fprintf(stderr, "[freecam] free camera\n"); fflush(stderr); }
    if (InterlockedExchange(&req_board, 0)) board_on = !board_on;
    if (mode == 2) {
        char label[96], name[32] = "";
        if (follow) { if (!gnome_spectate_name(follow_owner, name, sizeof name)) _snprintf(name, sizeof name, "player %d", follow_owner); _snprintf(label, sizeof label, "SPECTATING  %s   Space next  Bksp free  Tab board", name); }
        else _snprintf(label, sizeof label, "SPECTATING  free camera   Space follow  Tab board");
        label[sizeof label - 1] = 0;
        build_overlay(board_on ? gnome_spectate_board() : NULL, label);
    } else {                                                   /* photo mode: a hint for a few seconds, never in a picture */
        DWORD now = GetTickCount(), sv = (DWORD)saved_at;
        if (sv && now - sv < 2500) { char l[MAX_PATH + 16]; _snprintf(l, sizeof l, "SAVED  %s", saved_dir); l[sizeof l - 1] = 0; build_overlay(NULL, l); }
        else if (now - (DWORD)entered_at < 6000) build_overlay(NULL, "PHOTO MODE   mouse+WASD/QE fly  Shift fast  F5 save  F7 back");
        else overlay_on = 0;
    }
}
