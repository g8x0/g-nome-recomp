#include "env.h"
/* Model modding for the Hardware 3D renderer: export every 3D model the game
   draws, and draw replacement models (any detail, any textures) in their place.

   What a model is here. G-Nome builds everything 3D from RenderWare 2 clumps:
   a mech is a hierarchy of clumps (legs, torso, arms...), a building or a tree
   is one. A clump keeps its vertices in object space (camera-independent) in
   a container at clump+0x88 and its polygons in an array at clump+0x98; its
   placement in the world (local-to-world matrix, LTM) is the 4x4 at clump+0.
   Measured layouts (RWL20.DLL, 1997):
     clump+0x00  4x4 float LTM, rows of 4 (row-vector convention: world = p * M)
     clump+0x88  vertex container: +8 count+8; vertex i (1..count) at
                 +0x0C + (i+7)*0x5C, object position at +0 (RwGetClumpVertex)
     clump+0x94  polygon count;  clump+0x98 -> {count, count, polygon* [count]}
     clump+0x174 parent clump (the hierarchy)
     polygon     +0 material, +4 light level (<<16), +0x10 object normal,
                 +0x2C the original polygon (in clipped copies), +0x34 owner
                 clump, +0x3A sides, +0x3C vertex pointers
     material    +8 colour (solid-light ramp base), +24 mode (bit 0 lit), +28 texture
     camera+0xB0 4x4 world -> view matrix with the view window folded in:
                 (x, y, z) such that screen = viewport size * (x/z, y/z)
   The projection was checked against RenderWare's own projected vertices
   (to 4 significant digits) before anything was built on it.

   Names. A model is named by a 64-bit FNV-1a hash of its geometry: vertex
   positions and polygon vertex lists (not textures, not placement), written
   as 16 hex digits. The same model has the same name in every mission and
   every run, like texture names (texmod.c), and the two never collide in
   meaning: a texture name is its pixels, a model name its shape.

   Export (GNOME_MODEL_EXPORT=1, Companion "Export models"): the first time a
   model is drawn it is written to <user data>\Models\Export\<name>\ as
   model.obj + model.mtl + its textures as PNG (named by their texture-pack
   names), in its own object space, and listed in Models\Export\models.csv.
   A snapshot (Ctrl+Shift+E in a mission, or GNOME_MODEL_SNAPSHOT_AT=<s>)
   writes everything in view, placed in the world, to Models\Export\Snapshots,
   one object per model named by its model name: open it to find which model
   is which.

   Replace (GNOME_MODEL_PACKS, on unless 0; Companion "Model packs"): an .obj
   anywhere under <user data>\Models\Replace whose file name starts with a
   model name is drawn instead of that model, with its .mtl (Kd colour,
   map_Kd texture: any image Windows decodes; alpha below 50% is a hole, as in
   the originals; d below 1 blends). Same object space as the export, so a
   model exported, edited and saved with the same axis settings lines up.
   The game still moves, animates, collides and lights the original: only its
   drawing is replaced. Lighting: the game lights each polygon by a palette
   level; the replacement is lit per vertex from the original's lit polygons
   this frame, by normal direction, so it darkens and fades with distance as
   the original does. Saving into Replace (or Textures\Replace) reloads the
   packs while the game runs. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "native32.h"
#include "gpu3d/gpu3d.h"
#include "texmod.h"
#include "modelmod.h"

extern const char *gnome_user_root(void);

static int inited, export_on, packs_on, trace_on;
static wchar_t root_dir[MAX_PATH], export_dir[MAX_PATH], replace_dir[MAX_PATH];
static HANDLE watch_models, watch_textures;
static DWORD reload_due;

static int readable(uint32_t p, uint32_t n) { return p >= 0x10000 && !IsBadReadPtr((const void *)(uintptr_t)p, n ? n : 1); }
static float realf(uint32_t p) { float f; memcpy(&f, (const void *)(uintptr_t)p, 4); return f; }

/* ------------------------------------------------------------ names */
static uint64_t fnv(uint64_t x, const void *d, size_t n) { const uint8_t *b = d; while (n--) x = (x ^ *b++) * 1099511628211ull; return x; }
static uint32_t vertex_count(uint32_t c) { uint32_t cont = MEM32(c + 0x88); if (!readable(cont, 12)) return 0; uint32_t n = MEM32(cont + 8); return n > 8 && n < 200000 ? n - 8 : 0; }
static uint32_t vertex_addr(uint32_t c, uint32_t i) { return MEM32(c + 0x88) + 0x0C + (i + 7) * 0x5C; }
static int vertex_index(uint32_t c, uint32_t a) { uint32_t cont = MEM32(c + 0x88); int32_t d = (int32_t)(a - cont - 0x0C); if (d < 0 || d % 0x5C) return -1; return d / 0x5C - 7; }
static uint32_t poly_count(uint32_t c) { uint32_t arr = MEM32(c + 0x98), n = MEM32(c + 0x94); if (!readable(arr, 8) || n > 100000 || MEM32(arr) != n || !readable(arr + 8, n * 4)) return 0; return n; }
static uint32_t poly_at(uint32_t c, uint32_t i) { return MEM32(MEM32(c + 0x98) + 8 + i * 4); }

static uint64_t clump_hash(uint32_t c) {
    uint32_t nv = vertex_count(c), np = poly_count(c); if (!nv || !np) return 0;
    if (!readable(vertex_addr(c, 1), nv * 0x5C)) return 0;
    uint64_t x = 14695981039346656037ull; x = fnv(x, &nv, 4); x = fnv(x, &np, 4);
    for (uint32_t i = 1; i <= nv; i++) x = fnv(x, (const void *)(uintptr_t)vertex_addr(c, i), 12);
    for (uint32_t k = 0; k < np; k++) {
        uint32_t p = poly_at(c, k); if (!readable(p, 0x40)) return 0;
        uint32_t n = MEM8(p + 0x3A); if (n < 3 || n > 64 || !readable(p + 0x3C, n * 4)) return 0;
        x = fnv(x, &n, 4);
        for (uint32_t j = 0; j < n; j++) { int32_t v = vertex_index(c, MEM32(p + 0x3C + j * 4)); x = fnv(x, &v, 4); }
    }
    return x ? x : 1;
}

/* Per clump pointer: its name, kept while the clump's containers stay the same
   (clumps are made per mission; a freed one's memory can hold another). */
