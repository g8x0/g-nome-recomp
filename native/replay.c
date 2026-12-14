/* Kill-cam and match replays.

   Is the game deterministic from its inputs? No (measured, session 4: two identical scripted runs share
   3 of ~680 gameplay draw CRCs). Every unit's update script runs on real elapsed time (RENDER's frame loop
   0x10129856 passes each object the ms since its last update, capped at 250), the AI and the network
   update on timeGetTime, Random() is reseeded from the network (2078: Srand(NetDPGetSeed())), and a
   network game's state arrives as DirectPlay messages whose timing is the network's. Replaying inputs
   would drift within a second. So this records what was SHOWN, not what was decided.

   What is recorded (20 times a second, while a mission draws): for every object in RENDER's object array
   (0x10140264, count 0x10140268) that has a model (+0x98) and an update script (behaviour 0 type 6 at
   +0xEC: units, pilots, shots, wrecks, explosions; terrain, buildings and trees never move), its id (+4),
   position (+0x0C), flags (+0x54) and the RenderWare modelling matrix of every clump in its model's
   hierarchy (root = model +0x10, children through RwGetFirstChildClump / RwGetNextClump, matrices through
   RwGetClumpMatrix + RwGetMatrixElements). That covers position and heading (the object's root clump,
   written from the object's at/right/up rows by 0x10104E10), torso twist and gun pitch (sub-clumps
   turned by RotateSubClump) and walking animation (keyframe matrices, 0x10106085) without knowing what
   any property means. A ring of up to 25 s is kept (about 25 MB, allocated when a mission first draws).

   How it is shown: RENDER draws a frame in 0x10106446, which starts with RwBeginCameraUpdate on the main
   camera (ctx+0x20 = MEM32(0x1013CF58)) and ends with RwEndCameraUpdate; both are already wrapped
   (graphics.c gnome_begin_camera / gnome_end_camera). While a replay plays, just before the main camera's
   begin: the recorded matrices (blended between the two samples around the replay time) replace the
   live ones, objects that were not there are hidden for this draw (flag 0x100, which the draw pass
   skips), positions are set so the far-to-near sort is right, and the camera is placed; after the end
   everything is put back exactly. The game itself never sees any of it: the simulation, the scripts and
   the network keep running live underneath, so a replay cannot change a match (nothing goes on the
   wire, nothing is decided from it). Works on both renderers (the GPU path draws what RW transforms).

   Kill-cam: when the player's own unit is killed (2078 -> 5988, campaign or network), the last 8 s
   before the fatal hit are shown from behind the killer's shoulder, looking at the player's unit, when
   the killer is known (the owner of the last shot that hit the player's unit, script 1709, within 10 s),
   else from a camera circling the player's unit. Space skips it. Then the live view comes back and the
   1997 death sequence (explosion, MISSION FAILED / respawn) runs as before.
   GNOME_KILLCAM=0 turns it off. GNOME_KILLCAM_VIEW=orbit always circles; =seat rides in the killer's
   own seat (the clump its camera rides, property 10, at property 56 / 20 eye height, what AttachCamera
   gives a player). GNOME_KILLCAM_SECONDS (3-15, default 8).

   GNOME_TEST_DIE=N[,M...] (tests only): N s into a mission the player's own unit is destroyed through
   the game's kill script 2078(G973, -1, 0); the nearest other vehicle is recorded as the attacker.
   GNOME_TRACE_REPLAY=1 logs recording sizes and the state around a death. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "env.h"
#include "recomp_types.h"
#include "recomp_trace.h"

const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */
void sub_1001FCFE(void);                        /* RTLIB32 run script(id) */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP() MEM32(RT() + 0x35CFu)
#define CTX 0x1013CF38u
#define STATE() ((int16_t)MEM16(0x1013CF40u))
#define OBJ_ARRAY MEM32(0x10140264u)
#define OBJ_COUNT ((int32_t)MEM32(0x10140268u))
#define MAIN_CAMERA MEM32(0x1013CF58u)

/* RENDER.R32's RenderWare entry points (pointers filled by GetProcAddress, 0x10125193) */
#define RwCreateMatrix        0x101412B8u
#define RwGetClumpMatrix      0x10141480u
#define RwGetClumpLTM         0x10141474u
#define RwGetMatrixElements   0x10141544u
#define RwSetMatrixElements   0x101418A4u
#define RwTransformClump      0x101419DCu
#define RwTransformCamera     0x101419D4u
#define RwGetCameraLTM        0x10141420u
#define RwGetFirstChildClump  0x101414E0u
#define RwGetNextClump        0x1014154Cu
#define RwSetCameraPosition   0x101417D8u
#define RwSetCameraLookAt     0x101417CCu
#define RwSetCameraLookUp     0x101417D0u
#define RwGetCameraPosition   0x10141434u
#define rwREPLACE 1u

