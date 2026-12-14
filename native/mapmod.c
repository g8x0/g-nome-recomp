#include "env.h"
/* Map mods: missions laid out differently, from the map editor (tools/map-editor), without touching the
   game's files.

   What a map is (FORMATS.md in the map editor folder has the evidence): G-Nome has no height map and no
   world file. Every mission's start script calls script_2515(corners) and script_2523(mission, table,
   environment); 2523 walks the mission's type 11 table, one row per object: {catalog row in table 5843,
   object id (filled in at run time), x, z, 1 = at height G1846, yaw in 1/100 degree, 1 = skip}, and places
   each through script_2039 -> CopyResource / AddObject / ObjectYaw. Row 1 is the player's unit, and the
   mission scripts name other rows by number (objectives, waypoint lists), so rows are never renumbered:
   a deleted object is a row with the skip column set, a new object a row added at the end.

   A map mod is that table, in the game's own type 11 layout (60-byte header, then i32 rows), saved as
   <user data>\Maps\Replace\<table id>[anything].table (the editor saves there), or in any other folder of
   <user data>\Maps (the launcher's Mod browser installs a "maps" mod into Maps\<mod id>), 8 deep. Replace is
   searched first, then the other folders in name order; the first file for a table wins (the log says which
   was ignored). A folder holding a file named `disabled` is skipped, as for script mods, and so is any folder
   named Backups (the editor's version history, Maps\Backups\<table>\, and where Restore original moves a mod).
   The shipped maps can't be broken: the game's files are never written, and a mod is used only if it fits the
   game's table (fits(): same layout and columns, at least the game's rows because scripts use rows by number,
   catalog rows that exist); otherwise the log says why and the game's own table is used.

   1. At load. Every pack resource goes through RTLIB32's ResLoadResource (0x10045893, stdcall (file, id,
      &size); tools/patch_lift.py routes its three callers here). For a table with a mod, the loaded copy
      is swapped for the mod's bytes in a block from RTLIB32's own allocator (0x1002B72A, freed by
      0x1002B6C1 like any resource) with the header fix-ups the loader makes (+0 = data pointer, +8 = 1).
      So the whole mission, and every script that reads the table later, sees the edited map.

   2. Live (GNOME_MAP_LIVE, on unless 0; single player only, so network copies never disagree). The folder
      is watched; when the running mission's table (G1848) has a mod that changed, each placed row whose
      x, z, height flag or yaw differ is moved the way the game would have placed it: script_433 takes the
      object out of the collision map cells (table 427, computed from the table row), the row is updated,
      RENDER SetPosition / ObjectYaw / UpdatePosOrient move it, its footprint hotspots (owner = callback
      value 1, +0x20) are moved and turned with it, and script_428 puts it back in the cells. A row whose
      skip column becomes 1 is hidden (ObjectSetState 1), its hotspots disabled and taken out of the cells.
      New rows, a changed catalog row and a removed mod need the mission restarted (logged).

   GNOME_MAP_MODS=0 turns both off. Logs [maps] lines. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"
#include "win32hle.h"

extern const char *gnome_user_root(void);
void sub_10045893(void);   /* RTLIB32 ResLoadResource(file, id, &size), stdcall */
void sub_1002B72A(void);   /* RTLIB32 alloc(size, flags) -> locked block, stdcall */
void sub_1002B6C1(void);   /* RTLIB32 free(block), stdcall */
void sub_1001FCFE(void);   /* RTLIB32 run script(id) */
void sub_10116C76(void);   /* RENDER SetPosition(ctx, id, x, y, z) */
void sub_101143AF(void);   /* RENDER ObjectYaw(ctx, id, a) */
void sub_1011821F(void);   /* RENDER UpdatePosOrient(ctx, id, ms) */
void sub_10114335(void);   /* RENDER ObjectSetState(ctx, id, on) */

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define CTX 0x1013CF38u
#define HS_BASE MEM32(0x10137BF8u)          /* AllocHotspots table, 0x44-byte records */
#define HS_COUNT MEM32(0x10137BFCu)
#define HDR 60u

typedef struct { uint32_t id; wchar_t path[MAX_PATH]; FILETIME stamp; } mod_t;
static mod_t mods[256];
static int nmods, inited, on, live_on, trace;
static wchar_t maps_dir[MAX_PATH], replace_dir[MAX_PATH];
static HANDLE watch = INVALID_HANDLE_VALUE;
static DWORD reload_due;
static uint32_t loaded[16384];                    /* where each table was loaded (id -> block), for live edits */