#define CLUMPS 4096u
typedef struct { uint32_t clump, cont, arr, nv, np; uint64_t hash; int model; int exported; } clump_info;
static clump_info clumps[CLUMPS];
static clump_info *info(uint32_t c) {
    unsigned k = (c >> 4) * 2654435761u & (CLUMPS - 1);
    for (unsigned n = 0; n < CLUMPS; n++, k = (k + 1) & (CLUMPS - 1)) {
        clump_info *e = &clumps[k];
        if (e->clump == c || !e->clump) {
            uint32_t cont = MEM32(c + 0x88), arr = MEM32(c + 0x98), nv = vertex_count(c), np = poly_count(c);
            if (e->clump != c || e->cont != cont || e->arr != arr || e->nv != nv || e->np != np) {
                memset(e, 0, sizeof *e); e->clump = c; e->cont = cont; e->arr = arr; e->nv = nv; e->np = np;
                e->hash = clump_hash(c); e->model = -2;
            }
            return e;
        }
    }
    memset(clumps, 0, sizeof clumps); return info(c); /* full: start over (a long session's freed clumps) */
}

/* ------------------------------------------------------------ guest calls */
/* RwGetClumpVertexUV(clump, index, RwUV*) for the export: RenderWare's own
   reading of its fixed-point UVs (it rounds by 1/256 in a way best not copied). */
static void guest_call(uint32_t va, int n, const uint32_t *args) {
    uint32_t regs[] = {g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_cur_func};
    double fp[8]; memcpy(fp, g_st, sizeof fp); int top = g_fp_top; uint16_t cw = g_fpu_cw;
    native32_call_guest(va, n, args);
    g_eax = regs[0]; g_ebx = regs[1]; g_ecx = regs[2]; g_edx = regs[3]; g_esi = regs[4]; g_edi = regs[5]; g_ebp = regs[6]; g_esp = regs[7];
    g_flag_k = regs[8]; g_flag_a = regs[9]; g_flag_b = regs[10]; g_flag_cf = regs[11]; g_cur_func = regs[12];
    memcpy(g_st, fp, sizeof fp); g_fp_top = top; g_fpu_cw = cw;
}
static void vertex_uv(uint32_t c, uint32_t i, float *u, float *v) {
    static float out[2]; out[0] = out[1] = 0;
    uint32_t args[] = {c, i, (uint32_t)(uintptr_t)out}; guest_call(0x10416810, 3, args);
    *u = out[0]; *v = out[1];
}

