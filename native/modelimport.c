#include "env.h"
/* Model mods (GNOME_MODEL_MODS, on unless 0; Companion Mods > "Model mods"): new 3D shapes,
   parts and textures for the game's models, drawn by the game itself in both renderers.

   Where models come from. Every 3D model is a resource in the G-NOME.### packs, indexed by
   G-NOME.BIN's resource table (9,440 entries of {u16 pack << 8 | type, u32 offset, u32 size}):
   type 7 MODL / 8 MPRT a model, a RenderWare 2.0 RWX script as u32 opcodes (clump hierarchy,
   joint transforms, vertices, polygons, surfaces, part tags); type 2 its textures (the resource
   right after the model: 8-bit pictures in the game palette); type 4 FRME animation clips; type 9
   OB3D / 10 OPRT object definitions (models per level of detail and colour, properties); type 11
   tables (the unit catalogue 5843, part health, weapons). RENDER.R32 asks RTLIB32 for a resource
   with ResLoadResource (0x10045893, stdcall (resource file, id, u32 *size) -> buffer from
   RTLIB32's GlobalAlloc wrapper 0x1002B72A, freed with 0x1002B6C1), then parses it: models are
   built into RW clumps, textures registered by name before the model that uses them.

   What this does. A file in <user data>\Models\Mods (any folder below it) named
   "<resource id><anything>.<kind>" is handed to the game instead of that resource:
     .modl  a model (MODL or MPRT)          .texl  a texture list (type 2)
     .frme  an animation clip               .ob3d  an object definition (OB3D or OPRT)
     .tabl  a table (type 11)
   The file must be the same type as the resource it replaces (checked: tag and table type),
   otherwise it is skipped and the log says why. tools/gnome_models.py writes these files from
   glTF (import) and exports any model to glTF with its textures, hierarchy and animations.
   Because the game parses the replacement as its own, everything follows: both renderers draw
   it, animations, turret twist and per-part damage use its tagged parts, collision uses its
   boxes. A replacement model must keep the original's tagged parts (1..N, the u32 after the
   tag) or animations would move the wrong clumps; the tool checks that.

   Texture lists must look exactly like the game's own, or RTLIB32 corrupts its heap: records
   are a multiple of 4 bytes (RENDER.R32 0x10103F0B walks the list in u32 words), names keep the
   game's shape, 8 letters + .BMP (CD_SIDE_.BMP; a 6-letter name still crashed, the reason was
   not traced), and an RLE picture ends with an empty row, because
   ResExpandBitmapRec's decoder (0x100480D0) ignores the row table and reads rows back to back
   until a lone 0. gnome_models.py writes them that way.

   Not here yet: whole new units under new ids. RTLIB32 looks entries up in 24 places (0x10044D1B
   callers), so a new id needs the table itself made longer; MODDING.md says what is left.

   Files are read when the game loads the resource (RENDER.R32 reloads every model, object and
   texture after a LAB screen and between missions), so saving a mod and opening the LAB again
   shows it. GNOME_TRACE_MODEL_MODS=1 logs every resource load the game makes (id, type, size). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "native32.h"

extern const char *gnome_user_root(void);
void sub_10045893(void);

#define MODS 4096
typedef struct { uint32_t id; int type; wchar_t path[MAX_PATH]; } mod_file;
static mod_file mods[MODS];
static int mod_count, inited, enabled, tracing;
static wchar_t mods_dir[MAX_PATH];
static HANDLE watch;
static uint32_t base_count;              /* resources in G-NOME.BIN before ours */

static int kind_type(const wchar_t *ext) {
    if (!_wcsicmp(ext, L".modl")) return 7;   /* or 8: MPRT, checked by tag */
    if (!_wcsicmp(ext, L".texl")) return 2;
    if (!_wcsicmp(ext, L".frme")) return 4;
    if (!_wcsicmp(ext, L".ob3d")) return 9;   /* or 10: OPRT */
    if (!_wcsicmp(ext, L".tabl")) return 11;
    return 0;
}