static void add(const wchar_t *dir, const wchar_t *name, const FILETIME *t) {
    size_t n = wcslen(name);
    if (n < 7 || _wcsicmp(name + n - 6, L".table")) return;
    uint32_t id = 0; int digits = 0;
    while (name[digits] >= L'0' && name[digits] <= L'9' && digits < 6) id = id * 10u + (uint32_t)(name[digits++] - L'0');
    if (!digits || (name[digits] >= L'0' && name[digits] <= L'9')) return;
    for (int i = 0; i < nmods; i++) if (mods[i].id == id) { fprintf(stderr, "[maps] %ls\\%ls: table %u already has a mod, ignored\n", dir, name, id); return; }
    if (nmods >= (int)(sizeof mods / sizeof *mods)) return;
    mods[nmods].id = id; mods[nmods].stamp = *t;
    _snwprintf(mods[nmods].path, MAX_PATH, L"%s\\%s", dir, name); mods[nmods].path[MAX_PATH - 1] = 0;
    nmods++;
}
static void scan(const wchar_t *dir, int depth, const wchar_t *skip) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW f;
    _snwprintf(pat, MAX_PATH, L"%s\\disabled", dir);
    if (GetFileAttributesW(pat) != INVALID_FILE_ATTRIBUTES) return;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    HANDLE s = FindFirstFileW(pat, &f); if (s == INVALID_HANDLE_VALUE) return;
    do {                                                      /* NTFS lists names in order */
        if (f.cFileName[0] == L'.') continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 8 && !(skip && !_wcsicmp(f.cFileName, skip)) && _wcsicmp(f.cFileName, L"Backups")) { wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, f.cFileName); scan(sub, depth + 1, NULL); }
        } else add(dir, f.cFileName, &f.ftLastWriteTime);
    } while (FindNextFileW(s, &f));
    FindClose(s);
}
static void pkgs_rescan(void);
static void missing_tick(void);
static int npkgs;
static void scan_all(void) {
    nmods = 0; scan(replace_dir, 0, NULL);
    scan(maps_dir, 0, L"Replace");                            /* Backups is skipped inside scan(), at any depth */
}
static void init(void) {
    if (inited) return; inited = 1;
    const char *e = getenv("GNOME_MAP_MODS"), *l = getenv("GNOME_MAP_LIVE");
    on = !e || atoi(e) != 0; live_on = !l || atoi(l) != 0; trace = getenv("GNOME_TRACE_MAPS") != NULL;
    const char *root = gnome_user_root(); if (!on || !root) { on = 0; return; }
    wchar_t base[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, root, -1, base, MAX_PATH);
    _snwprintf(maps_dir, MAX_PATH, L"%s\\Maps", base); _snwprintf(replace_dir, MAX_PATH, L"%s\\Replace", maps_dir);
    CreateDirectoryW(maps_dir, NULL); CreateDirectoryW(replace_dir, NULL);   /* so a player can find where maps go */
    scan_all(); pkgs_rescan();
    watch = FindFirstChangeNotificationW(maps_dir, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
    fprintf(stderr, "[maps] %d map mod(s) in %ls%s\n", nmods, maps_dir, live_on ? "" : " (live reload off)");
    for (int i = 0; i < nmods; i++) fprintf(stderr, "[maps] table %u: %ls\n", mods[i].id, mods[i].path);
    fflush(stderr);
}
static const mod_t *find(uint32_t id) { for (int i = 0; i < nmods; i++) if (mods[i].id == id) return &mods[i]; return NULL; }

/* The mod's bytes, checked: a type 11 table of this id with 1-3 dimensions whose sizes match its length. */
static uint8_t *read_table(const mod_t *m, uint32_t *size) {
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 10 && h == INVALID_HANDLE_VALUE; tries++) {      /* the editor may still be writing it */
        h = CreateFileW(m->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) Sleep(20);
    }
    if (h == INVALID_HANDLE_VALUE) { fprintf(stderr, "[maps] cannot open %ls\n", m->path); return NULL; }
    DWORD n = GetFileSize(h, NULL), got = 0;
    uint8_t *b = n >= HDR && n < (1u << 22) ? (uint8_t *)malloc(n) : NULL;
    if (b && (!ReadFile(h, b, n, &got, NULL) || got != n)) { free(b); b = NULL; }
    CloseHandle(h);
    if (!b) { fprintf(stderr, "[maps] %ls: unreadable\n", m->path); return NULL; }
    uint32_t *w = (uint32_t *)b, nd = w[4], count = 1;
    for (uint32_t k = 0; k < nd && k < 3; k++) count *= w[10 + k];
    if (w[3] != m->id || nd < 1 || nd > 3 || w[1] != n - HDR || count * 4u != n - HDR) {
        fprintf(stderr, "[maps] %ls: not a table %u (id %u, %u dims, %u data bytes for %u elements)\n", m->path, m->id, w[3], nd, w[1], count);
        free(b); return NULL;
    }
    *size = n; return b;
}

/* Guest calls (cdecl for RENDER, stdcall for RTLIB32's: the callee pops either way in this lifter's model
   only for stdcall, so every call restores the guest registers afterwards). */
static uint32_t guest(void (*fn)(void), int argc, const uint32_t *argv) {
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 16;
    for (int i = argc - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = argv[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;
    fn();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}
/* Run game script `id` with arguments, in a frame below the current one (as timertrace.c's test kill). */
static uint32_t script(uint32_t id, int argc, const uint32_t *argv) {
    uint32_t rt = RT(), fp = MEM32(rt + 0x35CFu), nfp = fp - 4u * 256u;
    for (int i = 0; i < 16; i++) MEM32(nfp - 4u * (uint32_t)i) = i < argc ? argv[i] : 0;
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    MEM32(rt + 0x35CFu) = nfp;
    g_esp -= 16;
    g_esp -= 4; MEM32(g_esp) = id;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001FCFE();
    uint32_t r = g_eax;
    MEM32(RT() + 0x35CFu) = fp;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}

/* Does a mod fit where the game's table p was? Same dimensions and columns, at least as many rows (the
   scripts read rows by number), and for a placement table (7 columns) every catalog row inside table 5843.
   Anything else is refused and the game's own table stays: a broken edit never stops a mission. */
static const char *fits(uint32_t p, const uint8_t *b) {
    const uint32_t *w = (const uint32_t *)b;
    if (w[4] != MEM32(p + 0x10u)) return "a different number of dimensions";
    if (w[4] >= 2 && w[11] != MEM32(p + 0x2Cu)) return "a different number of columns";
    if (w[10] < MEM32(p + 0x28u)) return "fewer rows than the game's (the mission's scripts use rows by number)";
    if (w[4] == 2 && w[11] == 7) {
        uint32_t cat = loaded[5843] && MEM32(loaded[5843] + 0x0Cu) == 5843u ? MEM32(loaded[5843] + 0x28u) : 1024u;
        for (uint32_t r = 0; r < w[10]; r++) {
            int32_t c = (int32_t)w[HDR / 4 + 7 * r];
            if (c < 0 || (uint32_t)c >= cat) return "an object that is not in the game's catalog";
        }
    }
    return NULL;
}
/* Put `b` where the game's table p was: a block from RTLIB32's allocator, the loader's fix-ups, p freed. */
static uint32_t swap_in(uint32_t p, uint32_t id, const uint8_t *b, uint32_t size, uint32_t psize) {
    uint32_t a[2] = { size, 0 }, q = guest(sub_1002B72A, 2, a);
    if (!q) { fprintf(stderr, "[maps] table %u: out of memory\n", id); return 0; }
    memcpy((void *)ADDR(q), b, size);
    MEM32(q) = q + HDR; MEM32(q + 8u) = 1;                       /* what the loader does to a table (0x10045A91) */
    uint32_t f[1] = { p }; guest(sub_1002B6C1, 1, f);
    if (psize) MEM32(psize) = size;
    if (id < 16384u) loaded[id] = q;
    return q;
}
static uint32_t map_lists(uint32_t id, uint32_t p, uint32_t psize);   /* 3. below */
static uint32_t pkg_table(uint32_t id, uint32_t p, uint32_t psize);

/* 1. ResLoadResource boundary. */
void gnome_load_resource(void);   /* modelimport.c: model mods, then the game's own ResLoadResource */
void gnome_res_load(void) {
    uint32_t id = MEM32(g_esp + 8), psize = MEM32(g_esp + 12);
    gnome_load_resource();          /* chained: a model mod can answer first; the map table check below sees its result */
    init();
    uint32_t p = g_eax;
    if (!on || !p) return;
    int table = MEM32(p + 0x0Cu) == id && MEM32(p) == p + HDR;      /* a type 11 table, as the loader left it */
    if (table && id < 16384u) loaded[id] = p;
    if (trace && table) { fprintf(stderr, "[maps] table %u loaded at %08X (%u x %u)\n", id, p, MEM32(p + 0x28u), MEM32(p + 0x2Cu)); fflush(stderr); }
    if (!table) return;
    uint32_t q = pkg_table(id, p, psize);                         /* a new map being played: its own table */
    if (q) { g_eax = q; return; }
    q = map_lists(id, p, psize);                                  /* the setup screen's map lists, with the new maps */
    if (q) { g_eax = q; p = q; }
    const mod_t *m = nmods ? find(id) : NULL;
    if (!m) return;
    uint32_t size = 0; uint8_t *b = read_table(m, &size);
    if (!b) { fprintf(stderr, "[maps] table %u: the game's own table is used\n", id); fflush(stderr); return; }
    const char *why = fits(p, b);
    if (why) { fprintf(stderr, "[maps] %ls has %s; the game's own table %u is used\n", m->path, why, id); free(b); fflush(stderr); return; }
    uint32_t old_rows = MEM32(p + 0x28u);
    q = swap_in(p, id, b, size, psize); free(b);
    if (q) { g_eax = q; fprintf(stderr, "[maps] table %u loaded from %ls: %u rows (game: %u)\n", id, m->path, MEM32(q + 0x28u), old_rows); }
    fflush(stderr);
}

/* 2. Live edits. */
static uint32_t object(uint32_t id) {
    uint32_t list = MEM32(CTX + 0x4A8u);
    if (!list || !id || id > 0x100000u) return 0;
    uint32_t table = MEM32(list + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u)) : 0;
}
static int32_t prop(uint32_t o, uint32_t p) { return (int32_t)MEM32(o + 0xECu + 16u * MEM32(o + 0xE4u) + 4u * p); }
static float *F(uint32_t a) { return (float *)ADDR(a); }

/* Move (dx, dz world units) and turn (a hundredths of a degree about (cx, cz), the new centre) every
   hotspot the object owns; off = disable them. */
static int hotspots(uint32_t id, float dx, float dz, int32_t a, float cx, float cz, int off) {
    uint32_t base = HS_BASE, n = HS_COUNT; int k = 0;
    if (!base || n > 4096u) return 0;
    double r = a * 3.14159265358979 / 18000.0, c = cos(r), s = sin(r);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t e = base + 0x44u * i;
        if (MEM32(e + 0x20u) != id) continue;
        k++;
        if (off) { MEM32(e + 0x14u) &= ~1u; continue; }
        uint32_t v = MEM32(e + 0x2Cu), vc = MEM32(e + 0x34u);
        float *pos = F(e + 4u);
        pos[0] += dx; pos[2] += dz;
        for (uint32_t j = 0; v && j < vc && j < 256u; j++) {
            float *p = F(v + 12u * j), x = p[0] + dx - cx, z = p[2] + dz - cz;
            p[0] = cx + (float)(x * c + z * s); p[2] = cz + (float)(-x * s + z * c);
        }
        if (a) { float x = pos[0] - cx, z = pos[2] - cz; pos[0] = cx + (float)(x * c + z * s); pos[2] = cz + (float)(-x * s + z * c); }
    }
    return k;
}