/* ------------------------------------------------------------ setup */
static void mkdirs(const wchar_t *path) {
    wchar_t b[MAX_PATH]; wcsncpy(b, path, MAX_PATH - 1); b[MAX_PATH - 1] = 0;
    for (wchar_t *s = b + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(b, NULL); *s = L'\\'; }
    CreateDirectoryW(b, NULL);
}
static void scan_models(void);
static void init(void) {
    if (inited) return; inited = 1;
    const char *root = gnome_user_root(); if (!root) return;
    wchar_t base[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, root, -1, base, MAX_PATH);
    _snwprintf(root_dir, MAX_PATH, L"%s\\Models", base);
    _snwprintf(export_dir, MAX_PATH, L"%s\\Export", root_dir);
    _snwprintf(replace_dir, MAX_PATH, L"%s\\Replace", root_dir);
    const char *e = getenv("GNOME_MODEL_EXPORT"), *p = getenv("GNOME_MODEL_PACKS"), *t = getenv("GNOME_TRACE_MODELS");
    export_on = e && atoi(e); packs_on = !p || atoi(p); trace_on = t && atoi(t);
    mkdirs(replace_dir); if (export_on) mkdirs(export_dir);
    if (packs_on) scan_models();
    watch_models = FindFirstChangeNotificationW(replace_dir, TRUE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    watch_textures = FindFirstChangeNotificationW(gnome_texmod_replace_dir(), TRUE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
}
int gnome_model_wanted(void) { init(); return export_on || packs_on; }

/* ------------------------------------------------------------ export */
static void texture_name(uint32_t t, wchar_t *out, size_t n, uint64_t *hash) {
    uint32_t r = MEM32(t + 20); unsigned w = MEM32(r + 4), h = MEM32(r + 8), pitch = MEM32(r + 16), frames = MEM32(t + 8);
    if (frames > 0 && frames <= 256 && h % frames == 0) h /= frames;
    *hash = gnome_texmod_hash((const uint8_t *)(uintptr_t)MEM32(t + 4), w, h, pitch);
    _snwprintf(out, n, L"%016llX_%ux%u.png", (unsigned long long)*hash, w, h);
}
static int texture_ok(uint32_t t) {
    if (!readable(t, 24)) return 0; uint32_t r = MEM32(t + 20); if (!readable(r, 20) || MEM32(r + 12) != 8) return 0;
    unsigned w = MEM32(r + 4), h = MEM32(r + 8), pitch = MEM32(r + 16), frames = MEM32(t + 8);
    if (frames > 0 && frames <= 256 && h % frames == 0) h /= frames;
    return w && h && w <= 1024 && h <= 1024 && pitch >= w && readable(MEM32(t + 4), pitch * h);
}
static void write_texture(uint32_t t, const wchar_t *dir, const uint32_t *pal) {
    wchar_t name[64], path[MAX_PATH]; uint64_t h64; texture_name(t, name, 64, &h64);
    _snwprintf(path, MAX_PATH, L"%s\\%s", dir, name); if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;
    uint32_t r = MEM32(t + 20); unsigned w = MEM32(r + 4), h = MEM32(r + 8), pitch = MEM32(r + 16), frames = MEM32(t + 8);
    if (frames > 0 && frames <= 256 && h % frames == 0) h /= frames;
    const uint8_t *px = (const uint8_t *)(uintptr_t)MEM32(t + 4);
    uint8_t *rgba = malloc((size_t)w * h * 4); if (!rgba) return;
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
        uint8_t v = px[y * pitch + x]; uint32_t c = pal[v]; uint8_t *o = rgba + ((size_t)y * w + x) * 4;
        o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c; o[3] = v ? 255 : 0;
    }
    gnome_texmod_png(path, rgba, w, h); free(rgba);
}
static uint32_t solid_rgb(uint32_t m, const uint32_t *pal) {
    uint32_t solid = MEM32(0x1084928C), q = (MEM32(m + 8) & 0xFFE0) + 31;
    return readable(solid + q, 1) ? pal[MEM8(solid + q)] & 0xFFFFFF : 0x808080;
}
/* One model to <dir>\model.obj/.mtl (+ textures), or appended to an open
   snapshot (world placement, vertex numbering continued). */
static int export_obj(uint32_t c, uint64_t hash, FILE *obj, FILE *mtl, const wchar_t *texdir, const char *texprefix,
                      const float *ltm, unsigned *base, const uint32_t *pal) {
    uint32_t nv = vertex_count(c), np = poly_count(c); if (!nv || !np) return 0;
    fprintf(obj, "o %016llX\n", (unsigned long long)hash);
    for (uint32_t i = 1; i <= nv; i++) {
        uint32_t a = vertex_addr(c, i); float x = realf(a), y = realf(a + 4), z = realf(a + 8);
        if (ltm) { float wx = x * ltm[0] + y * ltm[4] + z * ltm[8] + ltm[12], wy = x * ltm[1] + y * ltm[5] + z * ltm[9] + ltm[13], wz = x * ltm[2] + y * ltm[6] + z * ltm[10] + ltm[14]; x = wx; y = wy; z = wz; }
        fprintf(obj, "v %.6g %.6g %.6g\n", x, y, z);
    }
    for (uint32_t i = 1; i <= nv; i++) { float u, v; vertex_uv(c, i, &u, &v); fprintf(obj, "vt %.6g %.6g\n", u, 1 - v); }
    /* Materials: one per texture (by its texture-pack name) or solid colour. */
    uint32_t last = 0xFFFFFFFFu; int lit_any = 0;
    for (uint32_t k = 0; k < np; k++) {
        uint32_t p = poly_at(c, k), m = MEM32(p); if (!readable(m, 32)) continue;
        uint32_t t = MEM32(m + 28), mode = MEM32(m + 24); lit_any |= mode & 1;
        char mat[96];
        if (t && texture_ok(t)) { wchar_t name[64]; uint64_t th; texture_name(t, name, 64, &th); snprintf(mat, sizeof mat, "tex_%016llX", (unsigned long long)th);
        } else snprintf(mat, sizeof mat, "solid_%06X", solid_rgb(m, pal));
        if (m != last) {
            fprintf(obj, "usemtl %s\n", mat); last = m;
            /* The .mtl gets each material once: look back for it. */
            long at = ftell(mtl); int seen = 0;
            if (at > 0) { char *buf = malloc(at + 1); if (buf) { fseek(mtl, 0, SEEK_SET); size_t got = fread(buf, 1, at, mtl); buf[got] = 0; char key[110]; snprintf(key, sizeof key, "newmtl %s\n", mat); seen = strstr(buf, key) != NULL; free(buf); } fseek(mtl, 0, SEEK_END); }
            if (!seen) {
                if (t && texture_ok(t)) { wchar_t name[64]; uint64_t th; texture_name(t, name, 64, &th); write_texture(t, texdir, pal);
                    fprintf(mtl, "newmtl %s\nKd 1 1 1\nmap_Kd %s%ls\n\n", mat, texprefix, name); }
                else { uint32_t rgb = solid_rgb(m, pal); fprintf(mtl, "newmtl %s\nKd %.4f %.4f %.4f\n\n", mat, (rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0); }
            }
        }
        uint32_t n = MEM8(p + 0x3A); fprintf(obj, "f");
        for (uint32_t j = 0; j < n; j++) { int v = vertex_index(c, MEM32(p + 0x3C + j * 4)); if (v < 1 || (uint32_t)v > nv) v = 1; fprintf(obj, " %u/%u", *base + v, *base + v); }
        fprintf(obj, "\n");
    }
    *base += nv; (void)lit_any; return 1;
}
static uint64_t parent_hash(uint32_t c) { uint32_t p = MEM32(c + 0x174); if (!readable(p, 0x180)) return 0; clump_info *e = info(p); return e->hash; }
static void export_model(clump_info *e, const uint32_t *pal) {
    wchar_t dir[MAX_PATH], path[MAX_PATH]; _snwprintf(dir, MAX_PATH, L"%s\\%016llX", export_dir, (unsigned long long)e->hash);
    _snwprintf(path, MAX_PATH, L"%s\\model.obj", dir);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;
    mkdirs(dir);
    wchar_t mpath[MAX_PATH]; _snwprintf(mpath, MAX_PATH, L"%s\\model.mtl", dir);
    FILE *obj = _wfopen(path, L"wb"), *mtl = _wfopen(mpath, L"w+b"); unsigned base = 0;
    if (obj && mtl) {
        fprintf(obj, "# G-Nome model %016llX: %u vertices, %u polygons, object space (Y up).\n# Replace it: save an .obj named %016llX*.obj in Models\\Replace.\nmtllib model.mtl\n",
                (unsigned long long)e->hash, e->nv, e->np, (unsigned long long)e->hash);
        fprintf(mtl, "# Materials of G-Nome model %016llX. Textures are named by their texture-pack names.\n\n", (unsigned long long)e->hash);
        export_obj(e->clump, e->hash, obj, mtl, dir, "", NULL, &base, pal);
    }
    if (obj) fclose(obj); if (mtl) fclose(mtl);
    /* The list of everything exported so far. */
    wchar_t csv[MAX_PATH]; _snwprintf(csv, MAX_PATH, L"%s\\models.csv", export_dir);
    int fresh = GetFileAttributesW(csv) == INVALID_FILE_ATTRIBUTES;
    FILE *f = _wfopen(csv, L"ab");
    if (f) {
        if (fresh) fprintf(f, "model,vertices,polygons,parent,size_x,size_y,size_z,first_seen\n");
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (uint32_t i = 1; i <= e->nv; i++) { uint32_t a = vertex_addr(e->clump, i); for (int k = 0; k < 3; k++) { float v = realf(a + k * 4); if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; } }
        uint64_t ph = parent_hash(e->clump); time_t now = time(NULL); char when[32]; strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
        char parent[20] = ""; if (ph) snprintf(parent, sizeof parent, "%016llX", (unsigned long long)ph);
        fprintf(f, "%016llX,%u,%u,%s,%.3f,%.3f,%.3f,%s\n", (unsigned long long)e->hash, e->nv, e->np, parent,
                hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], when);
        fclose(f);
    }
    if (trace_on) fprintf(stderr, "[models] exported %016llX (%u vertices, %u polygons)\n", (unsigned long long)e->hash, e->nv, e->np);
}

/* ------------------------------------------------------------ replacement models */
/* A part using one of the game's own materials (as exported: a texture file named by its texture name, or an
   unedited solid_RRGGBB colour) wears what the original object wears in this mission (slot: its place among
   those materials in the .mtl, for a shape that wears other textures elsewhere); other parts are drawn as given. */
typedef struct { gpu3d_tex *tex; float kd[3], d; uint32_t first, count; uint64_t game_tex; uint32_t rgb; int slot; } mesh_part; /* indices [first, first+count) */
typedef struct {
    uint64_t hash; wchar_t *path; int state; /* 0 not loaded, 1 loaded, -1 failed */
    float *pos, *nrm, *uv; uint32_t nverts; uint32_t *idx; uint32_t nidx; mesh_part *parts; int nparts, game;
} model;
#define MODELS 2048
static model models[MODELS]; static int model_count;
static int hexval(wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1; }
static void add_model(const wchar_t *dir, const wchar_t *name) {
    size_t len = wcslen(name); if (len < 20 || _wcsicmp(name + len - 4, L".obj")) return;
    uint64_t h = 0; for (int i = 0; i < 16; i++) { int v = hexval(name[i]); if (v < 0) return; h = h << 4 | (unsigned)v; }
    if (name[16] != L'.' && name[16] != L'_' && name[16] != L'-' && name[16] != L' ') return;
    for (int i = 0; i < model_count; i++) if (models[i].hash == h) { fprintf(stderr, "[models] %016llX: two replacements, using %ls\n", (unsigned long long)h, models[i].path); return; }
    if (model_count >= MODELS) return;
    size_t n = wcslen(dir) + len + 2; wchar_t *p = malloc(n * sizeof *p); if (!p) return; _snwprintf(p, n, L"%s\\%s", dir, name);
    memset(&models[model_count], 0, sizeof models[0]); models[model_count].hash = h; models[model_count].path = p; model_count++;
}
static void scan(const wchar_t *dir, int depth) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW f; _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    HANDLE s = FindFirstFileW(pat, &f); if (s == INVALID_HANDLE_VALUE) return;
    do {
        if (f.cFileName[0] == L'.') continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 8) { wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, f.cFileName); scan(sub, depth + 1); } }
        else add_model(dir, f.cFileName);
    } while (FindNextFileW(s, &f));
    FindClose(s);
}
static void free_model(model *m) {
    for (int i = 0; i < m->nparts; i++) if (m->parts[i].tex) gpu3d_texture_free(&m->parts[i].tex);
    free(m->pos); free(m->nrm); free(m->uv); free(m->idx); free(m->parts); free(m->path); memset(m, 0, sizeof *m);
}
static void scan_models(void) {
    for (int i = 0; i < model_count; i++) free_model(&models[i]); model_count = 0;
    for (unsigned k = 0; k < CLUMPS; k++) clumps[k].model = -2;
    scan(replace_dir, 0);
    fprintf(stderr, "[models] packs %s: %d replacement models in %ls; export %s\n", packs_on ? "on" : "off", model_count, replace_dir, export_on ? "on" : "off");
}
static int model_for(uint64_t hash) { for (int i = 0; i < model_count; i++) if (models[i].hash == hash) return i; return -1; }

