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

   3. New maps for network games (below). 4. Settings a table has no column for, from a JSON file next to
      the mod (or the new map's map.json): the map's look (a row of table 2512: sky, palette, fog, ground)
      and, per unit row, a side and orders (guard, patrol, hunt, follow), applied with the game's own
      scripts (part 4 below has the details; GNOME_MAP_UNITS=0 turns the units part off).

   GNOME_MAP_MODS=0 turns all of it off. Logs [maps] and [units] lines. */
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
static uint32_t loaded[16384];
static uint32_t game_rows[16384];                 /* the game's own row count of a table a mod replaced */                    /* where each table was loaded (id -> block), for live edits */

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
static void units_tick(void);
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
    if (id < 16384u && MEM32(p + 0x10u) == 2) game_rows[id] = MEM32(p + 0x28u);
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

#define SLOT(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                  MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)

/* GNOME_TRACE_UNITS=row,row,...: every 2 s in play, what those rows' units (and the player's) are doing. */
static uint32_t tcell(uint32_t tid, uint32_t r, uint32_t c) {
    uint32_t s = SLOT(tid), b = s ? MEM32(s) : 0;
    if (!b || MEM32(b + 0x10u) != 2 || r >= MEM32(b + 0x28u) || c >= MEM32(b + 0x2Cu)) return 0;
    return MEM32(MEM32(b) + 4u * (r * MEM32(b + 0x14u) + c));
}
static uint32_t trows(uint32_t tid) { uint32_t s = SLOT(tid), b = s ? MEM32(s) : 0; return b && MEM32(b + 0x10u) == 2 ? MEM32(b + 0x28u) : 0; }
static void unit_line(const char *tag, uint32_t id) {
    uint32_t o = object(id);
    if (!o) { fprintf(stderr, "[units] %s unit %u: gone\n", tag, id); return; }
    int32_t t58 = prop(o, 58), cur = prop(o, 60), t85 = prop(o, 85), t66 = prop(o, 66);
    int32_t task = cur >= 0 && t58 ? (int32_t)tcell((uint32_t)t58, (uint32_t)cur, 0) : 0, target = cur >= 0 && t58 ? (int32_t)tcell((uint32_t)t58, (uint32_t)cur, 3) : 0;
    int32_t full = 0, left = 0, ammo = 0;
    for (uint32_t r = 0, n = t85 ? trows((uint32_t)t85) : 0; r < n && r < 64; r++) { full += (int32_t)tcell((uint32_t)t85, r, 2); left += (int32_t)tcell((uint32_t)t85, r, 3); }
    for (uint32_t r = 0, n = t66 ? trows((uint32_t)t66) : 0; r < n && r < 16; r++) ammo += (int32_t)tcell((uint32_t)t66, r, 3);
    fprintf(stderr, "[units] %s unit %u class %d at (%.0f, %.0f) p77 %d p54 %d p113 %d p115 %d p40 %d task %d (row %d, target %d) health %d/%d ammo %d p133 %d lod %d\n",
            tag, id, prop(o, 0), F(o + 0x0Cu)[0] * 100.0f, F(o + 0x0Cu)[2] * 100.0f, prop(o, 77), prop(o, 54), prop(o, 113), prop(o, 115), prop(o, 40),
            task, cur, target, left, full, ammo, prop(o, 133), prop(o, 92));
}
static void trace_units(void) {
    static const char *e; static int got; static DWORD next;
    if (!got) { got = 1; e = getenv("GNOME_TRACE_UNITS"); }
    if (!e || !RT() || (int16_t)MEM16(0x1013CF40u) != 1) return;
    DWORD now = GetTickCount(); if (next && (int32_t)(now - next) < 0) return; next = (now + 2000) | 1;
    uint32_t t = G(1848);
    unit_line("player", G(973));
    for (const char *p = e; *p; ) {
        char *end; long r = strtol(p, &end, 10); if (end == p) break;
        char tag[16]; _snprintf(tag, sizeof tag, "row %ld", r); tag[15] = 0;
        uint32_t id = t ? tcell(t, (uint32_t)r, 1) : 0;
        if (id) unit_line(tag, id); else fprintf(stderr, "[units] %s: not placed\n", tag);
        p = *end ? end + 1 : end;
    }
    fflush(stderr);
}

static void test_destroy(void);
static void test_call(void);
static void setprop(uint32_t u, int32_t p, int32_t v);
void gnome_mapmod_tick(void) {
    init();
    if (RT()) { test_destroy(); test_call(); }
    if (!on || watch == INVALID_HANDLE_VALUE) return;
    if (RT()) { missing_tick(); units_tick(); trace_units(); }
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
   the base table's rows: scripts use rows by number) and play area. The list shows eight rows at a time and
   scrolls (the 1997 scripts 7552-7561 already keep an offset, G2182, over G2189 rows); each row needs a name
   sprite, which more_rows below makes, up to MAX_ROWS in all, one kept for "Missing map": 35 new deathmatch
   maps and 36 team maps fit (32 new maps in all).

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
void sub_1001F1F7(void);    /* ExecStmt(stmt, &advance) */
void sub_100227EE(void);    /* string id -> pointer */

typedef struct { int mission; uint32_t table; int dm; } base_t;
static const base_t bases[7] = { {43, 9378, 1}, {80, 9389, 1}, {45, 9411, 1}, {46, 9423, 1}, {41, 9365, 0}, {44, 9400, 0}, {47, 9436, 0} };
typedef struct {
    wchar_t dir[MAX_PATH]; char name[48], desc[240]; int slot, dm; int32_t c[4]; uint32_t code, size; uint8_t *table; char *json;
} pkg_t;
enum { MAX_ROWS = 40 };                                     /* the network setup list's rows (more_rows) */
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
    int room = MAX_ROWS - (bases[k->slot].dm ? 4 : 3) - 1, have = 0;    /* the list's rows: the game's maps, new ones, "Missing map" */
    for (int i = 0; i < npkgs; i++) have += pkgs[i].dm == bases[k->slot].dm;
    if (have >= room) { fprintf(stderr, "[maps] new map %ls not listed: the setup screen has room for %d new %s maps\n", dir, room, bases[k->slot].dm ? "deathmatch" : "team"); free(j); free(t); return; }
    for (int i = 0; i < npkgs; i++) if (pkgs[i].code == k->code) { fprintf(stderr, "[maps] new map %ls is a copy of %ls, not listed twice\n", dir, pkgs[i].dir); free(j); free(t); return; }
    ((uint32_t *)t)[3] = bases[k->slot].table;                /* it is loaded in the base map's place */
    k->dm = bases[k->slot].dm; k->table = t; k->size = tn;
    wcsncpy(k->dir, dir, MAX_PATH - 1);
    fprintf(stderr, "[maps] new map \"%s\" (%s, rules of mission %d, %u objects) code %08X from %ls\n", k->name, k->dm ? "deathmatch" : "team", base, ((uint32_t *)t)[10] - 1u, k->code, dir);
    k->json = j; npkgs++;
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
    for (int i = 0; i < npkgs; i++) { free(pkgs[i].table); free(pkgs[i].json); }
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
enum { IDX_PAGE = 6500 };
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
static void look_enter(void);
static uint32_t us_table;                        /* units below; the mission table whose units are set */
static uint32_t net_row(uint32_t row);
enum { MAX_SWAPS = 4096 };
static uint32_t ni_table, ni_n, ni_from[MAX_SWAPS], ni_to[MAX_SWAPS];   /* network ids: rows that traded places */
static void team_spawns(int enter);
void gnome_mapmod_enter(uint32_t sid) {
    if (sid == 5948u) team_spawns(1);
    if (sid == 2078u && trace && RT() && G(982)) {                /* an object is destroyed: which, in file rows */
        uint32_t u = MEM32(MEM32(RT() + 0x35CFu)), o = object(u), id = o ? (uint32_t)prop(o, 11) : 0;
        uint32_t file = 0, t = G(1848);
        if (id && tcell(t, id, 1) == u) {
            file = id;
            if (t == ni_table) for (uint32_t i = 0; i < ni_n; i++) { if (ni_to[i] == id) { file = ni_from[i]; break; } if (ni_from[i] == id) { file = ni_to[i]; break; } }
        }
        fprintf(stderr, "[maps] 2078 destroys unit %u (class %d, network id %u, file row %u)\n", u, o ? prop(o, 0) : -1, id, file);
    }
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
    if (sid == 2523u) look_enter();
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

/* 4. What placed units do, and the map's look (environment).

   What a placed unit does on its own (tested, GNOME_TRACE_UNITS; MAPS.md "What objects do on their own"):
   script 2043 places a vehicle or a turret with property 77 = -1 (a computer pilot) and puts it in the unit
   list; every mission's setup then runs script_2530(mission, table, mode), which gives every row's unit
   (not the player's) team 0 (property 54) and the death handler 2278, and only then makes the mission's own
   enemies hostile (script_2094(unit, side 115, team 54, pilot 77), e.g. 1-1's rows 2-6 to side 2, team 2).
   Hostility is script_2080: two units fight when their IFF codes (property 113, G1225[team % 8], set by
   script_406) differ and neither is 0; a pilot on foot by team. So in a campaign mission an added HAWC
   carries the player's own code and is his ally (it hunts the mission's enemies and anything else hostile
   within its sight, property 40, through the idle scan 2339 -> 2347, a guard task as wide as its sight);
   turrets and rocket towers set their own side (script 4550/4601: side 1, another code) and shoot at the
   vehicles of every other code, the added HAWCs and the mission's enemies included, but not at a pilot on
   foot (compared by team, and theirs is set to 0 like the player's); a pop-up turret (class 234) stays shut and does nothing until a
   control building wakes it (script 2127: guard task 2024 radius 2000, update script 1743, hook G991 =
   2128 opens it to fire).

   A map can say otherwise for any of its rows: "units" in map.json (a new map) or in
   <table id> <name>.json next to a map mod's .table, each {"row": n, "side": "enemy" | "friendly" |
   "neutral", "do": "guard" | "patrol" | "hunt" | "follow", "radius": script units, "path": [rows]}. Applied
   once the mission is in play (after its own setup), with the game's own scripts and task externs:
   - side: script_2094 as the missions do. Enemy = the team of the mission's own hostile units (found in the
     table; team 2 if there are none), friendly = the player's team, neutral = IFF code 0, which script_2080
     never counts as hostile in either direction. Network games: enemy = team 6 (no player's), friendly is
     treated as neutral (there is no one player to side with). The side is set on every copy (so all agree
     who is hostile); the orders only on the host, whose AI runs the computer's units (script 419).
     "team1" to "team4": that team of a team game (script_2094 with team 0-3), so it carries the IFF code
     team play gives that team's players (script 5940: G1225[team]) and fights the other teams.
   - respawn: seconds (5-600), network games: the row comes back that long after its unit is destroyed
     (respawn_tick).
   - core: true, on a team unit in a team game: when it is destroyed, its team loses (script 5991).
   - do: the orders the game's radio gives a wingman (script 1991): guard = task 2024 (attack what comes within
     `radius`, default 3000), hunt = task 2019 on the player's unit (G973, renewed when he changes unit; in
     a network game the nearest player's, from the game's unit list G781, switching when another is 1500 nearer),
     follow = task 2018 (distance 1000), patrol = task 2016 ("come to me") to each row of `path` in turn, looking
     out on the way with script_2015 as the guard task does (an enemy within `radius` is attacked first, then
     it carries on; the next point once within 600). A pop-up turret given a
     side or an order is woken as script 2127 wakes it.
   The look: "look": a row of table 2512 (0-15: sky, palette, fog; its column 6 the environment 0-3 that
   picks the ground tiles, the ridges' rock and the background colour). script_2523(mission, table,
   environment) is given that environment and script_2513(look) is run as it starts, so the whole map is
   laid out in it. Objects keep their own textures, which use the environment's 60 palette colours
   (186-245): the editor offers to swap trees, rocks and river pieces for the new environment's own.
   GNOME_MAP_UNITS=0 turns the units part off. GNOME_TRACE_UNITS=row,row logs those rows every 2 s. */
void sub_1001F1F7(void);
typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, cur, fp; } regs_t;
static void regs_save(regs_t *r) { r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx; r->esp = g_esp; r->ebp = g_ebp; r->esi = g_esi; r->edi = g_edi; r->cur = g_cur_func; r->fp = MEM32(RT() + 0x35CFu); }
static void regs_load(const regs_t *r) { MEM32(RT() + 0x35CFu) = r->fp; g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx; g_esp = r->esp; g_ebp = r->ebp; g_esi = r->esi; g_edi = r->edi; g_cur_func = r->cur; }
/* A plugin function (render.*) by its call id, through an expression statement (0xAF: 01 constants, 0D call). */
enum { X_SETPROP = 0x174, X_SETUPDATE = 0x17C, X_SETTASKFIELD = 0x19F, X_CLEARTASKS = 0x1A1, X_SETCURRENT = 0x1A3 };
static void ext(uint32_t fid, int argc, const int32_t *a) {
    uint8_t eb[160]; int en = 6;
    eb[0] = 0xAF; eb[1] = 0;
    eb[en++] = 0x01; memcpy(eb + en, &fid, 4); en += 4;
    for (int i = 0; i < argc; i++) { eb[en++] = 0x01; memcpy(eb + en, &a[i], 4); en += 4; }
    eb[en++] = 0x0D; memset(eb + en, 0, 4); memcpy(eb + en + 4, &argc, 4); en += 8;
    eb[en++] = 0; if (en & 1) eb[en++] = 0;
    uint32_t n = (uint32_t)en; memcpy(eb + 2, &n, 4);
    regs_t r; regs_save(&r);
    uint32_t nfp = r.fp - 4u * 256u;
    for (int i = 0; i < 16; i++) MEM32(nfp - 4u * (uint32_t)i) = 0;
    MEM32(RT() + 0x35CFu) = nfp;
    uint32_t at = (r.esp - 0x400u - n) & ~3u, adv = at - 8u;
    memcpy((void *)ADDR(at), eb, n);
    g_esp = adv - 16u; g_esp -= 4; MEM32(g_esp) = adv; g_esp -= 4; MEM32(g_esp) = at; g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001F1F7();
    regs_load(&r);
}
static void setprop(uint32_t u, int32_t p, int32_t v) { int32_t a[3] = { (int32_t)u, p, v }; ext(X_SETPROP, 3, a); }
static void task(uint32_t u, int32_t script_id, int32_t target, int32_t a4, int32_t a5) {
    int32_t a[9] = { (int32_t)u, script_id, 5, target, a4, a5, 0, 0, 0 }; ext(X_SETCURRENT, 9, a);
}

/* The settings of the map whose table this is: the new map being played, or the map mod's .json. */
static char *settings_json(uint32_t id) {
    if (active && id == bases[active->slot].table) return active->json ? _strdup(active->json) : NULL;
    const mod_t *m = find(id);
    if (!m) return NULL;
    wchar_t path[MAX_PATH]; wcsncpy(path, m->path, MAX_PATH - 1); path[MAX_PATH - 1] = 0;
    size_t n = wcslen(path); if (n < 6) return NULL;
    wcscpy(path + n - 6, L".json");
    uint32_t size = 0; return (char *)slurp(path, &size);
}

typedef struct { uint32_t row; char side, act; int32_t radius; uint32_t path[16]; int npath, wp; uint32_t aim;
                 int32_t respawn, team, side115, pilot; uint32_t unit; DWORD due; char core, lost; } uset_t;
static uset_t us[256];
static int nus, units_on = -1, us_mp;
static uint32_t us_table, us_first, us_team_enemy, us_side_enemy;
static DWORD us_next;

static int us_teams;
static int parse_units(const char *j) {
    nus = 0; us_teams = 0;
    const char *p = j ? jfind(j, "units") : NULL;
    if (!p || *p != '[') return 0;
    for (p++; *p && *p != ']' && nus < (int)(sizeof us / sizeof *us); ) {
        const char *b = strchr(p, '{'), *e = b ? strchr(b, '}') : NULL;
        const char *close = strchr(p, ']');
        if (!b || !e || (close && close < b)) break;
        char o[512]; size_t len = (size_t)(e - b + 1); if (len >= sizeof o) len = sizeof o - 1;
        memcpy(o, b, len); o[len] = 0;
        uset_t *u = &us[nus]; memset(u, 0, sizeof *u);
        int32_t v = 0; char w[24];
        if (jnum(o, "row", &v) && v > 0) {
            u->row = (uint32_t)v;
            jstr(o, "side", w, sizeof w); u->side = !strcmp(w, "enemy") ? 'e' : !strcmp(w, "friendly") ? 'f' : !strcmp(w, "neutral") ? 'n'
                : !strncmp(w, "team", 4) && w[4] >= '1' && w[4] <= '4' && !w[5] ? w[4] : 0;   /* '1'-'4': a team of a team game */
            if (jnum(o, "respawn", &v) && v >= 5 && v <= 600) u->respawn = v;
            u->core = strstr(o, "\"core\": true") || strstr(o, "\"core\":true");
            jstr(o, "do", w, sizeof w); u->act = !strcmp(w, "guard") ? 'g' : !strcmp(w, "patrol") ? 'p' : !strcmp(w, "hunt") ? 'h' : !strcmp(w, "follow") ? 'f' : 0;
            if (jnum(o, "radius", &v) && v >= 300 && v <= 100000) u->radius = v;
            const char *q = jfind(o, "path");
            if (q && *q == '[') for (q++; *q && *q != ']' && u->npath < 16; ) {
                char *end; long r = strtol(q, &end, 10);
                if (end == q) { q++; continue; }
                if (r > 0) u->path[u->npath++] = (uint32_t)r;
                q = end;
            }
            if (u->side >= '1' && u->side <= '4') us_teams = 1;
            if (u->side || u->act) nus++;
        }
        p = e + 1;
    }
    return nus;
}

static uint32_t net_row(uint32_t row);
static uint32_t row_unit(uint32_t row) { return us_table ? tcell(us_table, net_row(row), 1) : 0; }
static int32_t cur_task(uint32_t o, int32_t *target) {
    int32_t t58 = prop(o, 58), cur = prop(o, 60);
    if (target) *target = cur >= 0 && t58 ? (int32_t)tcell((uint32_t)t58, (uint32_t)cur, 3) : 0;
    return cur >= 0 && t58 ? (int32_t)tcell((uint32_t)t58, (uint32_t)cur, 0) : 0;
}
static float dist(uint32_t a, uint32_t b) {
    uint32_t oa = object(a), ob = object(b);
    if (!oa || !ob) return 1e9f;
    float dx = (F(oa + 0x0Cu)[0] - F(ob + 0x0Cu)[0]) * 100.0f, dz = (F(oa + 0x0Cu)[2] - F(ob + 0x0Cu)[2]) * 100.0f;
    return sqrtf(dx * dx + dz * dz);
}
static int net_host(void) { return !G(982) || (MEM32(0x1021E01Cu) && MEM32(MEM32(0x1021E01Cu) + 0x64u)); }
/* The player a hunter or follower goes for: in a network game the nearest player's unit (the game's unit
   list G781[0..G1817), property 77 = the player's id), else this copy's player (G973). */
static uint32_t player_for(uint32_t u) {
    uint32_t best = G(973), ob = object(best); float bd = !ob || prop(ob, 0) == 270 ? 1e9f : dist(u, best);
    if (!us_mp) return best;
    uint32_t n = G(1817); if (n > 150) n = 150;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id = G(781 + i), o = object(id);
        if (!o || id == u || prop(o, 77) <= 0 || prop(o, 0) == 270) continue;
        float d = dist(u, id); if (d < bd) { bd = d; best = id; }
    }
    return best;
}
static const char *act_name(char a) { return a == 'g' ? "guard" : a == 'p' ? "patrol" : a == 'h' ? "hunt the player" : a == 'f' ? "follow the player" : "its own"; }
static const char *side_name(char s) {
    static const char *team[4] = { "team 1", "team 2", "team 3", "team 4" };
    return s == 'e' ? "enemy" : s == 'f' ? "friendly" : s == 'n' ? "neutral" : s >= '1' && s <= '4' ? team[s - '1'] : "as placed";
}

/* The team the mission's own hostile units are on: the commonest team among computer-piloted units whose
   IFF code is not the player's (rows the map does not set itself). */
static void find_enemy_team(uint32_t po) {
    int count[8] = { 0 }; int32_t side[8] = { 0 };
    uint32_t rows = trows(us_table);
    for (uint32_t r = 2; r < rows; r++) {
        int mine = 0; for (int i = 0; i < nus; i++) if (us[i].row == r) mine = 1;
        uint32_t o = mine ? 0 : object(tcell(us_table, r, 1));
        if (!o || prop(o, 77) >= 0 || prop(o, 0) >= 240) continue;
        int32_t code = prop(o, 113), t = prop(o, 54);
        if (!code || code == prop(po, 113) || t < 0 || t > 7) continue;
        count[t]++; side[t] = prop(o, 115);
    }
    int best = -1; for (int t = 0; t < 8; t++) if (count[t] && (best < 0 || count[t] > count[best])) best = t;
    if (best >= 0 && best != prop(po, 54)) { us_team_enemy = (uint32_t)best; us_side_enemy = (uint32_t)side[best]; }
    else { us_team_enemy = prop(po, 54) != 2 ? 2u : 1u; us_side_enemy = us_team_enemy; }
}

static void wake_popup(uint32_t u, int32_t radius) {             /* as script 2127 wakes a control building's turrets */
    int32_t a[2] = { (int32_t)u, 1743 };
    int32_t t[9] = { (int32_t)u, 2024, 2, 0, radius, 0, 0, 0, 0 };
    ext(X_SETCURRENT, 9, t);
    ext(X_SETUPDATE, 2, a);
    if (!G(991)) G(991) = 2128;                                  /* opens it when it attacks, as missions with pop-ups do */
}

static void order(uset_t *s, uint32_t u, uint32_t o, int first) {
    int32_t cls = prop(o, 0), radius = s->radius ? s->radius : (cls == 234 ? 2000 : 3000);
    uint32_t player = player_for(u);
    switch (s->act) {
    case 'g':
        if (cls == 234) { wake_popup(u, radius); break; }
        task(u, 2024, 0, radius, 0); break;
    case 'h':
        if (cls == 234 && first) wake_popup(u, radius);
        task(u, 2019, (int32_t)player, 0, 0); s->aim = player; break;
    case 'f':
        task(u, 2018, (int32_t)player, 1000, prop(o, 35)); s->aim = player; break;
    case 'p': {
        if (!s->npath) { task(u, 2024, 0, radius, 0); break; }
        uint32_t w = row_unit(s->path[s->wp % s->npath]);
        if (w && object(w)) task(u, 2016, (int32_t)w, 300, prop(o, 35));   /* "come to me" pace, as the radio's */
        break; }
    default:
        if (cls == 234 && s->side && s->side != 'n') wake_popup(u, radius);
    }
}

static void apply_units(void) {
    uint32_t po = object(G(973));
    if (!po) return;
    find_enemy_team(po);
    us_mp = G(982) != 0;
    int done = 0;
    for (int i = 0; i < nus; i++) {
        uset_t *s = &us[i];
        uint32_t u = row_unit(s->row), o = object(u);
        if (!o) { fprintf(stderr, "[units] row %u: no unit placed (removed, or not a unit)\n", s->row); continue; }
        int32_t cls = prop(o, 0);
        if (cls >= 240) { fprintf(stderr, "[units] row %u: class %d is not a unit; ignored\n", s->row, cls); s->side = s->act = 0; continue; }
        int32_t pilot = prop(o, 77) == -1000 ? -1000 : -1;
        char side = s->side == 'f' && us_mp ? 'n' : s->side;
        if (side == 'e') {
            uint32_t team = us_mp ? 6u : us_team_enemy, sd = us_mp ? 6u : us_side_enemy;
            uint32_t a[4] = { u, sd, team, (uint32_t)pilot }; script(2094, 4, a);
        } else if (side == 'f') {
            uint32_t a[4] = { u, (uint32_t)prop(po, 115), (uint32_t)prop(po, 54), (uint32_t)pilot }; script(2094, 4, a);
        } else if (side == 'n') {
            uint32_t a[4] = { u, 0, (uint32_t)prop(po, 54), (uint32_t)pilot }; script(2094, 4, a);
            setprop(u, 113, 0);
        } else if (side >= '1' && side <= '4') {                       /* the code team play gives that team's players */
            uint32_t team = (uint32_t)(side - '1'), a[4] = { u, team, team, (uint32_t)pilot }; script(2094, 4, a);
        }
        s->unit = u; s->due = 0; s->team = prop(o, 54); s->side115 = prop(o, 115); s->pilot = pilot;
        if ((s->act || (cls == 234 && side && side != 'n')) && net_host()) {   /* the host's AI runs every unit */
            if (s->act) { int32_t c[1] = { (int32_t)u }; ext(X_CLEARTASKS, 1, c); }
            order(s, u, o, 1);
        }
        int32_t target = 0, t = cur_task(o, &target);
        fprintf(stderr, "[units] row %u (unit %u, class %d): side %s (team %d, IFF %d), %s; task %d target %d\n", s->row, u, cls,
                side_name(side), prop(o, 54), prop(o, 113), act_name(s->act), t, target);
        done++;
    }
    fprintf(stderr, "[units] table %u: %d unit setting(s) applied%s (enemies are team %u)\n", us_table, done, us_mp ? " in a network game" : "", us_mp ? 6u : us_team_enemy);
    fflush(stderr);
}

/* Orders that need looking after: hunt/follow follow the player into another unit, patrol moves on. */
/* "respawn": n (5-600 s, network games, vehicles and turrets the map sets a side for): n seconds after its unit is
   destroyed the row comes back where the map puts it, as the game's own HAWC regeneration (script 5949) brings a
   player's HAWC back: script_2527 places the row again (property 11 = its row, its network id), the table
   points at the new unit (TableSet, so a network message for that id finds it), the side and team come back
   (script_2094), the normal death handler (2278), the AI's target list (2085) and, on the host, the network
   update list (5958) and its orders. Every copy does this when its unit dies, and every copy sees the death
   (the destruction message), so all of them place the same row with the same id. */
static void respawn_tick(uset_t *s) {
    uint32_t u = row_unit(s->row), o = object(u);
    int dead = !o || prop(o, 0) == 270 || u != s->unit;
    if (!dead) return;
    DWORD now = GetTickCount();
    if (!s->due) { s->due = (now + (DWORD)s->respawn * 1000u) | 1u; fprintf(stderr, "[units] row %u destroyed: back in %d s\n", s->row, s->respawn); return; }
    if ((int32_t)(now - s->due) < 0) return;
    extern uint32_t gnome_script_ret(uint32_t id, int argc, const int32_t *args);   /* coop.c */
    uint32_t r = net_row(s->row); int32_t a[8] = { (int32_t)r, (int32_t)us_table, 0, 0, 0, 0, 2, 1 };
    uint32_t nu = gnome_script_ret(2527, 8, a), no = object(nu);
    if (no && prop(no, 11) != (int32_t)r) no = 0;                   /* 2527 sets property 11 to the row it placed */
    s->due = 0;
    if (!no) { fprintf(stderr, "[units] row %u: could not be placed again\n", s->row); s->respawn = 0; return; }
    setprop(nu, 47, 2278);
    uint32_t b[4] = { nu, (uint32_t)s->side115, (uint32_t)s->team, (uint32_t)s->pilot }; script(2094, 4, b);
    uint32_t sb = SLOT(us_table), blk = sb ? MEM32(sb) : 0;
    if (blk) MEM32(MEM32(blk) + 4u * (r * MEM32(blk + 0x14u) + 1u)) = nu;     /* TableSet(table, nu, row, 1) */
    { uint32_t c[1] = { nu }; script(2085, 1, c); }
    if (G(982) && net_host()) { uint32_t c[1] = { nu }; script(5958, 1, c); }
    s->unit = nu; s->wp = 0;
    /* a new unit's task list must be cleared before its first task, as apply_units and the game's own 2240 do:
       setCurrentTask (RENDER 0x1011B24F) reads it unchecked */
    if (s->act && net_host()) { int32_t c[1] = { (int32_t)nu }; ext(X_CLEARTASKS, 1, c); order(s, nu, no, 1); }
    fprintf(stderr, "[units] row %u is back (unit %u, team %d, IFF %d)\n", s->row, nu, prop(no, 54), prop(no, 113));
}

/* A map with team units (side "team1"-"team4") played as a team deathmatch: a player who comes back (script
   5948: G748[Random(0, 7)], any of the 8 places) comes back on his own team's side. The first places already
   follow the player's number (9358: G748[G982 - 1]) as the default teams do (5954: player % 4 without a team
   chosen in the lobby), so a team map puts team 1's places in the even slots of its spawn rows and team 2's in
   the odd ones; while 5948 runs, G748 holds only the places of the player's team (team % 2), and gets its own
   back after. Every copy runs 5948 for a death it sees, the same way. */
static void team_spawns(int enter) {
    static uint32_t saved[8]; static int active;
    if (!enter) { if (active) { for (int i = 0; i < 8; i++) G(748 + i) = saved[i]; active = 0; } return; }
    if (active || !us_teams || !G(982) || !G(1982) || !G(1983)) return;
    uint32_t o = object(MEM32(MEM32(RT() + 0x35CFu)));                 /* 5948's L0: the unit that died */
    if (!o) return;
    uint32_t mine[8]; int n = 0, par = (int)((uint32_t)prop(o, 54) & 1u);
    for (int i = par; i < 8; i += 2) if (G(748 + i)) mine[n++] = G(748 + i);
    if (!n) return;
    for (int i = 0; i < 8; i++) { saved[i] = G(748 + i); G(748 + i) = mine[i % n]; }
    active = 1;
    fprintf(stderr, "[units] team %d's player comes back at one of %d team places\n", prop(o, 54) + 1, n); fflush(stderr);
}

/* Every copy (each one sees every destruction): units coming back, and cores. */
static void lives_tick(void) {
    for (int i = 0; i < nus; i++) {
        uset_t *s = &us[i];
        if (s->respawn && us_mp && s->unit && !s->core) respawn_tick(s);
        if (s->core && !s->lost && us_mp && G(1983) && s->unit && s->side >= '1' && s->side <= '4') {
            /* "core": true: when it is destroyed its team loses and the others win (script 5991, as King of the
               Hill ends: every copy decides by its own player's team; every copy sees the destruction) */
            uint32_t o = object(row_unit(s->row));
            if (!o || prop(o, 0) == 270 || row_unit(s->row) != s->unit) {
                s->lost = 1;
                uint32_t a[2] = { (uint32_t)s->team, 0 };
                fprintf(stderr, "[units] row %u (team %d's core) destroyed: team %d loses\n", s->row, s->team + 1, s->team + 1);
                script(5991, 2, a);
            }
        }
    }
    fflush(stderr);
}

static void keep_orders(void) {
    for (int i = 0; i < nus; i++) {
        uset_t *s = &us[i];
        if (!s->act) continue;
        uint32_t u = row_unit(s->row), o = object(u);
        if (!o || prop(o, 0) == 270) continue;
        int32_t target = 0, t = cur_task(o, &target);
        if (s->act == 'h' || s->act == 'f') {
            int want = s->act == 'h' ? 2019 : 2018;
            uint32_t p = player_for(u), ap = object(s->aim);
            /* keep the one it has unless that one is gone or another player is much nearer */
            if (us_mp && ap && prop(ap, 0) != 270 && p != s->aim && dist(u, p) + 1500.0f > dist(u, s->aim)) p = s->aim;
            if (t == want && (uint32_t)target == p) continue;
            if (s->act == 'h' && t == 2019 && target && s->aim == p) continue;         /* busy with something that shot at it */
            if (s->act == 'f' && t == 2019) continue;                                  /* a follower defending itself */
            order(s, u, o, 0);
            fprintf(stderr, "[units] row %u: %s again (unit %u)\n", s->row, act_name(s->act), s->aim);
        } else if (s->act == 'p') {
            if (t == 2019) continue;                                                   /* fighting on the way */
            uint32_t w = s->npath ? row_unit(s->path[s->wp % s->npath]) : 0;
            if (!w || !object(w)) continue;
            if (dist(u, w) <= 600.0f) {
                s->wp = (s->wp + 1) % s->npath;
                fprintf(stderr, "[units] row %u reached row %u; on to row %u\n", s->row, s->path[(s->wp + s->npath - 1) % s->npath], s->path[s->wp]);
                order(s, u, o, 0); continue;
            }
            if (t != 2016 || (uint32_t)target != w) { order(s, u, o, 0); continue; }
            /* on the way: look out as the guard task does (script_2015: an enemy within radius gets an
               attack task chained before this one, which carries on afterwards) */
            uint32_t a[5] = { u, (uint32_t)(s->radius ? s->radius : 3000), u, (uint32_t)prop(o, 60), 1 };
            script(2015, 5, a);
            int32_t foe = 0;
            if (cur_task(o, &foe) == 2019) fprintf(stderr, "[units] row %u (patrol) attacks unit %d on the way\n", s->row, foe);
        } else if (s->act == 'g' && t == 0 && prop(o, 60) < 0) order(s, u, o, 0);
    }
    fflush(stderr);
}

/* GNOME_TEST_DESTROY_ROW=row (automated tests only): 20 s into a network game the host destroys that row's object
   (the row as the map's file has it) with the game's own kill script 2078, the path a fatal shot takes; the
   copies log which object their 2078 destroys (gnome_mapmod_enter), so a test can see the destruction reach the
   joiner as the same object. */
const char *gnome_test_env(const char *name);
static void test_destroy(void) {
    static int row = -2; static DWORD at;
    if (row == -2) { const char *e = gnome_test_env("GNOME_TEST_DESTROY_ROW"); row = e ? atoi(e) : -1; }
    uint32_t t = G(1848);
    if (row <= 0 || !G(982) || !net_host() || !t || (int16_t)MEM16(0x1013CF40u) != 1) return;
    if (!at) { at = GetTickCount() + 20000; return; }
    if ((int32_t)(GetTickCount() - at) < 0) return;
    uint32_t r = (uint32_t)row;
    if (t == ni_table) for (uint32_t i = 0; i < ni_n; i++) { if (ni_from[i] == r) { r = ni_to[i]; break; } if (ni_to[i] == r) { r = ni_from[i]; break; } }
    uint32_t u = tcell(t, r, 1);
    fprintf(stderr, "[maps] test: the host destroys row %d (unit %u, network id %d)\n", row, u, u && object(u) ? prop(object(u), 11) : -1);
    if (u && object(u)) { uint32_t a[3] = { u, 0, 0 }; script(2078, 3, a); }
    fflush(stderr); row = -1;
}

/* Tests only (gnome_test_env): GNOME_TEST_CALL="<s>:<what>,..." in a mission, <s> seconds after play starts:
   a script id runs that script with no arguments; "iff" logs property 113 (the IFF code) of the player's unit and
   of the rows in GNOME_TEST_IFF_ROWS="<first>-<last>"; "dial:<row>" gives the player's unit row <row>'s code,
   as dialling a code in does. */
static void test_call(void) {
    static int n = -1, done; static char what[16][16]; static int when[16]; static DWORD start; static uint32_t table;
    if (n < 0) {
        n = 0; const char *e = gnome_test_env("GNOME_TEST_CALL");
        for (const char *s = e; s && *s && n < 16;) {
            int sec, len = 0;
            if (sscanf(s, "%d:%15[^,]%n", &sec, what[n], &len) < 2) break;
            when[n++] = sec; s += len; if (*s == ',') s++;
        }
    }
    uint32_t t = G(1848);
    if (!n || done >= n || !t || (int16_t)MEM16(0x1013CF40u) != 1) return;
    if (t != table) { table = t; start = GetTickCount(); done = 0; }
    while (done < n && (int32_t)(GetTickCount() - start) >= when[done] * 1000) {
        const char *w = what[done++];
        uint32_t me = object(G(973));
        if (!strcmp(w, "iff")) {
            int lo = 0, hi = -1; const char *r = gnome_test_env("GNOME_TEST_IFF_ROWS"); if (r) sscanf(r, "%d-%d", &lo, &hi);
            fprintf(stderr, "[maps] test %ds: player code %d; rows %d-%d:", when[done - 1], me ? prop(me, 113) : -1, lo, hi);
            for (int i = lo; i <= hi; i++) { uint32_t o = object(tcell(t, (uint32_t)i, 1)); fprintf(stderr, " %d", o ? prop(o, 113) : -1); }
            fputc('\n', stderr);
        } else if (!strncmp(w, "dial:", 5)) {
            uint32_t o = object(tcell(t, (uint32_t)atoi(w + 5), 1));
            if (me && o) setprop(G(973), 113, prop(o, 113));
            fprintf(stderr, "[maps] test %ds: the player dials row %s's code %d\n", when[done - 1], w + 5, o ? prop(o, 113) : -1);
        } else {
            fprintf(stderr, "[maps] test %ds: runs script %s\n", when[done - 1], w);
            script((uint32_t)atoi(w), 0, NULL);
        }
        fflush(stderr);
    }
}

static void units_tick(void) {
    if (units_on < 0) { const char *e = getenv("GNOME_MAP_UNITS"); units_on = !e || atoi(e) != 0; }
    if (!units_on || (int16_t)MEM16(0x1013CF40u) != 1) return;
    /* the first placed row's unit marks a mission start: row 1 is the player's in a mission, but on a deathmatch
       map it is the 5th player's place and stays empty in a smaller game */
    uint32_t t = G(1848), first = 0, rows = t ? trows(t) : 0;
    for (uint32_t r = 1; r < rows && r < 64u && !first; r++) first = tcell(t, r, 1);
    if (!t || !first) return;
    if (t != us_table || first != us_first) {                       /* a mission (or the same one again) started */
        us_table = t; us_first = first;
        char *j = settings_json(t);
        parse_units(j); free(j);
        if (nus) apply_units();
        us_next = GetTickCount() + 1000;
        return;
    }
    if (!nus) return;
    DWORD now = GetTickCount();
    if ((int32_t)(now - us_next) < 0) return;
    us_next = now + 500;
    lives_tick();
    if (net_host()) keep_orders();                                  /* only the host runs the computer's units */
}

/* script_2523(mission, table, environment) is starting: the map's own look, if it has one. */
static void look_enter(void) {
    uint32_t fp = MEM32(RT() + 0x35CFu), table = MEM32(fp - 4);
    char *j = settings_json(table);
    int32_t look = -1;
    if (j && jnum(j, "look", &look) && look >= 0 && look < 16) {
        uint32_t env = tcell(2512, (uint32_t)look, 6), was = MEM32(fp - 8);
        if (env <= 3) {
            uint32_t a[1] = { (uint32_t)look }; script(2513, 1, a);  /* G1851 = look: sky, palette, fog (2514 uses it) */
            MEM32(fp - 8) = env;                                      /* ground tiles, ridges' rock, background colour */
            fprintf(stderr, "[maps] table %u: look %d (environment %u, was %u)\n", table, look, env, was);
        }
    }
    free(j); fflush(stderr);
}

/* Network ids past row 255. A network message names an object by its row in the mission's table (property 11,
   set by 2523), and NETGN sends that as ONE byte (NetDPSendDamage, ...DestObj, ...UpdNDO, ...Hitched, ...Steal,
   ...Eject, ...PleaseKill; its per-id cache at 0x1001AA10 has 256 entries of 0x36 bytes). Every receiver turns
   the byte back into an object with TableGet(G1848, id, 1) (scripts 5966-5986). So an object in row 300 would be
   heard as row 44's. Which objects are ever named? Updates, ejects, steals and hitches go only for units in
   G1987 (vehicles and pilots, class < 240); damage and destruction only for objects that can be damaged, and
   only script 2283 gives an object its damage zones (property 85; 2291 returns at once without them). Ground
   decals, rocks, trees, triggers and markers never call it, so they are never named.

   So when a network game's table has more than 256 rows, after 2523 has placed it (every copy, the same
   table, the same rule, so every copy agrees): each added row (past the game's own rows, which the base
   mission's scripts use by number) at 256 or more whose object can be named trades places with an added row
   below 256 whose object never is. The whole row moves (catalog row, object, position, flags) and both
   objects' property 11 follow, so TableGet(G1848, id, 1) answers with the right object on every copy. A map's
   unit settings keep naming the rows as the file has them (net_row). GNOME_MAP_NETIDS=0 turns it off. */
static uint32_t net_row(uint32_t row) {
    if (!ni_n || us_table != ni_table) return row;
    for (uint32_t i = 0; i < ni_n; i++) { if (ni_from[i] == row) return ni_to[i]; if (ni_to[i] == row) return ni_from[i]; }
    return row;
}
static int named(uint32_t t, uint32_t r) {           /* can row r's object appear in a network message? */
    uint32_t o = object(tcell(t, r, 1));
    return o && (prop(o, 0) < 240 || prop(o, 85) != 0);
}
static void net_ids(void) {
    ni_n = 0; ni_table = 0;
    const char *e = getenv("GNOME_MAP_NETIDS");
    if ((e && *e == '0') || !G(982)) return;
    uint32_t t = G(1848), rows = trows(t);
    if (rows <= 256u) return;
    uint32_t base = t < 16384u && game_rows[t] ? game_rows[t] : rows, s = SLOT(t), b = s ? MEM32(s) : 0;
    if (!b || MEM32(b + 0x2Cu) < 7u) return;
    uint32_t cells = MEM32(b), stride = MEM32(b + 0x14u), cols = MEM32(b + 0x2Cu);
    uint32_t over = 0, free_ = 0, lo = base;
    for (uint32_t r = 256u; r < rows; r++) if (r >= base && named(t, r)) over++;
    for (uint32_t hi = rows; hi-- > 256u && hi >= base;) {
        if (!named(t, hi)) continue;
        while (lo < 256u && named(t, lo)) lo++;
        if (lo >= 256u || ni_n >= MAX_SWAPS) break;
        for (uint32_t c = 0; c < cols; c++) {                       /* the whole row moves */
            uint32_t pa = cells + 4u * (lo * stride + c), pb = cells + 4u * (hi * stride + c), v = MEM32(pa);
            MEM32(pa) = MEM32(pb); MEM32(pb) = v;
        }
        uint32_t oa = object(tcell(t, lo, 1)), ob = object(tcell(t, hi, 1));
        if (oa) MEM32(oa + 0xECu + 16u * MEM32(oa + 0xE4u) + 4u * 11u) = lo;
        if (ob) MEM32(ob + 0xECu + 16u * MEM32(ob + 0xE4u) + 4u * 11u) = hi;
        ni_from[ni_n] = hi; ni_to[ni_n] = lo; ni_n++; free_++; lo++;
    }
    ni_table = t;
    uint32_t bad = 0, h = 2166136261u;                              /* check: every named object answers to its id */
    for (uint32_t r = 1; r < rows; r++) {
        uint32_t u = tcell(t, r, 1), o = object(u);
        if (!o || !named(t, r)) continue;
        uint32_t id = (uint32_t)prop(o, 11);
        if (id != r || (id < 256u && tcell(t, id & 0xFFu, 1) != u) || (id >= 256u && r >= base)) bad++;
        h = (h ^ r) * 16777619u; h = (h ^ (uint32_t)prop(o, 0)) * 16777619u;
    }
    fprintf(stderr, "[maps] table %u network ids: %u named object(s) without their own id, layout %08X\n", t, bad, h);
    if (over > free_)
        fprintf(stderr, "[maps] table %u: %u rows; %u objects past row 255 can be hit or move, only %u could move below 256: the rest share a network id (remove some decals, rocks or trees, or some units)\n",
                t, rows, over, free_);
    else fprintf(stderr, "[maps] table %u: %u rows in a network game; %u object(s) moved below row 256 for their network ids\n", t, rows, free_);
    fflush(stderr);
}

/* The network update list was 40 units long (a 1997 bug that crashed the host). Script 5942 makes G1987, the
   list of units this copy sends updates for, with RENDER ListCreate(40); on the host, 5957 then adds the
   player's unit and EVERY vehicle and installation on the map (classes 100-230, 232, 234) through 5958, which
   writes element G1988++ with ListSetElem, and ListSetElem (RENDER 0x10112E29 here) does not check the
   size. The 41st unit writes past the block and corrupts RTLIB's heap: the host of a new map with 32 armed
   installations (plus Last Defense's own units) died with 0xC0000374 at mission start, while a 312-row map of
   ground decals played. So right after 5942, the block grows (the same allocator, RTLIB winmalloc, that
   ListCreate used: a block is {count, elements}; RENDER's list table is at 0x1014026C here) to room for every
   unit a map can name on the network (255) and the players, with room to spare: a map past that would
   otherwise crash the host the same way (1024 entries, 4 KB). GNOME_NET_LIST=0 leaves it at 40. */
enum { NET_LIST = 1024 };
static void grow_net_list(void) {
    const char *e = getenv("GNOME_NET_LIST");
    if (e && *e == '0') return;
    uint32_t h = G(1987);
    if (!h || h > 4096u) return;
    uint32_t slot = 0x1014026Cu + 4u * h, old = MEM32(slot);
    if (!old || MEM32(old) != 40u) return;                             /* not the list 5942 makes */
    uint32_t a[2] = { 4u + 4u * NET_LIST, 1 }, q = guest(sub_1002B72A, 2, a);
    if (!q) return;
    memset((void *)ADDR(q), 0, 4u + 4u * NET_LIST);
    MEM32(q) = NET_LIST;
    memcpy((void *)ADDR(q + 4u), (const void *)ADDR(old + 4u), 4u * 40u);
    MEM32(slot) = q;
    uint32_t f[1] = { old }; guest(sub_1002B6C1, 1, f);
    if (trace) fprintf(stderr, "[maps] network update list %u: room for %d units (the game made 40)\n", h, NET_LIST);
}

/* From gnome_exec_script (timertrace.c), after a script ran. */
void gnome_mapmod_leave(uint32_t sid) {
    if (!RT()) return;
    if (sid == 5942u) grow_net_list();
    if (sid == 2523u) net_ids();
    if (sid == 5948u) team_spawns(0);
}