static void live(uint32_t id) {
    uint32_t q = id < 16384u ? loaded[id] : 0;
    const mod_t *m = find(id);
    if (!m) return;
    if (!q || MEM32(q + 0x0Cu) != id || MEM32(q) != q + HDR) {
        fprintf(stderr, "[maps] table %u changed but is not loaded; restart the mission to see it\n", id); return;
    }
    uint32_t size = 0; uint8_t *b = read_table(m, &size);
    if (!b) return;
    const int32_t *w = (const int32_t *)b;
    uint32_t rows = MEM32(q + 0x28u), cols = MEM32(q + 0x2Cu), stride = MEM32(q + 0x14u);
    uint32_t nrows = (uint32_t)w[10], ncols = (uint32_t)w[11], nstride = (uint32_t)w[5];
    if (MEM32(q + 0x10u) != 2 || w[4] != 2 || cols < 7 || ncols != cols || stride != cols || nstride != ncols) { fprintf(stderr, "[maps] table %u: not a placement table, not applied live\n", id); free(b); return; }
    int moved = 0, hidden = 0, later = 0;
    for (uint32_t r = 1; r < rows && r < nrows; r++) {
        int32_t *now = (int32_t *)ADDR(q + HDR + 4u * stride * r);
        const int32_t *want = w + HDR / 4 + nstride * r;
        if (now[0] != want[0] || (now[6] && !want[6])) { later++; continue; }   /* a new kind of object, or one never placed */
        uint32_t obj = (uint32_t)now[1], o = object(obj);
        if (now[6] == want[6] && now[2] == want[2] && now[3] == want[3] && now[4] == want[4] && now[5] == want[5]) continue;
        if (!o) { memcpy(now + 2, want + 2, 5 * 4); continue; }        /* not placed (yet): the row is all there is */
        int32_t cls = prop(o, 0);
        uint32_t a1[1] = { obj };
        script(433, 1, a1);                                          /* out of the collision cells, by the old row */
        if (!now[6] && want[6]) {
            memcpy(now + 2, want + 2, 5 * 4);
            uint32_t s[3] = { CTX, obj, 1 }; guest(sub_10114335, 3, s);
            int k = hotspots(obj, 0, 0, 0, 0, 0, 1);
            fprintf(stderr, "[maps] row %u (object %u, class %d): removed (%d hotspots off)\n", r, obj, cls, k);
            hidden++; continue;
        }
        float ox = F(o + 0x0Cu)[0], oy = F(o + 0x0Cu)[1], oz = F(o + 0x0Cu)[2];
        int32_t y = (int32_t)lrintf(oy * 100.0f);
        if (now[4] != want[4]) y = want[4] == 1 ? (int32_t)G(1846) : 0;
        int32_t turn = want[5] - now[5];
        memcpy(now + 2, want + 2, 5 * 4);
        uint32_t sp[5] = { CTX, obj, (uint32_t)want[2], (uint32_t)y, (uint32_t)want[3] }; guest(sub_10116C76, 5, sp);
        if (turn) { uint32_t ya[3] = { CTX, obj, (uint32_t)turn }; guest(sub_101143AF, 3, ya); }
        uint32_t up[3] = { CTX, obj, 1 }; guest(sub_1011821F, 3, up);
        float nx = F(o + 0x0Cu)[0], nz = F(o + 0x0Cu)[2];
        int k = hotspots(obj, nx - ox, nz - oz, turn, nx, nz, 0);
        uint32_t a2[2] = { obj, (uint32_t)cls }; script(428, 2, a2);  /* back into the cells, by the new row */
        fprintf(stderr, "[maps] row %u (object %u, class %d): moved (%.2f, %.2f) -> (%.2f, %.2f), turned %d, %d hotspots\n",
                r, obj, cls, ox, oz, nx, nz, turn, k);
        moved++;
    }
    if (nrows > rows) later += (int)(nrows - rows);
    fprintf(stderr, "[maps] table %u live: %d moved, %d removed%s\n", id, moved, hidden, later ? "; added or retyped objects need the mission restarted" : "");
    free(b);
}