/* --- a small, strict OBJ + MTL reader (v, vt, vn, f with any polygon size and
   negative indices, usemtl, mtllib; newmtl, Kd, d, Tr, map_Kd). */
typedef struct { char name[128]; float kd[3], d; wchar_t map[MAX_PATH]; uint64_t game_tex; } mtl_entry;
typedef struct { void *p; size_t n, cap, size; } vec;
static int push(vec *v, const void *item) {
    if (v->n == v->cap) { size_t c = v->cap ? v->cap * 2 : 256; void *q = realloc(v->p, c * v->size); if (!q) return 0; v->p = q; v->cap = c; }
    memcpy((char *)v->p + v->n * v->size, item, v->size); v->n++; return 1;
}
static void dir_of(const wchar_t *path, wchar_t *dir) { wcsncpy(dir, path, MAX_PATH - 1); dir[MAX_PATH - 1] = 0; wchar_t *s = wcsrchr(dir, L'\\'); if (s) *s = 0; }
static char *trim(char *s) { while (*s == ' ' || *s == '\t') s++; size_t n = strlen(s); while (n && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0; return s; }
static void read_mtl(const wchar_t *path, vec *mats) {
    FILE *f = _wfopen(path, L"rb"); if (!f) { fprintf(stderr, "[models] missing material file %ls\n", path); return; }
    wchar_t dir[MAX_PATH]; dir_of(path, dir); char line[1024]; mtl_entry *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (!strncmp(s, "newmtl ", 7)) { mtl_entry e = {{0}, {1, 1, 1}, 1, {0}}; strncpy(e.name, trim(s + 7), sizeof e.name - 1); push(mats, &e); cur = (mtl_entry *)mats->p + mats->n - 1; }
        else if (!cur) continue;
        else if (!strncmp(s, "Kd ", 3)) sscanf(s + 3, "%f %f %f", &cur->kd[0], &cur->kd[1], &cur->kd[2]);
        else if (!strncmp(s, "d ", 2)) cur->d = (float)atof(s + 2);
        else if (!strncmp(s, "Tr ", 3)) cur->d = 1 - (float)atof(s + 3);
        else if (!strncmp(s, "map_Kd ", 7)) {
            char *name = trim(s + 7); /* options (-bm, -s...) are not used: the last word is the file */
            while (*name == '-') { char *sp = strchr(name, ' '); if (!sp) break; name = trim(sp + 1); sp = strchr(name, ' '); if (sp && name[0] != '-') name = trim(sp + 1); }
            wchar_t w[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, name, -1, w, MAX_PATH);
            for (wchar_t *q = w; *q; q++) if (*q == L'/') *q = L'\\';
            if (w[1] == L':' || w[0] == L'\\') wcsncpy(cur->map, w, MAX_PATH - 1); else _snwprintf(cur->map, MAX_PATH, L"%s\\%s", dir, w);
            /* <16 hex>_<w>x<h>.<ext>: the game's texture, as exported */
            const wchar_t *b = wcsrchr(cur->map, L'\\'); b = b ? b + 1 : cur->map; uint64_t h = 0; int i = 0;
            for (; i < 16 && hexval(b[i]) >= 0; i++) h = h << 4 | (unsigned)hexval(b[i]);
            unsigned tw, th; wchar_t dot;
            cur->game_tex = i == 16 && swscanf(b + 16, L"_%ux%u%lc", &tw, &th, &dot) == 3 && dot == L'.' ? h : 0;
        }
    }
    fclose(f);
}
/* One of the game's own materials, as exported and not recoloured: a texture by its texture name, or
   solid_RRGGBB whose Kd is still that colour (*rgb). */