static void scan(const wchar_t *dir, int depth) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW fd;
    if (depth > 8 || _snwprintf(pat, MAX_PATH, L"%s\\*", dir) < 0) return;
    HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        wchar_t full[MAX_PATH]; if (_snwprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName) < 0) continue; full[MAX_PATH - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { scan(full, depth + 1); continue; }
        const wchar_t *ext = wcsrchr(fd.cFileName, L'.'); int type = ext ? kind_type(ext) : 0;
        if (!type || fd.cFileName[0] < L'0' || fd.cFileName[0] > L'9') continue;
        uint32_t id = (uint32_t)wcstoul(fd.cFileName, NULL, 10);
        int dup = 0; for (int i = 0; i < mod_count; i++) if (mods[i].id == id) dup = 1;
        if (dup) { fprintf(stderr, "[model-mods] %ls: resource %u already has a mod; skipped\n", full, id); continue; }
        if (mod_count >= MODS) continue;
        mods[mod_count].id = id; mods[mod_count].type = type; wcscpy(mods[mod_count].path, full); mod_count++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void rescan(void) {
    mod_count = 0; scan(mods_dir, 0);
    fprintf(stderr, "[model-mods] %d file(s) in %ls\n", mod_count, mods_dir);
}

static void init(void) {
    if (inited) return; inited = 1;
    const char *e = getenv("GNOME_MODEL_MODS"); enabled = !(e && *e == '0');
    const char *t = getenv("GNOME_TRACE_MODEL_MODS"); tracing = t && atoi(t);
    const char *root = gnome_user_root(); if (!root) enabled = 0;
    if (!enabled) return;
    _snwprintf(mods_dir, MAX_PATH, L"%hs\\Models\\Mods", root); mods_dir[MAX_PATH - 1] = 0;
    wchar_t models[MAX_PATH]; _snwprintf(models, MAX_PATH, L"%hs\\Models", root); models[MAX_PATH - 1] = 0;
    CreateDirectoryW(models, NULL); CreateDirectoryW(mods_dir, NULL);
    rescan();
    watch = FindFirstChangeNotificationW(mods_dir, TRUE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
}

static void refresh(void) {
    if (watch && watch != INVALID_HANDLE_VALUE && WaitForSingleObject(watch, 0) == WAIT_OBJECT_0) {
        FindNextChangeNotification(watch); rescan();
    }
}

static const mod_file *find(uint32_t id) { for (int i = 0; i < mod_count; i++) if (mods[i].id == id) return &mods[i]; return NULL; }

static uint8_t *read_all(const wchar_t *path, uint32_t *size) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(f, NULL), got = 0; uint8_t *b = n && n < (64u << 20) ? malloc(n) : NULL;
    if (b && (!ReadFile(f, b, n, &got, NULL) || got != n)) { free(b); b = NULL; }
    CloseHandle(f); *size = n; return b;
}

/* The type a mod file holds, from its contents (0 when it is not what its extension says). */
static int content_type(const mod_file *m, const uint8_t *b, uint32_t n) {
    if (m->type == 7) return n >= 8 && !memcmp(b, "MODL", 4) ? 7 : n >= 8 && !memcmp(b, "MPRT", 4) ? 8 : 0;
    if (m->type == 9) return n >= 8 && !memcmp(b, "OB3D", 4) ? 9 : n >= 8 && !memcmp(b, "OPRT", 4) ? 10 : 0;
    if (m->type == 4) return n >= 16 && !memcmp(b, "FRME", 4) ? 4 : 0;
    if (m->type == 2) return n >= 12 && *(const uint32_t *)b == 61 ? 2 : 0;
    if (m->type == 11) return n >= 60 && *(const uint32_t *)(b + 4) == n - 60 ? 11 : 0;
    return 0;
}

static void guest_call(uint32_t va, int n, const uint32_t *args) { native32_call_guest(va, n, args); }

/* RTLIB32's table entry for a resource (0x10044D1B): blocks of 6500 entries of
   {u8 type, u8 pack, u32 offset, u32 size}, block pointers at resource file +0x19C. */
static uint32_t entry(uint32_t res, uint32_t id) {
    uint32_t block = MEM32(res + 0x19C + id / 6500 * 4);
    return block ? block + id % 6500 * 10 : 0;
}

/* CopyResource gives a copy a new id past the table (an object's model copy, prop 39) whose entry
   points at the same bytes; a mod made for the original applies to every copy of it. */
static uint32_t original_id(uint32_t res, uint32_t id) {
    if (id < base_count) return id;
    uint32_t e = entry(res, id); if (!e) return id;
    uint8_t t = MEM8(e), pack = MEM8(e + 1); uint32_t off = MEM32(e + 2);
    for (uint32_t i = 0; i < base_count; i++) {
        uint32_t f = entry(res, i);
        if (f && MEM8(f) == t && MEM8(f + 1) == pack && MEM32(f + 2) == off) return i;
    }
    return id;
}

/* GNOME_FULL_DETAIL=1 (launcher: Graphics > Full detail at any distance): objects never switch to their
   simpler models. Every object (OB3D/OPRT, types 9 and 10) lists distance bands, records
   {2, min, max, 19, script}: the engine (RENDER 0x10029059, per frame) runs a band's script when the object's
   distance from the camera enters it. All 1,136 bands in the game are drawing choices only: the 1997 game
   swaps HAWCs to medium and far models (scripts 2147-2150, 2153/2154), turns off perspective-correct
   texturing and double-sided faces far away (2155-2163), and lets far objects stop animating (2143/2144,
   2090/2092/2140: ObjectSetState). Here, as the object's bytes are loaded, the band nearest the camera is
   stretched to every distance and the others are moved out of reach, so whatever an object is like up
   close it stays like at any range. (Bands only start at the camera: the first is always min 0.) */
static int full_detail = -1;
static void keep_close_bands(uint8_t *b, uint32_t n) {
    if (n < 8 || (memcmp(b, "OB3D", 4) && memcmp(b, "OPRT", 4))) return;
    uint32_t p = 8; int first = 1;
    while (p + 4 <= n) {
        uint32_t k; memcpy(&k, b + p, 4);
        if (k == 1 || k == 6) p += 12;
        else if (k == 8) p += 8;
        else if (k == 2 && p + 20 <= n) {
            float lo, hi; memcpy(&lo, b + p + 4, 4); memcpy(&hi, b + p + 8, 4);
            if (first && lo <= 0) { hi = 1e9f; first = 0; } else { lo = 2e9f; hi = 3e9f; }
            memcpy(b + p + 4, &lo, 4); memcpy(b + p + 8, &hi, 4);
            p += 20;
        } else break;                   /* 7: the properties, the last record */
    }
}

/* ResLoadResource(res, id, u32 *size), stdcall; RTLIB32's direct calls reach it through
   tools/patch_lift.py, RENDER.R32's through the import table. */
void gnome_load_resource(void) {
    uint32_t res = MEM32(g_esp + 4), id = MEM32(g_esp + 8), size_out = MEM32(g_esp + 12);
    init();
    if (enabled) refresh();
    /* G-NOME.BIN's own entries: its header (copied to resource file +0x2A0) gives the table's size at
       0x13C; the live count (+0x458) includes 5,500 slots kept for copies. */
    if (res && !base_count) { base_count = MEM32(res + 0x2A0 + 0x13C) / 10; if (!base_count || base_count > MEM32(res + 0x458)) base_count = MEM32(res + 0x458); }
    uint32_t e = res ? entry(res, id) : 0;
    int want = e ? MEM8(e) : 0;
    if (e && (want == 2 || want == 4 || (want >= 7 && want <= 11)) && (mod_count || tracing)) {
        uint32_t orig = original_id(res, id);
        const mod_file *m = enabled ? find(orig) : NULL;
        if (tracing) fprintf(stderr, "[model-mods] load %u (resource %u) type %d pack %u offset %u size %u count %u/%u%s\n", id, orig, want,
                             MEM8(e + 1), MEM32(e + 2), MEM32(e + 6), base_count, MEM32(res + 0x458), m ? " (mod)" : "");
        if (m) {
            uint32_t n = 0; uint8_t *b = read_all(m->path, &n); int have = b ? content_type(m, b, n) : -1;
            if (!b) fprintf(stderr, "[model-mods] %ls: cannot read\n", m->path);
            else if (have != want) fprintf(stderr, "[model-mods] %ls: holds type %d, resource %u is type %d; skipped\n", m->path, have, orig, want);
            else {
                uint32_t args[] = {n, 0}; guest_call(0x1002B72A, 2, args);
                uint32_t buf = g_eax;
                if (buf) {
                    memcpy((void *)(uintptr_t)buf, b, n);
                    if (have == 11) { MEM32(buf) = buf + 0x3C; MEM32(buf + 8) = 1; }   /* as RTLIB32 does for tables */
                    if (full_detail && (have == 9 || have == 10)) keep_close_bands(b, n), memcpy((void *)(uintptr_t)buf, b, n);
                    if (size_out) MEM32(size_out) = n;
                    MEM32(res + 0x450) = 0;
                    static int said[MODS]; int k = (int)(m - mods);
                    if (!said[k]) { said[k] = 1; fprintf(stderr, "[model-mods] resource %u (type %d) from %ls, %u bytes\n", orig, have, m->path, n); }
                    free(b); g_eax = buf; g_esp += 16; return;
                }
            }
            free(b);
        }
    }
    sub_10045893();
    if (full_detail && (want == 9 || want == 10) && g_eax) {
        uint32_t n = size_out ? MEM32(size_out) : 0;
        if (n) keep_close_bands((uint8_t *)(uintptr_t)g_eax, n);
    }
}

void gnome_modelimport_init(void) {
    init();
    { const char *e = getenv("GNOME_FULL_DETAIL"); full_detail = e && atoi(e) != 0; }
    if (full_detail) fprintf(stderr, "[detail] full detail at any distance: objects keep their close-up models\n");
    if (!enabled) { fprintf(stderr, "[model-mods] off (GNOME_MODEL_MODS=0)\n"); if (!tracing && !full_detail) return; enabled = 0; }
    native32_replace(0x10045893, gnome_load_resource);
}