void gnome_mapmod_tick(void) {
    init();
    if (!on || watch == INVALID_HANDLE_VALUE) return;
    if (RT()) missing_tick();
    if (trace && RT() && (int16_t)MEM16(0x1013CF40u) == 1) {        /* GNOME_TRACE_MAPS: where the player starts */
        static uint32_t told; uint32_t o = object(G(973));
        if (o && told != G(1848)) {
            told = G(1848);
            fprintf(stderr, "[maps] mission table %u: player unit %u at (%.0f, %.0f, %.0f), facing (%.2f, %.2f)\n", told, G(973),
                    F(o + 0x0Cu)[0] * 100.0f, F(o + 0x0Cu)[1] * 100.0f, F(o + 0x0Cu)[2] * 100.0f, F(o + 0x30u)[0], F(o + 0x30u)[2]);
            fflush(stderr);
        }
    }
    DWORD now = GetTickCount();
    if (WaitForSingleObject(watch, 0) == WAIT_OBJECT_0) { FindNextChangeNotification(watch); reload_due = (now + 400) | 1; }
    if (!reload_due || (int32_t)(now - reload_due) < 0) return;
    reload_due = 0;
    static mod_t old[256]; int nold = nmods; memcpy(old, mods, sizeof(mod_t) * (size_t)nmods);
    scan_all();
    if (RT() && !G(982) && !G(2430)) pkgs_rescan();                /* new maps: never in the middle of a network game */
    fprintf(stderr, "[maps] Maps changed: %d map mod(s), %d new map(s)\n", nmods, npkgs);
    int16_t state = RT() ? (int16_t)MEM16(0x1013CF40u) : 0;          /* 1 run, 2-3 in a frame, 4 paused, 5 redraw */
    uint32_t current = state >= 1 && state <= 5 ? G(1848) : 0;
    for (int i = 0; i < nmods; i++) {
        int changed = 1;
        for (int j = 0; j < nold; j++) if (old[j].id == mods[i].id && !wcscmp(old[j].path, mods[i].path) && !CompareFileTime(&old[j].stamp, &mods[i].stamp)) changed = 0;
        if (!changed) continue;
        if (mods[i].id != current) { fprintf(stderr, "[maps] table %u changed; it is used when its mission starts (now: table %u, 3D state %d)\n", mods[i].id, current, state); continue; }
        if (!live_on) fprintf(stderr, "[maps] table %u changed; live reload is off (GNOME_MAP_LIVE=0)\n", mods[i].id);
        else if (G(982)) fprintf(stderr, "[maps] table %u changed; not applied during a network game\n", mods[i].id);
        else live(mods[i].id);
    }
    for (int j = 0; j < nold; j++)                                    /* reverted: the loaded copy stays the mod's */
        if (!find(old[j].id)) fprintf(stderr, "[maps] table %u: mod removed; the game's own layout comes back when %s starts\n",
                                      old[j].id, old[j].id == current ? "the mission next" : "its mission");
    fflush(stderr);
}

/* 3. New maps for network games.

   A new map is a folder anywhere under Maps holding map.json and map.table (the map editor's "Save as a
   new map"). map.json: {"name", "description", "base": a network mission (43 Hell on Ice, 80 Desert Fury,
   45 Fields of Fire, 46 Fog of War: deathmatch; 41 Last Defense, 44 RedHot Bottleneck, 47 King of the Hill:
   team), "corners": [x0, x1, z0, z1], and for the editor "env" (the base map's ground and sky, which the
   game keeps)}. The base mission's scripts are the rules; the map brings its own placement table (at least
   the base table's rows: scripts use rows by number) and play area. The screen has eight rows (see
   more_rows below), one kept for "Missing map": 3 new deathmatch maps and 4 team maps fit.

   How the setup screen lists maps (scripts 7539/7540/7547/7552/7555/7556): table 7599 (deathmatch) or 7600
   (team) holds one mission number per row (G2187), lists 7595/7596 the names and 7597/7598 the descriptions
   (G2186/G2188; type 14, one 50-byte `format` statement per row that puts the text in string 16). The
   chosen row's mission goes into G2141/G2118, the host sends G2118 to every joiner in message 1008 (7746),
   and at LAUNCH script 8317 looks G2118 up in table 6984 (column 3, the start script).
   - Tables 7599/7600 get one row per new map when loaded; its "mission number" is the map's code:
     0x40000000 | base slot << 24 | 24 bits of an FNV-1a hash of map.json + map.table. So the host sends
     exactly which map, and which version of it, through the game's own message.
   - Lists 7595-7598 are copied with one extra row per new map and a spare (copies of row 0) and their slots pointed at
     the copies before the setup screen's scripts run; ExecStmt (0x1001F1F7, tools/patch_lift.py routes its
     callers to gnome_exec_stmt) runs a copied row as usual and then string 16 gets the map's own text.
   - At LAUNCH (8317) a code in G2118 picks the map and G2118 becomes the base mission, so 6984 finds the
     start script; script_2515 (play area) gets the map's corners, and the base mission's table loads as
     the map's table (when it is already loaded, its slot is pointed at the map's copy, and back at the
     next network LAUNCH).
   - A joiner whose maps don't include the host's code gets an extra row in the list, "Missing map", whose
     description says what to do, and a window at LAUNCH; it then plays the base mission's own layout.
   Off with the rest (GNOME_MAP_MODS=0). */
#define SLOT(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                  MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)
void sub_1001F1F7(void);    /* ExecStmt(stmt, &advance) */
void sub_100227EE(void);    /* string id -> pointer */

typedef struct { int mission; uint32_t table; int dm; } base_t;
static const base_t bases[7] = { {43, 9378, 1}, {80, 9389, 1}, {45, 9411, 1}, {46, 9423, 1}, {41, 9365, 0}, {44, 9400, 0}, {47, 9436, 0} };
typedef struct {
    wchar_t dir[MAX_PATH]; char name[48], desc[240]; int slot, dm; int32_t c[4]; uint32_t code, size; uint8_t *table;
} pkg_t;
static pkg_t pkgs[32];
static const pkg_t *active;                                  /* the new map being played */
static uint32_t missing_code;                                /* a joiner: the host's map we don't have */
static uint32_t ext_table[2], ext_rows[2];                   /* 7600 (team) / 7599 (deathmatch): block, game's rows */
typedef struct { uint32_t id, block, first, n, orig, size; } list_t;     /* a copied list: its extra rows start at `first` */
static list_t lists[4] = { {7596}, {7595}, {7598}, {7597} }; /* team names, dm names, team descriptions, dm ones */
static uint32_t swapped_base, swapped_orig;                  /* a base table whose slot points at a map's copy */