static int game_mat(const mtl_entry *e, uint32_t *rgb) {
    *rgb = 0; if (e->game_tex) return 1;
    unsigned c; if (e->map[0] || sscanf(e->name, "solid_%6x", &c) != 1 || strlen(e->name) != 12) return 0;
    for (int k = 0; k < 3; k++) if (fabsf(e->kd[k] * 255 - (float)(c >> (16 - 8 * k) & 255)) > 0.6f) return 0;
    *rgb = c; return 1;
}
typedef struct { int v, t, n; } corner;
static int load_model(model *m) {
    FILE *f = _wfopen(m->path, L"rb"); if (!f) return 0;
    wchar_t dir[MAX_PATH]; dir_of(m->path, dir);
    vec P = {0, 0, 0, 12}, T = {0, 0, 0, 8}, N = {0, 0, 0, 12}, mats = {0, 0, 0, sizeof(mtl_entry)};
    vec faces = {0, 0, 0, sizeof(corner)}, facemat = {0, 0, 0, 4}; /* triangles: 3 corners, and their material */
    int curmat = -1; char line[4096]; int bad = 0;
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (s[0] == 'v' && s[1] == ' ') { float a[3] = {0}; sscanf(s + 2, "%f %f %f", &a[0], &a[1], &a[2]); push(&P, a); }
        else if (s[0] == 'v' && s[1] == 't') { float a[2] = {0}; sscanf(s + 3, "%f %f", &a[0], &a[1]); push(&T, a); }
        else if (s[0] == 'v' && s[1] == 'n') { float a[3] = {0}; sscanf(s + 3, "%f %f %f", &a[0], &a[1], &a[2]); push(&N, a); }
        else if (!strncmp(s, "mtllib ", 7)) { wchar_t w[MAX_PATH], full[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, trim(s + 7), -1, w, MAX_PATH); _snwprintf(full, MAX_PATH, L"%s\\%s", dir, w); read_mtl(full, &mats); }
        else if (!strncmp(s, "usemtl ", 7)) { char *name = trim(s + 7); curmat = -1; for (size_t i = 0; i < mats.n; i++) if (!strcmp(((mtl_entry *)mats.p)[i].name, name)) curmat = (int)i;
            if (curmat < 0) fprintf(stderr, "[models] %ls: material %s is not in its .mtl\n", m->path, name); }
        else if (s[0] == 'f' && s[1] == ' ') {
            corner c[64]; int n = 0; char *q = s + 2;
            while (*q && n < 64) {
                while (*q == ' ' || *q == '\t') q++; if (!*q) break;
                corner k = {0, 0, 0}; k.v = (int)strtol(q, &q, 10);
                if (*q == '/') { q++; if (*q != '/') k.t = (int)strtol(q, &q, 10); if (*q == '/') { q++; k.n = (int)strtol(q, &q, 10); } }
                while (*q && *q != ' ' && *q != '\t') q++;
                if (k.v < 0) k.v += (int)P.n + 1; if (k.t < 0) k.t += (int)T.n + 1; if (k.n < 0) k.n += (int)N.n + 1;
                if (k.v < 1 || k.v > (int)P.n || k.t > (int)T.n || k.n > (int)N.n) { bad++; n = 0; break; }
                c[n++] = k;
            }
            for (int i = 1; i + 1 < n; i++) { push(&faces, &c[0]); push(&faces, &c[i]); push(&faces, &c[i + 1]); push(&facemat, &curmat); }
        }
    }
    fclose(f);
    if (bad) fprintf(stderr, "[models] %ls: %d faces refer to missing vertices and were left out\n", m->path, bad);
    size_t tris = facemat.n; int ok = 0;
    if (tris) {
        /* Unique (v, vt, vn) corners become the vertices; triangles are grouped by material. */
        size_t cap = 1; while (cap < faces.n * 2) cap <<= 1;
        uint32_t *slot = malloc(cap * 4); corner *keys = malloc(faces.n * sizeof *keys);
        m->pos = malloc(faces.n * 12); m->nrm = calloc(faces.n, 12); m->uv = malloc(faces.n * 8);
        m->idx = malloc(faces.n * 4); m->parts = calloc(mats.n + 1, sizeof *m->parts);
        if (slot && keys && m->pos && m->nrm && m->uv && m->idx && m->parts) {
            memset(slot, 0xFF, cap * 4); uint32_t nv = 0; corner *fc = faces.p; int *fm = facemat.p;
            uint32_t *remap = malloc(faces.n * 4);
            for (size_t i = 0; i < faces.n; i++) {
                corner k = fc[i]; uint32_t h = (uint32_t)(k.v * 73856093u ^ k.t * 19349663u ^ k.n * 83492791u) & (uint32_t)(cap - 1);
                while (slot[h] != 0xFFFFFFFFu && memcmp(&keys[slot[h]], &k, sizeof k)) h = (h + 1) & (uint32_t)(cap - 1);
                if (slot[h] == 0xFFFFFFFFu) {
                    slot[h] = nv; keys[nv] = k; memcpy(m->pos + nv * 3, (float *)P.p + (k.v - 1) * 3, 12);
                    if (k.t) { float *t = (float *)T.p + (k.t - 1) * 2; m->uv[nv * 2] = t[0]; m->uv[nv * 2 + 1] = 1 - t[1]; } else m->uv[nv * 2] = m->uv[nv * 2 + 1] = 0;
                    if (k.n) memcpy(m->nrm + nv * 3, (float *)N.p + (k.n - 1) * 3, 12);
                    nv++;
                }
                if (remap) remap[i] = slot[h];
            }
            m->nverts = nv;
            /* Normals where the file has none: area-weighted, shared by position. */
            for (size_t t = 0; t < tris && remap; t++) {
                uint32_t a = remap[t * 3], b = remap[t * 3 + 1], c = remap[t * 3 + 2];
                if (keys[a].n && keys[b].n && keys[c].n) continue;
                float *pa = m->pos + a * 3, *pb = m->pos + b * 3, *pc = m->pos + c * 3, e1[3], e2[3], n[3];
                for (int k = 0; k < 3; k++) { e1[k] = pb[k] - pa[k]; e2[k] = pc[k] - pa[k]; }
                n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
                uint32_t vs[3] = {a, b, c};
                for (int j = 0; j < 3; j++) if (!keys[vs[j]].n) {
                    /* every corner at this position shares it */
                    for (uint32_t o = 0; o < nv; o++) if (keys[o].v == keys[vs[j]].v && !keys[o].n) for (int k = 0; k < 3; k++) m->nrm[o * 3 + k] += n[k];
                }
            }
            for (uint32_t i = 0; i < nv; i++) { float *n = m->nrm + i * 3, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l > 0) { n[0] /= l; n[1] /= l; n[2] /= l; } else n[1] = 1; }
            /* Parts by material (material -1, none: white, untextured). */
            int np = 0;
            for (int mi = -1; mi < (int)mats.n; mi++) {
                uint32_t first = m->nidx;
                for (size_t t = 0; t < tris && remap; t++) if (fm[t] == mi) { m->idx[m->nidx++] = remap[t * 3]; m->idx[m->nidx++] = remap[t * 3 + 1]; m->idx[m->nidx++] = remap[t * 3 + 2]; }
                if (m->nidx == first) continue;
                mesh_part *pt = &m->parts[np++]; pt->first = first; pt->count = m->nidx - first; pt->kd[0] = pt->kd[1] = pt->kd[2] = 1; pt->d = 1; pt->slot = -1;
                if (mi >= 0) { mtl_entry *e = (mtl_entry *)mats.p + mi; memcpy(pt->kd, e->kd, 12); pt->d = e->d;
                    if (game_mat(e, &pt->rgb)) { pt->game_tex = e->game_tex; pt->slot = 0; m->game++;
                        for (int j = 0; j < mi; j++) { uint32_t x; pt->slot += game_mat((mtl_entry *)mats.p + j, &x); } }
                    if (e->map[0]) { unsigned w, h; pt->tex = gnome_texmod_load(e->map, &w, &h); if (!pt->tex) fprintf(stderr, "[models] %ls: could not load texture %ls\n", m->path, e->map); } }
            }
            m->nparts = np; ok = np > 0; free(remap);
        }
        free(slot); free(keys);
    }
    free(P.p); free(T.p); free(N.p); free(mats.p); free(faces.p); free(facemat.p);
    fprintf(stderr, "[models] %016llX: %s %ls (%u vertices, %u triangles, %d materials)\n", (unsigned long long)m->hash, ok ? "replaced by" : "could not load",
            m->path, m->nverts, m->nidx / 3, m->nparts);
    return ok;
}
static model *model_get(int i) {
    if (i < 0 || i >= model_count) return NULL; model *m = &models[i];
    if (m->state == 0) m->state = load_model(m) ? 1 : -1;
    return m->state > 0 ? m : NULL;
}