static int cfg = -1, cfg_view, cfg_secs = 8, trace;          /* view: 0 behind the killer, 1 the killer's seat, 2 circling */
static void config(void) {
    if (cfg >= 0) return;
    const char *e = getenv("GNOME_KILLCAM"); cfg = !(e && *e == '0');
    e = getenv("GNOME_KILLCAM_VIEW"); cfg_view = !e ? 0 : !_stricmp(e, "orbit") ? 2 : !_stricmp(e, "seat") ? 1 : 0;
    e = getenv("GNOME_KILLCAM_SECONDS"); if (e && *e) { cfg_secs = atoi(e); if (cfg_secs < 3) cfg_secs = 3; if (cfg_secs > 15) cfg_secs = 15; }
    e = getenv("GNOME_TRACE_REPLAY"); trace = e && atoi(e);
}

/* ---- guest calls ---- */
static uint32_t gaddr(const void *p) { return (uint32_t)((uintptr_t)p - (uintptr_t)g_mem_base); }
static uint32_t gcall(uint32_t va, int argc, const uint32_t *argv) {
    recomp_func_t fn = recomp_resolve(va);
    if (!fn) return 0;
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 0x40;                                              /* clear of the caller's red zone */
    for (int i = argc - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = argv[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;                               /* return address: the callee's ret pops it */
    fn();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}
static uint32_t rw(uint32_t slot, int argc, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    uint32_t v[5] = { a, b, c, d, e }; uint32_t fn = MEM32(slot);
    return fn ? gcall(fn, argc, v) : 0;
}
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float *fl(uint32_t o, uint32_t off) { return (float *)ADDR(o + off); }

static uint32_t object(uint32_t id) {                           /* as collide.c / smartai.c */
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static uint32_t prop_at(uint32_t o, uint32_t p) { return o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p; }
static int32_t prop(uint32_t o, uint32_t p) { return (int32_t)MEM32(prop_at(o, p)); }

/* ---- the recording ---- */
typedef struct { float m[16]; } mat_t;
typedef struct { uint32_t clump; mat_t m; } crec_t;
typedef struct { uint32_t obj, id, model, flags; float pos[3]; uint32_t c0; uint16_t nc; int16_t cls; } orec_t;
typedef struct { DWORD t; uint32_t o0, no; uint32_t player; float cam[3]; } frec_t;
#define FRAMES 512u                                             /* 25.6 s at 20 Hz */
#define OBJS (1u << 16)                                         /* ~250 objects a frame for 25 s */
#define CLUMPS (1u << 18)                                       /* ~500 clumps a frame for 25 s; more only shortens the ring */
static frec_t *frames; static orec_t *objs; static crec_t *clumps;
static uint32_t nf, no, nc;                                     /* written so far (monotonic) */
static uint32_t mat_a, mat_b;                                   /* two RwMatrix4d the guest made for us */
static float elem[16];                                          /* RwGetMatrixElements / RwSetMatrixElements buffer */
static uint32_t rec_mission;                                    /* the object array this recording belongs to */

static int frame_ok(uint32_t f) {                               /* still whole in the rings */
    if (nf - f > FRAMES || f >= nf) return 0;
    const frec_t *F = &frames[f % FRAMES];
    if (no - F->o0 > OBJS) return 0;
    if (F->no && nc - objs[F->o0 % OBJS].c0 > CLUMPS) return 0;
    return 1;
}
static int matrices(void) {
    if (!mat_a) { mat_a = rw(RwCreateMatrix, 0, 0, 0, 0, 0, 0); mat_b = rw(RwCreateMatrix, 0, 0, 0, 0, 0, 0); }
    return mat_a && mat_b;
}
static void get_clump(uint32_t clump, mat_t *m) {
    rw(RwGetClumpMatrix, 2, clump, mat_a, 0, 0, 0);
    rw(RwGetMatrixElements, 2, mat_a, gaddr(elem), 0, 0, 0);
    memcpy(m->m, elem, sizeof elem);
}
static void set_clump(uint32_t clump, const mat_t *m) {
    memcpy(elem, m->m, sizeof elem);
    rw(RwSetMatrixElements, 2, mat_a, gaddr(elem), 0, 0, 0);
    rw(RwTransformClump, 3, clump, mat_a, rwREPLACE, 0, 0);
}
/* every clump of a hierarchy, root first, depth first */
static int walk(uint32_t root, uint32_t *out, int max) {
    int n = 0, sp = 0; uint32_t stack[64];
    if (!root) return 0;
    stack[sp++] = root;
    while (sp && n < max) {
        uint32_t c = stack[--sp];
        out[n++] = c;
        uint32_t kids[32]; int k = 0;
        for (uint32_t ch = rw(RwGetFirstChildClump, 1, c, 0, 0, 0, 0); ch && k < 32; ch = rw(RwGetNextClump, 1, ch, 0, 0, 0, 0)) kids[k++] = ch;
        while (k && sp < 64) stack[sp++] = kids[--k];
    }
    return n;
}
static int recordable(uint32_t o) { return o && MEM32(o + 0x98u) && MEM32(MEM32(o + 0x98u) + 0x10u) && MEM32(o + 0xECu) == 6; }

static void record(DWORD now) {
    if (!frames) {
        frames = calloc(FRAMES, sizeof *frames); objs = calloc(OBJS, sizeof *objs); clumps = calloc(CLUMPS, sizeof *clumps);
        if (!frames || !objs || !clumps) { cfg = 0; return; }
    }
    if (!matrices()) return;
    frec_t *F = &frames[nf % FRAMES];
    F->t = now; F->o0 = no; F->no = 0; F->player = G(973);
    rw(RwGetCameraPosition, 2, MAIN_CAMERA, gaddr(elem), 0, 0, 0); memcpy(F->cam, elem, 12);
    int32_t count = OBJ_COUNT; uint32_t arr = OBJ_ARRAY;
    for (int32_t i = 0; i < count && i < 4096; i++) {
        uint32_t o = MEM32(arr + 4u * (uint32_t)i);
        if (!recordable(o)) continue;
        orec_t *R = &objs[no % OBJS];
        R->obj = o; R->id = MEM32(o + 4u); R->model = MEM32(o + 0x98u); R->flags = MEM32(o + 0x54u);
        R->pos[0] = *fl(o, 0x0C); R->pos[1] = *fl(o, 0x10); R->pos[2] = *fl(o, 0x14);
        R->cls = (int16_t)prop(o, 0);
        uint32_t list[64]; int n = walk(MEM32(R->model + 0x10u), list, 64);
        R->c0 = nc; R->nc = (uint16_t)n;
        for (int k = 0; k < n; k++) { crec_t *C = &clumps[nc % CLUMPS]; C->clump = list[k]; get_clump(list[k], &C->m); nc++; }
        no++; F->no++;
    }
    nf++;
    if (trace) { static DWORD next; if ((int32_t)(now - next) >= 0) { next = now + 5000;
        fprintf(stderr, "[replay] recording: frame %u, %u objects, %u clumps this frame; ring %u objs %u clumps\n", nf, F->no, nc - objs[F->o0 % OBJS].c0, no, nc); fflush(stderr); } }
}

/* the frame at or before t (and the one after, for blending) */
static int find_frames(DWORD t, uint32_t *a, uint32_t *b, float *k) {
    if (!nf) return 0;
    uint32_t lo = nf > FRAMES ? nf - FRAMES + 1 : 0;
    for (uint32_t f = nf; f-- > lo;) {
        if (!frame_ok(f)) return 0;
        if ((int32_t)(frames[f % FRAMES].t - t) <= 0) {
            *a = f; *b = f + 1 < nf ? f + 1 : f;
            DWORD ta = frames[f % FRAMES].t, tb = frames[*b % FRAMES].t;
            *k = tb > ta ? (float)(t - ta) / (float)(tb - ta) : 0.0f; if (*k > 1) *k = 1;
            return 1;
        }
    }
    return 0;
}

/* ---- playback ---- */
typedef struct { uint32_t clump; mat_t m; } csave_t;
typedef struct { uint32_t obj; float pos[3]; uint32_t flags; } osave_t;
static csave_t csave[8192]; static int ncsave;
static osave_t osave[4096]; static int nosave;
static int applied;
static float saved_cpos[3]; static mat_t saved_cam; static int cam_saved;

typedef struct {
    int on; DWORD from, until, started; DWORD t0;                /* recording time t0 plays at started */
    uint32_t victim, killer; int view; float spot[3], radius;
} play_t;
static play_t P;

static uint32_t hash_set[8192];
static void set_clear(void) { memset(hash_set, 0, sizeof hash_set); }
static void set_add(uint32_t v) { uint32_t h = (v >> 2) * 2654435761u >> 19; while (hash_set[h & 8191] && hash_set[h & 8191] != v) h++; hash_set[h & 8191] = v; }
static int set_has(uint32_t v) { uint32_t h = (v >> 2) * 2654435761u >> 19; for (int i = 0; i < 8192; i++, h++) { uint32_t s = hash_set[h & 8191]; if (!s) return 0; if (s == v) return 1; } return 0; }

static void hide(uint32_t o) {
    if (nosave >= 4096) return;
    osave_t *s = &osave[nosave++]; s->obj = o; s->flags = MEM32(o + 0x54u); memcpy(s->pos, fl(o, 0x0C), 12);
    MEM32(o + 0x54u) |= 0x100u;
}

/* The camera's matrix has the objects' layout (measured: RwGetCameraLTM in the cockpit equals the unit's rows):
   row 0 right = up x at, row 1 up, row 2 at (the view direction), row 3 position. */
static void put_camera(const float eye[3], const float at[3]) {
    float d[3] = { at[0] - eye[0], at[1] - eye[1], at[2] - eye[2] };
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1e-4f) return;
    for (int i = 0; i < 3; i++) d[i] /= l;
    float up[3] = { -d[0] * d[1], 1.0f - d[1] * d[1], -d[2] * d[1] }, ul = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (ul < 1e-4f) return;
    for (int i = 0; i < 3; i++) up[i] /= ul;
    float r[3] = { up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0] };
    float m[16] = { r[0], r[1], r[2], 0, up[0], up[1], up[2], 0, d[0], d[1], d[2], 0, eye[0], eye[1], eye[2], 1 };
    memcpy(elem, m, sizeof m);
    rw(RwSetMatrixElements, 2, mat_b, gaddr(elem), 0, 0, 0);
    rw(RwTransformCamera, 3, MAIN_CAMERA, mat_b, rwREPLACE, 0, 0);
}

/* The killer's seat: RENDER's own camera placement (0x10106198) on the killer's camera clump. */
static int killer_camera(uint32_t ko) {
    uint32_t model = MEM32(ko + 0x98u); if (!model) return 0;
    int32_t ci = prop(ko, 10); if (ci < 0 || ci > 31) ci = 0;
    uint32_t clump = MEM32(model + 0x10u + 4u * (uint32_t)ci); if (!clump) return 0;
    float scale = *fl(CTX, 0xB4); if (scale == 0) scale = 1;
    uint32_t keep[6] = { MEM32(CTX + 0x6Cu), MEM32(CTX + 0x7Cu), MEM32(CTX + 0x80u), MEM32(CTX + 0x84u), MEM32(CTX + 0xACu), MEM32(CTX + 0xB0u) };
    float eye = (float)(prop(ko, 56) / 20) / scale;
    MEM32(CTX + 0x6Cu) = clump; *fl(CTX, 0x7C) = 0; *fl(CTX, 0x80) = eye; *fl(CTX, 0x84) = 0; MEM32(CTX + 0xACu) = 0; MEM32(CTX + 0xB0u) = 0;
    gcall(0x10106198u, 0, NULL);
    MEM32(CTX + 0x6Cu) = keep[0]; MEM32(CTX + 0x7Cu) = keep[1]; MEM32(CTX + 0x80u) = keep[2]; MEM32(CTX + 0x84u) = keep[3]; MEM32(CTX + 0xACu) = keep[4]; MEM32(CTX + 0xB0u) = keep[5];
    return 1;
}

static void apply(DWORD now) {
    uint32_t fa, fb; float k;
    DWORD t = P.t0 + (now - P.started);
    if (!find_frames(t, &fa, &fb, &k)) { if (trace) { fprintf(stderr, "[replay] no recorded frame for %lu\n", (unsigned long)t); fflush(stderr); } return; }
    const frec_t *A = &frames[fa % FRAMES], *B = &frames[fb % FRAMES];
    ncsave = nosave = 0; applied = 1;
    /* Objects are matched by id: a unit's object can be made anew under the same id (the player's dying unit
       is), and clumps are matched by their place in the current model's hierarchy, never by a recorded
       pointer (that model may be gone). */
    int32_t count = OBJ_COUNT; uint32_t arr = OBJ_ARRAY;
    static uint32_t live[4096]; int nlive = 0;
    for (int32_t i = 0; i < count && i < 4096; i++) { uint32_t o = MEM32(arr + 4u * (uint32_t)i); if (o) live[nlive++] = o; }
    set_clear();
    for (uint32_t i = 0; i < A->no; i++) set_add(objs[(A->o0 + i) % OBJS].id * 4u + 4u);
    for (int i = 0; i < nlive; i++)                                  /* not there yet: a later shot, the respawned unit */
        if (recordable(live[i]) && !set_has(MEM32(live[i] + 4u) * 4u + 4u)) hide(live[i]);
    set_clear();
    for (int i = 0; i < nlive; i++) set_add(live[i]);
    uint32_t pov = 0, bi = 0; float kpos[3] = { 0, 0, 0 };
    for (uint32_t i = 0; i < A->no; i++) {
        const orec_t *R = &objs[(A->o0 + i) % OBJS];
        uint32_t o = object(R->id);
        if (!o || !set_has(o) || MEM32(o + 4u) != R->id || !MEM32(o + 0x98u)) continue;   /* gone since */
        const orec_t *S = NULL;                                       /* the same object in B */
        for (uint32_t j = 0; j < B->no && !S; j++) { const orec_t *Q = &objs[(B->o0 + (bi + j) % B->no) % OBJS]; if (Q->id == R->id && Q->nc == R->nc) { S = Q; bi = (bi + j + 1) % B->no; } }
        if (nosave >= 4096) break;
        osave_t *sv = &osave[nosave++]; sv->obj = o; sv->flags = MEM32(o + 0x54u); memcpy(sv->pos, fl(o, 0x0C), 12);
        uint32_t fl54 = (MEM32(o + 0x54u) & ~0x100u) | (R->flags & 0x100u);
        if (R->id == P.victim) fl54 &= ~0x100u;                        /* the player's own unit: seen from outside */
        if (R->id == P.killer) { pov = o; memcpy(kpos, fl(o, 0x0C), 12); if (P.view == 1) fl54 |= 0x100u; } /* seat: the camera is inside it */
        MEM32(o + 0x54u) = fl54;
        for (int c = 0; c < 3; c++) fl(o, 0x0C)[c] = S ? R->pos[c] + (S->pos[c] - R->pos[c]) * k : R->pos[c];
        uint32_t list[64]; int n = walk(MEM32(MEM32(o + 0x98u) + 0x10u), list, 64);
        if (n != R->nc) n = n && R->nc ? 1 : 0;                      /* another model now: place its root only */
        if (trace && R->id == P.victim) { static DWORD nx; if ((int32_t)(now - nx) >= 0) { nx = now + 1000;
            fprintf(stderr, "[killcam] victim %u: object %08X (recorded %08X), %d of %u clumps placed, at %.2f %.2f %.2f, replay t %lu\n", R->id, o, R->obj, n, R->nc, R->pos[0], R->pos[1], R->pos[2], (unsigned long)(t - P.t0)); fflush(stderr); } }
        for (int c = 0; c < n && ncsave < 8192; c++) {
            const crec_t *C = &clumps[(R->c0 + c) % CLUMPS], *D = S ? &clumps[(S->c0 + c) % CLUMPS] : NULL;
            csave_t *cs = &csave[ncsave++]; cs->clump = list[c]; get_clump(list[c], &cs->m);
            mat_t m = C->m;
            if (D) for (int e = 0; e < 16; e++) m.m[e] += (D->m.m[e] - C->m.m[e]) * k;
            set_clump(list[c], &m);
        }
    }
    /* the camera */
    rw(RwGetCameraLTM, 2, MAIN_CAMERA, mat_b, 0, 0, 0); rw(RwGetMatrixElements, 2, mat_b, gaddr(elem), 0, 0, 0); memcpy(saved_cam.m, elem, sizeof elem); cam_saved = 1;
    memcpy(saved_cpos, fl(CTX, 0x94), 12);
    float spot[3] = { P.spot[0], P.spot[1], P.spot[2] };
    for (uint32_t i = 0; i < A->no; i++) { const orec_t *R = &objs[(A->o0 + i) % OBJS]; if (R->id == P.victim) { memcpy(spot, R->pos, 12); break; } }
    float dx = spot[0] - kpos[0], dz = spot[2] - kpos[2], dl = sqrtf(dx * dx + dz * dz);
    if (P.view == 1 && pov && killer_camera(pov)) {
    } else if (P.view == 0 && pov && dl > 0.5f) {
        /* behind the killer's shoulder, looking at the player's unit: both are always in the picture */
        float kr = *fl(pov, 0x58); if (kr < 0.5f) kr = 0.5f; if (kr > 6.0f) kr = 6.0f;
        float back = kr * 2.5f + 1.5f;
        float side = kr * 1.3f + 0.5f;                                /* over the right shoulder, not through the body */
        float eye[3] = { kpos[0] - dx / dl * back - dz / dl * side, kpos[1] + kr * 1.6f + 0.6f, kpos[2] - dz / dl * back + dx / dl * side };
        float at[3] = { spot[0], spot[1] + P.radius * 0.1f, spot[2] };
        put_camera(eye, at);
        rw(RwGetCameraPosition, 2, MAIN_CAMERA, CTX + 0x94u, 0, 0, 0);
    } else {
        float ang = (float)(now - P.started) * 0.00045f + 0.6f, r = P.radius;
        float eye[3] = { spot[0] + r * sinf(ang), spot[1] + r * 0.45f + 0.4f, spot[2] + r * cosf(ang) };
        float at[3] = { spot[0], spot[1] + r * 0.08f, spot[2] };
        put_camera(eye, at);
        rw(RwGetCameraPosition, 2, MAIN_CAMERA, CTX + 0x94u, 0, 0, 0);
    }
}
static void unapply(void) {
    if (!applied) return;
    applied = 0;
    for (int i = ncsave; i-- > 0;) set_clump(csave[i].clump, &csave[i].m);
    for (int i = nosave; i-- > 0;) { MEM32(osave[i].obj + 0x54u) = osave[i].flags; memcpy(fl(osave[i].obj, 0x0C), osave[i].pos, 12); }
    if (cam_saved) { memcpy(elem, saved_cam.m, sizeof elem); rw(RwSetMatrixElements, 2, mat_b, gaddr(elem), 0, 0, 0); rw(RwTransformCamera, 3, MAIN_CAMERA, mat_b, rwREPLACE, 0, 0); memcpy(fl(CTX, 0x94), saved_cpos, 12); cam_saved = 0; }
}

/* ---- deaths ----
   1997's death sequence (2078 -> 2242 -> 2243, the player's unit only): the dead unit becomes G1826, G973 a
   stand-in object at the spot, the external camera G1820 circles it, and timer 8 runs 2244 every 15 ms:
   G1823 counts down (30 steps for a pilot, 50 for a vehicle), at G1823 == G1824 the unit explodes
   (2278), and when it reaches 0 G973 = 0 and 2250 ends the life (campaign: mission over; network: the
   respawn screen). The kill-cam starts with that sequence's first step and holds it (G1823 + 1 per run)
   while it plays, so the dead unit is still whole in the world (2278's ExplodeModel replaces it); then
   the 1997 sequence runs as before: explosion, circling camera, end.
   A network pilot has no such sequence: 2078 makes a new pilot at once (G973 changes, G972 stays the
   cockpit view), so the kill-cam starts at once, at most 4 s long, as the new unit is already in play
   (its cockpit art frames the picture). Any other death without 2244 plays 4 s after the kill path. */
static uint32_t last_hit_by; static DWORD last_hit_at;          /* the unit whose shot last hit the player's unit */
static uint32_t pend_victim; static int32_t pend_killer;         /* 2078 entered for the player's unit */
static DWORD death_at; static uint32_t dead_unit, dead_killer; static float dead_spot[3], dead_radius;
static int shown_for_death, dead_instant;                       /* this death's kill-cam has started; no death sequence */

static void start(DWORD now);
void gnome_replay_script(uint32_t id) {
    config();
    if (!cfg || !RT()) return;
    uint32_t fp = FP();
    if (trace) { static DWORD until; static uint32_t seen[512]; static int ns;
      if (id == 2078 && MEM32(fp) == G(973)) { until = timeGetTime() + 6000; ns = 0; }
      if (until && (int32_t)(timeGetTime() - until) < 0) { int k = 0; while (k < ns && seen[k] != id) k++;
        if (k == ns && ns < 512) { seen[ns++] = id; fprintf(stderr, "[killcam-trace] script %u (L0 %u L1 %d) at %lu, G973 %u, G1823 %d, state %d\n", id, MEM32(fp), (int32_t)MEM32(fp - 4), (unsigned long)timeGetTime(), G(973), (int32_t)G(1823), STATE()); fflush(stderr); } } }
    if (id == 1709) {                                           /* damage(target, part, shot) */
        uint32_t target = MEM32(fp), so = object(MEM32(fp - 8)), me = G(973);
        if (target && target == me && so) { uint32_t owner = (uint32_t)prop(so, 42); if (owner && owner != me && object(owner)) { last_hit_by = owner; last_hit_at = timeGetTime(); } }
    } else if (id == 2078) {                                    /* kill(unit, killer player, from network) */
        if (MEM32(fp) && MEM32(fp) == G(973)) { pend_victim = MEM32(fp); pend_killer = (int32_t)MEM32(fp - 4); }
    } else if (id == 5988) {                                    /* 2078's kill path */
        uint32_t unit = MEM32(fp), o = object(unit);
        if (!unit || unit != pend_victim || P.on) return;
        pend_victim = 0;
        {   /* Network games: off unless GNOME_KILLCAM_MP=1. A respawned pilot is live (and can be shot) while the
               replay plays, and a vehicle death would hold the respawn; both are unfair until reworked. */
            static int mp = -1; if (mp < 0) { const char *e = getenv("GNOME_KILLCAM_MP"); mp = e && *e == '1'; }
            if (G(982) && !mp) return;
        }
        const orec_t *last = NULL;                              /* a network kill can remove the object first: its last snapshot */
        for (uint32_t f = nf; f-- > 0 && nf - f <= 4 && !last;) if (frame_ok(f)) { const frec_t *F = &frames[f % FRAMES];
            for (uint32_t i = 0; i < F->no; i++) if (objs[(F->o0 + i) % OBJS].id == unit) { last = &objs[(F->o0 + i) % OBJS]; break; } }
        if (!o && !last) return;
        DWORD now = timeGetTime();
        death_at = now; dead_unit = unit; shown_for_death = 0;
        dead_instant = G(972) != 4;                             /* no 1997 death sequence: a network pilot is respawned at once */
        if (o) { memcpy(dead_spot, fl(o, 0x0C), 12); dead_radius = *fl(o, 0x58); } else { memcpy(dead_spot, last->pos, 12); dead_radius = 1.0f; }
        dead_killer = last_hit_by && now - last_hit_at < 10000 && last_hit_by != unit ? last_hit_by : 0;
        if (!dead_killer && pend_killer > 0) {                  /* a network kill whose shot this copy did not see: the killer's unit */
            int32_t count = OBJ_COUNT; uint32_t arr = OBJ_ARRAY;
            for (int32_t i = 0; i < count && i < 4096 && !dead_killer; i++) {
                uint32_t q = MEM32(arr + 4u * (uint32_t)i);
                if (q && MEM32(q + 0x98u) && prop(q, 0) >= 1 && prop(q, 0) < 200 && prop(q, 77) == pend_killer) dead_killer = MEM32(q + 4u);
            }
        }
        fprintf(stderr, "[killcam] player's unit %u destroyed at %.1f %.1f %.1f (class %d), killer unit %u (player %d)\n", unit, dead_spot[0], dead_spot[1], dead_spot[2], o ? prop(o, 0) : last->cls, dead_killer, pend_killer);
        fflush(stderr);
    } else if (id == 2244 && death_at) {                        /* the 1997 death sequence's step */
        if (!shown_for_death) start(timeGetTime());
        if (P.on) G(1823) = G(1823) + 1;                         /* hold the sequence (and the explosion) until the kill-cam is over */
    }
}

static void stop(const char *why) {
    if (!P.on) return;
    P.on = 0; death_at = 0;
    fprintf(stderr, "[killcam] ended (%s) after %.1f s\n", why, (timeGetTime() - P.started) / 1000.0); fflush(stderr);
}
static void start(DWORD now) {
    extern int gnome_freecam_active(void);
    shown_for_death = 1;
    if (!nf || gnome_freecam_active()) { death_at = 0; return; }   /* photo mode / spectating (freecam.c) owns the camera */
    uint32_t first = nf > FRAMES ? nf - FRAMES + 1 : 0;
    while (first < nf && !frame_ok(first)) first++;
    if (first >= nf) { death_at = 0; return; }
    DWORD end = death_at;                                       /* up to the fatal hit; the 1997 explosion follows live */
    DWORD secs = (DWORD)cfg_secs * 1000u; if (dead_instant && secs > 4000u) secs = 4000u;   /* the new unit is already in play */
    DWORD oldest = frames[first % FRAMES].t, t0 = end - secs;
    if ((int32_t)(t0 - oldest) < 0) t0 = oldest;
    if ((int32_t)(end - t0) < 1500) { death_at = 0; return; }   /* hardly anything recorded */
    memset(&P, 0, sizeof P);
    P.on = 1; P.started = now; P.t0 = t0; P.until = now + (end - t0);
    P.victim = dead_unit; P.killer = dead_killer; P.view = dead_killer ? cfg_view : 2;
    memcpy(P.spot, dead_spot, 12);
    P.radius = dead_radius * 6.0f; if (P.radius < 3.5f) P.radius = 3.5f; if (P.radius > 8.0f) P.radius = 8.0f;
    fprintf(stderr, "[killcam] playing the last %.1f s from %s (killer unit %u, radius %.2f) at %lu\n", (end - t0) / 1000.0, P.view == 2 ? "a camera circling the player's unit" : P.view == 1 ? "the killer's seat" : "behind the killer", P.killer, P.radius, (unsigned long)now); fflush(stderr);
}

/* GNOME_TEST_DIE (tests only) */
static void test_die(DWORD now) {
    static int armed = -1, n, k; static DWORD at[8], play_from;
    if (armed < 0) {
        const char *e = gnome_test_env("GNOME_TEST_DIE");
        while (e && *e && n < 8) { int v = atoi(e); if (v > 0) at[n++] = (DWORD)v * 1000u; e = strchr(e, ','); if (e) e++; }
        armed = n > 0;
    }
    if (!armed) return;
    if (STATE() < 1 || STATE() > 3 || !G(973)) { play_from = 0; return; }
    if (STATE() != 1) return;
    if (!play_from) { play_from = now; fprintf(stderr, "[test-die] mission play from %lu\n", (unsigned long)now); fflush(stderr); return; }
    if (k >= n || now - play_from < at[k]) return;
    k++;
    uint32_t me = G(973), o = object(me);
    if (!o) return;
    float best = 1e30f; uint32_t near_id = 0;
    int32_t count = OBJ_COUNT; uint32_t arr = OBJ_ARRAY;
    for (int32_t i = 0; i < count && i < 4096; i++) {
        uint32_t q = MEM32(arr + 4u * (uint32_t)i);
        if (!q || q == o || !MEM32(q + 0x98u) || prop(q, 0) < 100 || prop(q, 0) >= 200) continue;
        float dx = *fl(q, 0x0C) - *fl(o, 0x0C), dz = *fl(q, 0x14) - *fl(o, 0x14), d = dx * dx + dz * dz;
        if (d < best) { best = d; near_id = MEM32(q + 4u); }
    }
    last_hit_by = near_id; last_hit_at = now;
    fprintf(stderr, "[test-die] destroying the player's unit %u (nearest vehicle %u, %.0f away) at %lu\n", me, near_id, sqrtf(best), (unsigned long)now); fflush(stderr);
    uint32_t rt = RT(), fp = MEM32(rt + 0x35CFu), nfp = fp - 4u * 256u;
    MEM32(nfp) = me; MEM32(nfp - 4) = (uint32_t)-1; MEM32(nfp - 8) = 0;
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    MEM32(rt + 0x35CFu) = nfp;
    g_esp -= 0x40; g_esp -= 4; MEM32(g_esp) = 2078; g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001FCFE();
    MEM32(RT() + 0x35CFu) = fp;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
}

static volatile LONG skip_pressed;
void gnome_replay_tick(void) {
    config();
    if (!RT()) return;
    DWORD now = timeGetTime();
    test_die(now);                                              /* also with the kill-cam off: the 1997 death as a control */
    if (!cfg) return;
    int16_t st = STATE();
    if (st <= 0 || st == 6) { if (P.on) stop("the mission ended"); death_at = 0; pend_victim = 0; skip_pressed = 0; return; }
    if (trace && death_at) {
        static DWORD next; if ((int32_t)(now - next) >= 0) { next = now + 500;
            fprintf(stderr, "[killcam] +%lu ms: state %d G973 %u G972 %u G1823 %d view %08X camclump %08X G1820 %u\n", (unsigned long)(now - death_at), st, G(973), G(972), (int32_t)G(1823), MEM32(CTX + 0x78u), MEM32(CTX + 0x6Cu), G(1820)); fflush(stderr); }
    }
    if (st != 1) return;
    if (death_at && !P.on && !shown_for_death && now - death_at >= (dead_instant ? 0u : 4000u)) start(now);   /* no 1997 death sequence (came) */
    if (P.on) {
        if (InterlockedExchange(&skip_pressed, 0)) stop("skipped");
        else if ((int32_t)(now - P.until) >= 0) stop("done");
    } else skip_pressed = 0;
}
int gnome_replay_active(void) { config(); return cfg; }
/* Space skips a kill-cam (the message never reaches the game while one plays). */
int gnome_replay_message(const MSG *m) {
    if (!P.on || !m) return 0;
    if ((m->message == WM_KEYDOWN || m->message == WM_KEYUP) && m->wParam == VK_SPACE) {
        if (m->message == WM_KEYDOWN) InterlockedExchange(&skip_pressed, 1);
        return 1;
    }
    return 0;
}

/* RwBeginCameraUpdate / RwEndCameraUpdate (graphics.c) */
void gnome_replay_camera_begin(uint32_t camera) {
    config();
    if (!cfg || !RT() || camera != MAIN_CAMERA || STATE() != 3 || !G(973)) return;
    static DWORD last; DWORD now = timeGetTime();
    if (OBJ_ARRAY != rec_mission) { rec_mission = OBJ_ARRAY; nf = no = nc = 0; }   /* a new object array: a new mission */
    if (now - last >= 50) { last = now; record(now);
    }
    if (P.on) { apply(now);
        if (trace) { static DWORD nx; if ((int32_t)(now - nx) >= 0) { nx = now + 1000; extern unsigned gnome_present_index(void);
            fprintf(stderr, "[killcam] drawing: %d objects, %d clumps placed, camera at %.1f %.1f %.1f, G972 %u, present %u, tick %lu\n", nosave, ncsave, *fl(CTX, 0x94), *fl(CTX, 0x98), *fl(CTX, 0x9C), G(972), gnome_present_index(), (unsigned long)GetTickCount()); fflush(stderr); } } }
}
void gnome_replay_camera_end(uint32_t camera) {
    if (applied && camera == MAIN_CAMERA) unapply();
}