static const char *jfind(const char *j, const char *key) {
    char k[40]; _snprintf(k, sizeof k, "\"%s\"", key); k[39] = 0;
    const char *p = strstr(j, k); if (!p) return NULL;
    p += strlen(k); while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') p++;
    return p;
}
static int jnum(const char *j, const char *key, int32_t *out) { const char *p = jfind(j, key); if (!p) return 0; char *e; long v = strtol(p, &e, 10); if (e == p) return 0; *out = (int32_t)v; return 1; }
static void jstr(const char *j, const char *key, char *out, size_t size) {
    const char *p = jfind(j, key); size_t n = 0; out[0] = 0;
    if (!p || *p != '"') return;
    wchar_t w[256]; char u[512]; size_t k = 0;
    for (p++; *p && *p != '"' && k + 1 < sizeof u; p++) {
        if (*p == '\\' && p[1]) { p++; u[k++] = *p == 'n' ? ' ' : *p; } else u[k++] = *p;
    }
    u[k] = 0;
    MultiByteToWideChar(CP_UTF8, 0, u, -1, w, 256); w[255] = 0;           /* JSON is UTF-8, the game's text ANSI */
    WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)size, "?", NULL); out[size - 1] = 0;
    for (n = 0; out[n]; n++) if ((unsigned char)out[n] < 0x20) out[n] = ' ';
}
static uint8_t *slurp(const wchar_t *path, uint32_t *size) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFileSize(h, NULL), got = 0; uint8_t *b = n < (1u << 22) ? (uint8_t *)malloc(n + 1) : NULL;
    if (b && (!ReadFile(h, b, n, &got, NULL) || got != n)) { free(b); b = NULL; }
    CloseHandle(h); if (b) { b[n] = 0; *size = n; }
    return b;
}
static void load_pkg(const wchar_t *dir) {
    if (npkgs >= (int)(sizeof pkgs / sizeof *pkgs)) return;
    wchar_t path[MAX_PATH]; uint32_t jn = 0, tn = 0;
    _snwprintf(path, MAX_PATH, L"%s\\map.json", dir); path[MAX_PATH - 1] = 0;
    char *j = (char *)slurp(path, &jn); if (!j) return;
    _snwprintf(path, MAX_PATH, L"%s\\map.table", dir); path[MAX_PATH - 1] = 0;
    uint8_t *t = slurp(path, &tn);
    pkg_t *k = &pkgs[npkgs]; memset(k, 0, sizeof *k);
    int32_t base = 0;
    const char *why = NULL;
    jstr(j, "name", k->name, sizeof k->name); jstr(j, "description", k->desc, sizeof k->desc);
    const char *c = jfind(j, "corners");
    if (!jnum(j, "base", &base)) why = "no base mission";
    for (int i = 0; i < 7 && !why; i++) if (bases[i].mission == base) { k->slot = i; break; } else if (i == 6) why = "the base is not a network mission (43, 80, 45, 46, 41, 44 or 47)";
    if (!why && (!c || *c != '[' || sscanf(c, "[%d ,%d ,%d ,%d", &k->c[0], &k->c[1], &k->c[2], &k->c[3]) != 4 ||
                 k->c[1] - k->c[0] < 1200 || k->c[3] - k->c[2] < 1200 || k->c[1] - k->c[0] > 60000 || k->c[3] - k->c[2] > 60000)) why = "no usable corners [x0, x1, z0, z1]";
    if (!why && !t) why = "no map.table";
    if (!why) {
        const uint32_t *w = (const uint32_t *)t, *ref = loaded[bases[k->slot].table] ? (const uint32_t *)ADDR(loaded[bases[k->slot].table]) : NULL;
        if (tn < HDR || w[4] != 2 || w[11] != 7 || w[1] != tn - HDR || w[10] * 28u != tn - HDR || w[10] < 2) why = "map.table is not a placement table";
        else if (ref && w[10] < ref[10]) why = "map.table has fewer rows than its base map (the rules' scripts use rows by number)";
    }
    if (!k->name[0]) _snprintf(k->name, sizeof k->name, "New map");
    if (why) { fprintf(stderr, "[maps] new map %ls not used: %s\n", dir, why); free(j); free(t); return; }
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < jn; i++) h = (h ^ (uint8_t)j[i]) * 16777619u;
    for (uint32_t i = 0; i < tn; i++) h = (h ^ t[i]) * 16777619u;
    k->code = 0x40000000u | ((uint32_t)k->slot << 24) | (h & 0xFFFFFFu);
    int room = bases[k->slot].dm ? 3 : 4, have = 0;
    for (int i = 0; i < npkgs; i++) have += pkgs[i].dm == bases[k->slot].dm;
    if (have >= room) { fprintf(stderr, "[maps] new map %ls not listed: the setup screen has room for %d new %s maps\n", dir, room, bases[k->slot].dm ? "deathmatch" : "team"); free(j); free(t); return; }
    for (int i = 0; i < npkgs; i++) if (pkgs[i].code == k->code) { fprintf(stderr, "[maps] new map %ls is a copy of %ls, not listed twice\n", dir, pkgs[i].dir); free(j); free(t); return; }
    ((uint32_t *)t)[3] = bases[k->slot].table;                /* it is loaded in the base map's place */
    k->dm = bases[k->slot].dm; k->table = t; k->size = tn;
    wcsncpy(k->dir, dir, MAX_PATH - 1);
    fprintf(stderr, "[maps] new map \"%s\" (%s, rules of mission %d, %u objects) code %08X from %ls\n", k->name, k->dm ? "deathmatch" : "team", base, ((uint32_t *)t)[10] - 1u, k->code, dir);
    npkgs++; free(j);
}
static void scan_pkgs(const wchar_t *dir, int depth) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW f;
    _snwprintf(pat, MAX_PATH, L"%s\\disabled", dir); if (GetFileAttributesW(pat) != INVALID_FILE_ATTRIBUTES) return;
    _snwprintf(pat, MAX_PATH, L"%s\\map.json", dir); if (GetFileAttributesW(pat) != INVALID_FILE_ATTRIBUTES) { load_pkg(dir); return; }
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    HANDLE s = FindFirstFileW(pat, &f); if (s == INVALID_HANDLE_VALUE) return;
    do {
        if (f.cFileName[0] == L'.' || !(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || depth >= 6) continue;
        if (!_wcsicmp(f.cFileName, L"Backups") || (!depth && !_wcsicmp(f.cFileName, L"Replace"))) continue;
        wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, f.cFileName); scan_pkgs(sub, depth + 1);
    } while (FindNextFileW(s, &f));
    FindClose(s);
}
static void pkgs_rescan(void) {
    for (int i = 0; i < npkgs; i++) free(pkgs[i].table);
    npkgs = 0; active = NULL;
    scan_pkgs(maps_dir, 0);
}
static int count_mode(int dm) { int n = 0; for (int i = 0; i < npkgs; i++) n += pkgs[i].dm == dm; return n; }
static const pkg_t *nth(int dm, int k) { for (int i = 0; i < npkgs; i++) if (pkgs[i].dm == dm && !k--) return &pkgs[i]; return NULL; }
static const pkg_t *by_code(uint32_t code) { for (int i = 0; i < npkgs; i++) if (pkgs[i].code == code) return &pkgs[i]; return NULL; }
static int is_code(uint32_t v) { return (v & 0xF0000000u) == 0x40000000u && ((v >> 24) & 0xFu) < 7u; }