/* ------------------------------------------------------------ this scene */
#define SAMPLES 256
#define MATS 32
typedef struct { uint32_t clump; int model; float ltm[16]; int nsamples; float sn[SAMPLES][3]; float st[SAMPLES][3]; int nm; uint32_t mm[MATS]; } scene_clump;
#define SCENE_CLUMPS 512
static scene_clump scene[SCENE_CLUMPS]; static int scene_count;
static const uint32_t *pal_now; static uint32_t lut_now; static int pal_steady;
static float level_tint[32][3];
static int snapshot_now;

static void level_tints(void) {
    /* The game lights by remapping each palette index through a level's row
       of the shade table; as a colour multiplier, a level is the shaded over
       unshaded light of the whole palette, per channel. */
    for (int l = 0; l < 32; l++) {
        double s0[3] = {0}, s1[3] = {0};
        if (readable(lut_now + l * 256, 256)) for (int i = 1; i < 256; i++) { uint32_t a = pal_now[i], b = pal_now[MEM8(lut_now + l * 256 + i)]; for (int k = 0; k < 3; k++) { s0[k] += a >> (16 - 8 * k) & 255; s1[k] += b >> (16 - 8 * k) & 255; } }
        for (int k = 0; k < 3; k++) level_tint[l][k] = s0[k] > 0 ? (float)(s1[k] / s0[k]) : 1;
    }
}

static void reload_if_changed(void) {
    DWORD now = GetTickCount();
    if (watch_models && watch_models != INVALID_HANDLE_VALUE && WaitForSingleObject(watch_models, 0) == WAIT_OBJECT_0) { FindNextChangeNotification(watch_models); reload_due = now + 400 | 1; }
    if (watch_textures && watch_textures != INVALID_HANDLE_VALUE && WaitForSingleObject(watch_textures, 0) == WAIT_OBJECT_0) { FindNextChangeNotification(watch_textures); reload_due = now + 400 | 1; }
    if (reload_due && (int32_t)(now - reload_due) >= 0) { reload_due = 0; fprintf(stderr, "[models] Replace folders changed: reloading\n"); if (packs_on) scan_models(); gnome_texmod_reload(); }
}

void gnome_model_scene_begin(const uint32_t *palette, int palette_steady) {
    init(); scene_count = 0; pal_now = palette; pal_steady = palette_steady; lut_now = MEM32(0x10849290);
    reload_if_changed(); level_tints();
    static int snap_at = -2; static DWORD t0; if (!t0) t0 = GetTickCount();
    if (snap_at == -2) { const char *e = getenv("GNOME_MODEL_SNAPSHOT_AT"); snap_at = e ? atoi(e) : -1; }
    if (snap_at >= 0 && GetTickCount() - t0 >= (DWORD)snap_at * 1000) { snap_at = -1; snapshot_now = 1; }
    HWND fg = GetForegroundWindow(); DWORD pid = 0; if (fg) GetWindowThreadProcessId(fg, &pid);
    static int held;
    int keys = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState('E') & 0x8000);
    if (keys && !held) snapshot_now = 1; held = keys;
}