/* Tables 7599/7600 as they load: the game's rows, one per new map, and one spare for "Missing map". */
static uint32_t map_lists(uint32_t id, uint32_t p, uint32_t psize) {
    if (id != 7599u && id != 7600u) return 0;
    int dm = id == 7599u, n = count_mode(dm);
    uint32_t rows = MEM32(p + 0x28u), cols = MEM32(p + 0x2Cu), stride = MEM32(p + 0x14u);
    if (MEM32(p + 0x10u) != 2 || cols != 1 || stride != 1) return 0;
    uint32_t total = rows + (uint32_t)n + 1u, size = HDR + 4u * total;
    uint8_t *b = (uint8_t *)calloc(1, size);
    memcpy(b, (const void *)ADDR(p), HDR + 4u * rows);
    uint32_t *w = (uint32_t *)b;
    for (int k = 0; k < n; k++) w[HDR / 4 + rows + (uint32_t)k] = nth(dm, k)->code;
    w[1] = 4u * total; w[10] = rows + (uint32_t)n;               /* the spare row is counted only while needed */
    uint32_t q = swap_in(p, id, b, size, psize); free(b);
    if (!q) return 0;
    ext_table[dm] = q; ext_rows[dm] = rows;
    if (missing_code && dm == (G(1982) != 0)) { MEM32(q + HDR + 4u * (rows + (uint32_t)n)) = missing_code; MEM32(q + 0x28u) = rows + (uint32_t)n + 1u; }
    if (n) fprintf(stderr, "[maps] %s maps: %u of the game's + %d new\n", dm ? "deathmatch" : "team", rows, n);
    return q;
}
/* Lists 7595-7598 with a row per new map (+1 spare), pointed to before the setup screen's scripts run. */
/* Lists 7595-7598 (type 14: never unloaded, and RTLIB32's loader 0x100114E5 keeps a slot's non-zero +0, as
   fraglimit.c relies on too): loaded now if they aren't, then the slot points at a copy with the extra rows. */
void sub_1001186A(void);    /* RTLIB32: load resource (id, type) if its slot is empty, stdcall */
void *hle_alloc(uint32_t n);

/* The setup screen has eight row boxes but only four rows of text: list 7579 gives row k's sprite (7582, 7584,
   7586, 7588), list 7580 its text (7583 .. 7589; 7557 highlights the chosen row as sprite + 1), so a fifth map
   needs a sprite and a text that don't exist in the title. They are added as resources the way RTLIB32 keeps
   its own: the resource index (handle MEM32(RT+0xBCC): pages of 6500 ten-byte entries {u16 type | pack << 8,
   u32 offset, u32 size} at +0x19C) is opened with 5500 spare ids past the title's (+0x3C8; the count at +0x458
   includes them) for resources made at run time, which take the first free ones from the bottom. Ours are
   taken from the top, only where the entry and its slot are empty: a sprite n and its text n + 1. The sprite
   names its text, so it is a copy of 7588 with the new text id; the text a copy of 7589. ResLoadResource
   (0x10045893) takes the offset of an id past the title's (+0x464) as the address of data made at run time,
   so the entries hold the copies' addresses. Lists 7579/7580 get an item per extra row, and at 7543 (the screen is open: 7539 ran `load 7578`,
   its sprite group) the new sprites are loaded the same way. Nothing in the title changes. */