int gnome_model_polygon(uint32_t p, int level) {
    uint32_t c = MEM32(p + 0x34); if (!readable(c, 0x180)) return 0;
    scene_clump *s = NULL;
    for (int i = scene_count - 1; i >= 0; i--) if (scene[i].clump == c) { s = &scene[i]; break; }
    if (!s) {
        clump_info *e = info(c); if (!e->hash) return 0;
        if (export_on && !e->exported && pal_steady >= 2) { e->exported = 1; export_model(e, pal_now); }
        if (e->model == -2) e->model = packs_on ? model_for(e->hash) : -1;
        if (e->model < 0 && !snapshot_now) return 0;
        if (scene_count >= SCENE_CLUMPS) return 0;
        s = &scene[scene_count++]; s->clump = c; s->model = e->model; s->nsamples = 0;
        for (int k = 0; k < 16; k++) s->ltm[k] = realf(c + k * 4);
        model *rm = s->model >= 0 ? model_get(s->model) : NULL;
        if (s->model >= 0 && !rm) { s->model = -1; e->model = -1; }
        /* The object's materials in polygon order (the export's order), for the parts that wear them. */
        s->nm = 0;
        if (rm && rm->game) for (uint32_t k = 0; k < e->np && s->nm < MATS; k++) {
            uint32_t mt = MEM32(poly_at(c, k)); if (!readable(mt, 32)) continue;
            int seen = 0; for (int j = 0; j < s->nm; j++) if (s->mm[j] == mt) { seen = 1; break; }
            if (!seen) s->mm[s->nm++] = mt;
        }
    }
    if (s->model < 0) return 0;
    /* A lighting sample: this polygon's object-space normal and its light. */
    uint32_t o = MEM32(p + 0x2C); if (!readable(o, 0x20)) o = p;
    if (s->nsamples < SAMPLES) {
        float *n = s->sn[s->nsamples], *t = s->st[s->nsamples];
        n[0] = realf(o + 0x10); n[1] = realf(o + 0x14); n[2] = realf(o + 0x18);
        if (level < 0) t[0] = t[1] = t[2] = 1; else { int l = level > 31 ? 31 : level; memcpy(t, level_tint[l], 12); }
        if (isfinite(n[0]) && isfinite(n[1]) && isfinite(n[2])) s->nsamples++;
    }
    return 1;
}

/* Light for a normal, from the samples: directions near it count most. */
static void light(const scene_clump *s, const float *n, float *out) {
    double w = 0, a[3] = {0}; float best = -2; int bi = 0;
    for (int i = 0; i < s->nsamples; i++) {
        float d = n[0] * s->sn[i][0] + n[1] * s->sn[i][1] + n[2] * s->sn[i][2];
        if (d > best) { best = d; bi = i; }
        if (d > 0) { float q = d * d; q *= q; q *= d * d; /* d^6 */ w += q; for (int k = 0; k < 3; k++) a[k] += q * s->st[i][k]; }
    }
    if (w > 1e-6) for (int k = 0; k < 3; k++) out[k] = (float)(a[k] / w);
    else if (s->nsamples) memcpy(out, s->st[bi], 12);
    else out[0] = out[1] = out[2] = 1;
}

/* Homogeneous clipping (x, y >= 0, x, y <= z, near <= z <= far) of one triangle. */
typedef struct { float x, y, z, u, v, r, g, b; } cv;
static int clip_plane(cv *in, int n, cv *out, int plane, float near_, float far_) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        cv *a = &in[i], *b = &in[(i + 1) % n]; float da, db;
        switch (plane) {
        case 0: da = a->z - near_; db = b->z - near_; break;
        case 1: da = far_ - a->z; db = far_ - b->z; break;
        case 2: da = a->x; db = b->x; break;
        case 3: da = a->z - a->x; db = b->z - b->x; break;
        case 4: da = a->y; db = b->y; break;
        default: da = a->z - a->y; db = b->z - b->y; break;
        }
        if (da >= 0) out[m++] = *a;
        if ((da >= 0) != (db >= 0)) {
            float t = da / (da - db); cv *o = &out[m++];
            o->x = a->x + (b->x - a->x) * t; o->y = a->y + (b->y - a->y) * t; o->z = a->z + (b->z - a->z) * t;
            o->u = a->u + (b->u - a->u) * t; o->v = a->v + (b->v - a->v) * t;
            o->r = a->r + (b->r - a->r) * t; o->g = a->g + (b->g - a->g) * t; o->b = a->b + (b->b - a->b) * t;
        }
    }
    return m;
}

static void write_snapshot(void);