enum { IDX_PAGE = 6500, MAX_ROWS = 8 };
static uint32_t row_text[MAX_ROWS];         /* text id per data row; 0-3 the title's own */
static uint32_t idx_entry(uint32_t h, uint32_t id) { uint32_t pg = MEM32(h + 0x19Cu + 4u * (id / IDX_PAGE)); return pg ? pg + (id % IDX_PAGE) * 10u : 0; }
static int id_free(uint32_t h, uint32_t id) {
    uint32_t e = idx_entry(h, id), s = SLOT(id);
    return e && s && !MEM16(e) && !MEM32(e + 2u) && !MEM32(e + 6u) && !MEM32(s) && !MEM32(s + 4u) && !MEM32(s + 8u);
}
static void set_entry(uint32_t h, uint32_t id, uint16_t type, const uint8_t *data, uint32_t size, uint32_t buf_base) {
    uint8_t *copy = (uint8_t *)hle_alloc(size);
    memcpy(copy, data, size);
    uint32_t e = idx_entry(h, id), off = hle_va(copy) - buf_base;
    MEM16(e) = type; MEM32(e + 2u) = off; MEM32(e + 6u) = size;
}
static void more_rows(void) {
    static int done;
    if (done) return;
    done = 1;
    if (trace) { uint32_t h = MEM32(RT() + 0xBCCu);
        fprintf(stderr, "[maps] index count %u base %u pages %08X %08X %08X slots %08X %08X %08X\n", MEM32(h + 0x458u), MEM32(h + 0x3C8u), MEM32(h + 0x19Cu), MEM32(h + 0x1A0u), MEM32(h + 0x1A4u),
                MEM32(RT() + 0x3167u), MEM32(RT() + 0x316Bu), MEM32(RT() + 0x316Fu));
        static const uint32_t ids[] = { 9438, 9439, 9440, 9441, 10000, 12000, 14000, 14930, 14939 };
        for (int i = 0; i < 9; i++) { uint32_t id = ids[i], e = MEM32(h + 0x19Cu + 4u * (id / IDX_PAGE)) + (id % IDX_PAGE) * 10u, s = SLOT(id);
            fprintf(stderr, "[maps]   id %u: entry %04X %08X %u slot %08X %08X %08X\n", id, MEM16(e), MEM32(e + 2), MEM32(e + 6), s ? MEM32(s) : 0, s ? MEM32(s + 4) : 0, s ? MEM32(s + 8) : 0); }
        fflush(stderr); }
    uint32_t h = MEM32(RT() + 0xBCCu), ls[2] = { SLOT(7579), SLOT(7580) }, lp[2], s88 = SLOT(7588), s89 = SLOT(7589);
    if (!h || !ls[0] || !ls[1] || !s88 || !s89) return;
    static const uint32_t want[4][2] = { {7579, 14}, {7580, 14}, {7588, 20}, {7589, 21} };
    for (int i = 0; i < 4; i++) { uint32_t a[2] = { want[i][0], want[i][1] }; guest(sub_1001186A, 2, a); }
    lp[0] = MEM32(ls[0]); lp[1] = MEM32(ls[1]);
    if (!lp[0] || !lp[1] || MEM32(ls[0] + 4u) != 4u * 34u || MEM32(ls[1] + 4u) != 4u * 34u || MEM16(lp[1]) != 0xA9u ||
        MEM32(lp[0] + 3u * 34u + 10u) != 7588u || MEM32(lp[1] + 3u * 34u + 10u) != 7589u ||
        !MEM32(s88) || !MEM32(s89) || MEM32(MEM32(s88) + 38u) != 7589u) {
        fprintf(stderr, "[maps] setup screen rows are not the 1997 ones; 4 rows kept (%u %u %08X %u %u %u %u %u)\n", MEM32(ls[0] + 4u), MEM32(ls[1] + 4u),
                lp[1] ? MEM16(lp[1]) : 0, lp[0] ? MEM32(lp[0] + 112u) : 0, lp[1] ? MEM32(lp[1] + 112u) : 0, MEM32(s88 + 4u), MEM32(s89 + 4u), MEM32(s88) ? MEM32(MEM32(s88) + 38u) : 0); return;
    }
    uint32_t base = lp[1] - MEM32(idx_entry(h, 7580) + 2u);                        /* where the script buffer is */
    uint8_t spr[74], txt[40], *list[2];
    uint32_t e88 = idx_entry(h, 7588), e89 = idx_entry(h, 7589);
    if (MEM16(e88) != 20u || MEM32(e88 + 6u) != 74u || MEM16(e89) != 21u || MEM32(e89 + 6u) != 40u) { fprintf(stderr, "[maps] rows 7588/7589 not as in 1997; 4 rows kept\n"); return; }
    memcpy(spr, (const void *)ADDR(base + MEM32(e88 + 2u)), 74);    /* the title's own bytes (a text's slot holds its bitmap) */
    memcpy(txt, (const void *)ADDR(base + MEM32(e89 + 2u)), 40);

    for (int i = 0; i < 2; i++) { list[i] = (uint8_t *)hle_alloc(MAX_ROWS * 34u); memcpy(list[i], (const void *)ADDR(lp[i]), 4u * 34u); }
    for (int k = 0; k < 4; k++) row_text[k] = MEM32(lp[1] + 34u * k + 10u);
    int added = 4;
    uint32_t n = MEM32(h + 0x458u);
    for (int k = 4; k < MAX_ROWS; k++) {
        while (n >= 2u && n > MEM32(h + 0x458u) - MEM32(h + 0x3C8u) && !(id_free(h, n - 2u) && id_free(h, n - 1u))) n--;
        if (n < 2u || n <= MEM32(h + 0x458u) - MEM32(h + 0x3C8u)) break;
        n -= 2u;
        uint32_t t = n + 1u;
        memcpy(spr + 38, &t, 4);
        set_entry(h, n, 20, spr, 74, 0);
        set_entry(h, t, 21, txt, 40, 0);         /* ResLoadResource (0x10045893) takes the offset of an id past the title's as an address */
        for (int i = 0; i < 2; i++) { uint32_t v = i ? t : n; memcpy(list[i] + 34u * k, list[i] + 34u * 3u, 34); memcpy(list[i] + 34u * k + 10u, &v, 4); }
        row_text[k] = t; added = k + 1;
    }
    for (int i = 0; i < 2; i++) { MEM32(ls[i]) = hle_va(list[i]); MEM32(ls[i] + 4u) = 34u * (uint32_t)added; }
    if (added > 4) fprintf(stderr, "[maps] setup screen: %d map rows (the title has 4; sprites/texts %u..%u added)\n", added, row_text[added - 1] - 1u, row_text[4]);
    else fprintf(stderr, "[maps] setup screen: no free resource ids, 4 map rows\n");
}
static void ensure_lists(void) {
    more_rows();
    for (int i = 0; i < 4; i++) {
        list_t *l = &lists[i]; uint32_t s = SLOT(l->id), n = (uint32_t)count_mode(i & 1) + 1u;
        if (!s || (l->block && MEM32(s) == l->block && l->n == n)) continue;
        if (!(l->block && MEM32(s) == l->block)) {
            uint32_t a[2] = { l->id, 14 }; guest(sub_1001186A, 2, a);
            l->orig = MEM32(s); l->size = MEM32(s + 4u);
        }
        if (!l->orig || l->size < 50u || l->size % 50u || MEM16(l->orig) != 0xC0u) continue;
        uint8_t *b = (uint8_t *)hle_alloc(l->size + 50u * n);          /* host memory the guest can see; kept */
        memcpy(b, (const void *)ADDR(l->orig), l->size);
        for (uint32_t k = 0; k < n; k++) memcpy(b + l->size + 50u * k, (const void *)ADDR(l->orig), 50);
        l->block = hle_va(b); l->first = l->block + l->size; l->n = n;
        MEM32(s) = l->block; MEM32(s + 4u) = l->size + 50u * n;
        if (trace) fprintf(stderr, "[maps] list %u: %u rows + %u\n", l->id, l->size / 50u, n);
    }
}
static void missing_text(char *out, size_t size, int desc) {
    if (desc) _snprintf(out, size, "The host's map (%06X) is not on this PC, or is another version. Get it in "
                        "the launcher (Mods > Mod browser) or from the host.", missing_code & 0xFFFFFFu);
    else _snprintf(out, size, "Missing map (%06X)", missing_code & 0xFFFFFFu);
    out[size - 1] = 0;
}
/* ExecStmt boundary: a copied list row runs as usual (it sets string 16), then gets its own text. */
void gnome_exec_stmt(void) {
    uint32_t st = MEM32(g_esp + 4);
    sub_1001F1F7();
    if (trace) for (int i = 0; i < 4; i++) if (lists[i].block && st >= lists[i].block && st < lists[i].first + 50u * lists[i].n)
        { fprintf(stderr, "[maps] list %u row %u ran\n", lists[i].id, (st - lists[i].block) / 50u); fflush(stderr); }
    for (int i = 0; i < 4; i++) {
        const list_t *l = &lists[i];
        if (!l->block || st < l->first || st >= l->first + 50u * l->n || (st - l->first) % 50u) continue;
        int dm = i & 1, desc = i >= 2; uint32_t k = (st - l->first) / 50u;
        const pkg_t *m = nth(dm, (int)k);
        char text[256];
        if (m) _snprintf(text, sizeof text, "%s", desc ? (m->desc[0] ? m->desc : "A new map made with the map editor.") : m->name);
        else missing_text(text, sizeof text, desc);
        text[255] = 0;
        uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
        g_esp -= 0x40u; g_esp -= 4; MEM32(g_esp) = 16; g_esp -= 4; MEM32(g_esp) = 0;
        sub_100227EE();
        uint32_t s = g_eax;
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
        if (s) { size_t n = strlen(text); if (n > 255) n = 255; memcpy((void *)ADDR(s), text, n); MEM8(s + n) = 0; }
        break;
    }
}
/* The base map's table while a new map is played (pkg_table at load, or its slot when already loaded). */
static uint32_t pkg_table(uint32_t id, uint32_t p, uint32_t psize) {
    if (!active || id != bases[active->slot].table) return 0;
    const char *why = fits(p, active->table);
    if (why) { fprintf(stderr, "[maps] new map \"%s\" has %s; the base map is played\n", active->name, why); return 0; }
    uint32_t q = swap_in(p, id, active->table, active->size, psize);
    if (q) fprintf(stderr, "[maps] table %u loaded from new map \"%s\": %u rows\n", id, active->name, MEM32(q + 0x28u));
    return q;
}
static void point_base_table(void) {
    if (swapped_base) {                                       /* back to the game's own table first */
        uint32_t s = SLOT(swapped_base); if (s && swapped_orig) { MEM32(s) = swapped_orig; loaded[swapped_base] = swapped_orig; }
        swapped_base = swapped_orig = 0;
    }
    if (!active) return;
    uint32_t id = bases[active->slot].table, s = SLOT(id), p = s ? MEM32(s) : 0;
    if (!p || MEM32(p + 0x0Cu) != id || MEM32(p) != p + HDR) return;   /* not loaded yet: pkg_table does it */
    const char *why = fits(p, active->table);
    if (why) { fprintf(stderr, "[maps] new map \"%s\" has %s; the base map is played\n", active->name, why); return; }
    uint32_t a[2] = { active->size, 0 }, q = guest(sub_1002B72A, 2, a);
    if (!q) return;
    memcpy((void *)ADDR(q), active->table, active->size); MEM32(q) = q + HDR; MEM32(q + 8u) = 1;
    swapped_base = id; swapped_orig = p; MEM32(s) = q; loaded[id] = q;
    fprintf(stderr, "[maps] table %u (loaded) now new map \"%s\"\n", id, active->name);
}
/* Script boundary (timertrace.c gnome_exec_script, before each script runs). */
void gnome_mapmod_enter(uint32_t sid) {
    if (!inited) init();
    if (!on || !RT()) return;
    if (sid == 7543u || (sid == 7551u && row_text[4])) {
        /* 7543: the network screen is open (7539 ran `load 7578`, its sprite group): ours are loaded too.
           7551: the screen closes (it runs `unload 7578`, statement 0xDF): ours go with it. */
        int closing = sid == 7551u;
        if (!closing) more_rows();
        for (int k = 4; k < MAX_ROWS && row_text[k]; k++) {             /* the sprite loads its text, as in the group */
            uint8_t st[8] = { closing ? 0xDF : 0x75, 0 }; uint32_t id = row_text[k] - 1u; memcpy(st + 2, &id, 4);
            uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
            uint32_t at = (g_esp - 0x400u) & ~3u, adv = at - 8u;
            if (trace) { fprintf(stderr, "[maps] %s %u\n", closing ? "unload" : "load", id); fflush(stderr); }
            memcpy((void *)ADDR(at), st, sizeof st);
            g_esp = adv - 16u; g_esp -= 4; MEM32(g_esp) = adv; g_esp -= 4; MEM32(g_esp) = at; g_esp -= 4; MEM32(g_esp) = 0;
            sub_1001F1F7();
            g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
            if (trace && !closing) { uint32_t s = SLOT(id), o = SLOT(7588), s1 = SLOT(id + 1), o1 = SLOT(7589);
                fprintf(stderr, "[maps] sprite %u slot %08X: %08X %08X %08X (7588: %08X %08X %08X) text %08X %08X %08X (7589: %08X %08X %08X)\n", id, s,
                        s ? MEM32(s) : 0, s ? MEM32(s + 4) : 0, s ? MEM32(s + 8) : 0, MEM32(o), MEM32(o + 4), MEM32(o + 8),
                        s1 ? MEM32(s1) : 0, s1 ? MEM32(s1 + 4) : 0, s1 ? MEM32(s1 + 8) : 0, MEM32(o1), MEM32(o1 + 4), MEM32(o1 + 8)); fflush(stderr); }
        }
    }
    if (sid >= 7539u && sid <= 7556u) {
        ensure_lists();
        if (trace) { fprintf(stderr, "[maps] script %u: G2186 %u G2187 %u G2188 %u G2189 %u G2185 %u slots", sid, G(2186), G(2187), G(2188), G(2189), G(2185));
                     for (int i = 0; i < 4; i++) { uint32_t s = SLOT(lists[i].id); fprintf(stderr, " %u:%08X/%u%s", lists[i].id, s ? MEM32(s) : 0, s ? MEM32(s + 4) : 0, s && lists[i].block && MEM32(s) == lists[i].block ? "*" : ""); }
                     fprintf(stderr, "\n"); fflush(stderr); }
    }
    if (sid == 8317u && G(982)) {                           /* LAUNCH of a network game */
        uint32_t m = G(2118);
        active = is_code(m) ? by_code(m) : NULL;
        if (is_code(m)) {
            int slot = (int)((m >> 24) & 0xFu);
            G(2118) = (uint32_t)bases[slot].mission; G(2141) = (uint32_t)bases[slot].mission;
            if (active) fprintf(stderr, "[maps] playing new map \"%s\" (code %08X, rules of mission %d)\n", active->name, m, bases[slot].mission);
            else {
                fprintf(stderr, "[maps] the host's map %08X is not installed here; playing mission %d's own layout\n", m, bases[slot].mission);
                if (getenv("NATIVE32_HEADLESS") || getenv("GNOME_NATIVE_PROBE"))
                    fprintf(stderr, "[maps] (test run: the missing-map window is not shown)\n");
                else MessageBoxA(NULL, "The host is playing a new map that is not installed on this PC, or another version of it.\n\n"
                            "This game will use the original layout of the map it is based on, so it will not match the host's.\n"
                            "Get the map from the host, or in the launcher: Mods > Mod browser.", "G-Nome: missing map", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
            }
        }
        point_base_table();
        fflush(stderr);
    }
    if (active && sid == 2515u) {                               /* script_2515(x1, x0, z1, z0): the play area */
        uint32_t fp = MEM32(RT() + 0x35CFu);
        if (trace) fprintf(stderr, "[maps] 2515 args %d %d %d %d\n", (int)MEM32(fp), (int)MEM32(fp - 4), (int)MEM32(fp - 8), (int)MEM32(fp - 12));
        MEM32(fp) = (uint32_t)active->c[1]; MEM32(fp - 4) = (uint32_t)active->c[0]; MEM32(fp - 8) = (uint32_t)active->c[3]; MEM32(fp - 12) = (uint32_t)active->c[2];
    }
}
/* A joiner: the host's map (G2118, from message 1008) that this copy doesn't have gets the spare row. */
static void missing_tick(void) {
    uint32_t m = G(2118); int dm = G(1982) != 0;
    uint32_t want = G(2430) == 2u && is_code(m) && !by_code(m) ? m : 0u;
    static int last_dm = -1;
    if (want == missing_code && dm == last_dm) return;
    if (want != missing_code && want) fprintf(stderr, "[maps] the host's map %08X is not installed here (missing, or another version)\n", want);
    last_dm = dm;
    for (int d = 0; d < 2; d++) if (ext_table[d] && MEM32(ext_table[d] + 0x0Cu) == (d ? 7599u : 7600u)) {
        uint32_t q = ext_table[d], base = ext_rows[d] + (uint32_t)count_mode(d);
        MEM32(q + 0x28u) = base;
        if (want && d == dm) { MEM32(q + HDR + 4u * base) = want; MEM32(q + 0x28u) = base + 1u; }
    }
    missing_code = want; fflush(stderr);
}