void gnome_model_scene_draw(const gnome_model_view *view) {
    if (snapshot_now) { snapshot_now = 0; write_snapshot(); }
    uint32_t cam = view->camera; float cm[16];
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) cm[r * 4 + k] = realf(cam + 0xB0 + r * 16 + k * 4);
    float near_ = realf(cam + 0x6C), far_ = realf(cam + 0x70);
    if (!(near_ > 0 && near_ < 100)) near_ = 0.05f; if (!(far_ > near_)) far_ = 1e30f;
    static cv *xf; static size_t xf_cap; static gpu3d_vertex *ov; static uint16_t *oi; static float *lt; static size_t lt_cap;
    if (!ov) { ov = malloc(65536 * sizeof *ov); oi = malloc(3 * 65536 * sizeof *oi); }
    for (int si = 0; si < scene_count; si++) {
        scene_clump *s = &scene[si]; model *m = s->model >= 0 ? model_get(s->model) : NULL; if (!m || !s->nsamples) continue;
        /* object -> view: LTM then the camera's matrix (rows of 4, row vectors) */
        float M[12];
        for (int r = 0; r < 4; r++) for (int k = 0; k < 3; k++)
            M[r * 3 + k] = s->ltm[r * 4] * cm[k] + s->ltm[r * 4 + 1] * cm[4 + k] + s->ltm[r * 4 + 2] * cm[8 + k] + (r == 3 ? cm[12 + k] : 0);
        if (m->nverts > xf_cap) { free(xf); xf_cap = m->nverts; xf = malloc(xf_cap * sizeof *xf); }
        if (m->nverts > lt_cap) { free(lt); lt_cap = m->nverts; lt = malloc(lt_cap * 12); }
        if (!xf || !lt || !ov || !oi) return;
        for (uint32_t i = 0; i < m->nverts; i++) {
            const float *p = m->pos + i * 3; cv *o = &xf[i];
            o->x = p[0] * M[0] + p[1] * M[3] + p[2] * M[6] + M[9];
            o->y = p[0] * M[1] + p[1] * M[4] + p[2] * M[7] + M[10];
            o->z = p[0] * M[2] + p[1] * M[5] + p[2] * M[8] + M[11];
            o->u = m->uv[i * 2]; o->v = m->uv[i * 2 + 1];
            light(s, m->nrm + i * 3, lt + i * 3); o->r = lt[i * 3]; o->g = lt[i * 3 + 1]; o->b = lt[i * 3 + 2];
        }
        /* What the object wears now: its textures live (this mission's colours, animation, texture packs) and
           its colours from this palette, without repeats, in the export's order. */
        uint64_t lkey[MATS]; gpu3d_tex *ltex[MATS]; uint32_t lrgb[MATS]; int nl = 0;
        for (int i = 0; i < s->nm; i++) {
            uint32_t mt = s->mm[i], t = MEM32(mt + 28); uint64_t key = 0; gpu3d_tex *g = NULL; uint32_t rgb = 0;
            if (t && texture_ok(t)) { g = gnome_gpu_live_texture(t, &key); if (!key) { wchar_t nm[64]; texture_name(t, nm, 64, &key); } }
            else rgb = solid_rgb(mt, pal_now);
            int dup = 0; for (int j = 0; j < nl; j++) if (lkey[j] == key && lrgb[j] == rgb && !!ltex[j] == !!g) { dup = 1; break; }
            if (!dup) { lkey[nl] = key; ltex[nl] = g; lrgb[nl] = rgb; nl++; }
        }
        for (int pi = 0; pi < m->nparts; pi++) {
            mesh_part *pt = &m->parts[pi]; int nv = 0, ni = 0;
            gpu3d_tex *tex = pt->tex; float kd[3] = {pt->kd[0], pt->kd[1], pt->kd[2]};
            if (pt->slot >= 0) {
                int j = -1;
                for (int k = 0; k < nl && j < 0; k++) if (pt->game_tex ? lkey[k] == pt->game_tex : !lkey[k] && lrgb[k] == pt->rgb) j = k;
                if (j < 0 && pt->slot < nl) j = pt->slot;
                if (j >= 0 && lkey[j]) { if (ltex[j]) tex = ltex[j]; if (!pt->game_tex) kd[0] = kd[1] = kd[2] = 1; }
                else if (j >= 0) { tex = NULL; for (int k = 0; k < 3; k++) kd[k] = (lrgb[j] >> (16 - 8 * k) & 255) / 255.0f; }
                else if (pt->game_tex) { gpu3d_tex *r = gnome_texmod_replacement(pt->game_tex); if (r) tex = r; }
            }
            gpu3d_state st = {.tex = tex, .linear = 1, .perspective = 1, .colorkey = 1, .texop = 2, .cull = 1, .ztest = 1, .zwrite = pt->d >= 1, .zfunc = 4};
            if (pt->d < 1) { st.blend = 1; st.src = 5; st.dst = 6; }
            unsigned alpha = (unsigned)(fminf(fmaxf(pt->d, 0), 1) * 255 + 0.5f);
            for (uint32_t t = 0; t < pt->count; t += 3) {
                cv a[9], b[9]; a[0] = xf[m->idx[pt->first + t]]; a[1] = xf[m->idx[pt->first + t + 1]]; a[2] = xf[m->idx[pt->first + t + 2]]; int n = 3;
                int inside = 1; for (int k = 0; k < 3; k++) { cv *q = &a[k]; if (!(q->z >= near_ && q->z <= far_ && q->x >= 0 && q->x <= q->z && q->y >= 0 && q->y <= q->z)) inside = 0; }
                if (!inside) {
                    /* all outside one plane: gone */
                    n = clip_plane(a, n, b, 0, near_, far_); if (n) n = clip_plane(b, n, a, 1, near_, far_); if (n) n = clip_plane(a, n, b, 2, near_, far_);
                    if (n) n = clip_plane(b, n, a, 3, near_, far_); if (n) n = clip_plane(a, n, b, 4, near_, far_); if (n) n = clip_plane(b, n, a, 5, near_, far_);
                    if (n < 3) continue;
                }
                if (nv + n > 65536 || ni + (n - 2) * 3 > 3 * 65536) { view->emit(ov, nv, oi, ni, &st); nv = ni = 0; }
                for (int k = 0; k < n; k++) {
                    cv *q = &a[k]; float rhw = 1 / q->z, sx = view->vw * q->x * rhw, sy = view->vh * q->y * rhw, depth = 1 - 0.1f * rhw;
                    if (depth < 0) depth = 0; if (depth > 1) depth = 1;
                    unsigned R = (unsigned)fminf(q->r * kd[0] * 255 + 0.5f, 255), G = (unsigned)fminf(q->g * kd[1] * 255 + 0.5f, 255), B = (unsigned)fminf(q->b * kd[2] * 255 + 0.5f, 255);
                    ov[nv + k] = (gpu3d_vertex){view->vx + view->vw * 0.5f + (sx - view->vw * 0.5f) * view->wide, view->vy + view->vh * 0.5f + (sy - view->vh * 0.5f) * view->wide_y,
                                                depth, rhw, alpha << 24 | R << 16 | G << 8 | B, 0, q->u, q->v};
                }
                for (int k = 1; k + 1 < n; k++) { oi[ni++] = (uint16_t)nv; oi[ni++] = (uint16_t)(nv + k); oi[ni++] = (uint16_t)(nv + k + 1); }
                nv += n;
            }
            if (ni) view->emit(ov, nv, oi, ni, &st);
        }
    }
}

/* Everything in view, placed in the world, one object per model. */
static void write_snapshot(void) {
    wchar_t dir[MAX_PATH], path[MAX_PATH], mpath[MAX_PATH]; _snwprintf(dir, MAX_PATH, L"%s\\Snapshots", export_dir[0] ? export_dir : L"."); mkdirs(dir);
    time_t now = time(NULL); struct tm *tm = localtime(&now); wchar_t stamp[32]; wcsftime(stamp, 32, L"%Y%m%d-%H%M%S", tm);
    _snwprintf(path, MAX_PATH, L"%s\\scene-%s.obj", dir, stamp); _snwprintf(mpath, MAX_PATH, L"%s\\scene-%s.mtl", dir, stamp);
    FILE *obj = _wfopen(path, L"wb"), *mtl = _wfopen(mpath, L"w+b"); unsigned base = 0, n = 0;
    wchar_t texdir[MAX_PATH]; _snwprintf(texdir, MAX_PATH, L"%s\\textures", dir); mkdirs(texdir);
    if (obj && mtl) {
        fprintf(obj, "# G-Nome scene snapshot: every model in view, placed in the world. Each object is named by its model name.\nmtllib scene-%ls.mtl\n", stamp);
        for (int i = 0; i < scene_count; i++) { clump_info *e = info(scene[i].clump); if (e->hash && export_obj(scene[i].clump, e->hash, obj, mtl, texdir, "textures/", scene[i].ltm, &base, pal_now)) n++; }
    }
    if (obj) fclose(obj); if (mtl) fclose(mtl);
    fprintf(stderr, "[models] snapshot: %u models to %ls\n", n, path);
}
