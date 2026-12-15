#include "env.h"
/* 2D art modding for the Hardware 3D renderer: export and replace the game's
   2D pictures -- menu screens, buttons, the cockpit, HUD panels and gauges,
   portraits, radar -- with art of any resolution, including wider-than-4:3
   cockpits and HUDs that reach into the sides of a wide screen.

   How the game draws its 2D. Every 2D picture is a bitmap of 7th Level's
   sprite engine (RTLIB32.DLL): SpritePaintRect (0x1003913D) recomposes a
   changed rectangle of the screen into one 640x480 compose bitmap at screen
   coordinates: the background's piece first, then every sprite part in it in
   priority order, each through one of two blitters, 0x100441E0 and 0x1003FF00
   (dst, bitmap, w, h, dx, dy, sx, sy, flags: low byte mirror, next byte flip;
   tools/patch_lift.py routes both through graphics.c). A bitmap is
     +4 width, +8 pitch, +0xC height, +0x10 flags (0x80 run-length encoded,
     0x40 top-down rows), +0x20 data; RLE data starts with a 16-bit offset per
     row; a row is codes: n<=0x7F a run of n of the next byte, 0xFF a literal
     of (next byte) bytes, else a literal of 255-n bytes. Index 0 is clear.

   Names. A bitmap is named like a texture: 64-bit FNV-1a of its size and
   decoded indices, "<16 hex digits>_<w>x<h>". The same picture has the same
   name everywhere, every run.

   Export (GNOME_ART_EXPORT=1, Companion "Export 2D art"): every bitmap drawn
   is written once to <user data>\Art\Export as PNG (clear pixels transparent),
   in the game's palette at its brightest, and listed with where it was drawn
   in Art\Export\art.csv.

   Replace (GNOME_ART_PACKS, on unless 0; Companion "2D art packs"): any image
   under <user data>\Art\Replace whose name starts with a bitmap's 16 digits
   is drawn in its place, at full screen resolution, with its alpha (soft
   edges). Its height spans the original's height; an image wider than the
   original's shape extends to both sides equally (a 16:9 cockpit for a 4:3
   one), or only to the right or left with "_anchor-left" / "_anchor-right"
   in the name. On a wide screen in true widescreen the parts past the 4:3
   picture are drawn too, in missions and menus alike (a menu screen whose
   picture reaches past 4:3 is drawn in the wide view; others stay 4:3).

   Layering. The game composes the screen in 8 bits and only recomposes what
   changed, so the replacements keep a map of which picture drew each
   screen pixel last (owner), replaced or not: a replacement added while
   playing takes over what is already on screen at once. At present a pixel stays the replacement's
   only while the game's screen still shows that picture's own colour there;
   anything drawn over it since (text, a gauge needle, a cursor) shows
   through. Replacements are drawn in the order the game drew them, between
   the 3D and the game's 2D, and the owned pixels of the 2D are cleared to
   let them through. Fades and flashes of the palette are applied as a tint. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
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
#include "artmod.h"

extern const char *gnome_user_root(void);
enum { SW = 640, SH = 480 };

static int inited, export_on, packs_on, trace_on;
static wchar_t export_dir[MAX_PATH], replace_dir[MAX_PATH];
static HANDLE watch; static DWORD reload_due;

static int readable(uint32_t p, uint32_t n) { return p >= 0x10000 && !IsBadReadPtr((const void *)(uintptr_t)p, n ? n : 1); }
static int hexval(wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1; }

/* ------------------------------------------------------------ replacement files */
typedef struct { uint64_t hash; wchar_t *path; int anchor; /* 0 centre, -1 left edge fixed, 1 right edge fixed */ } art_file;
static art_file files[8192]; static int file_count;
static void add_file(const wchar_t *dir, const wchar_t *name) {
    uint64_t h = 0; for (int i = 0; i < 16; i++) { int v = hexval(name[i]); if (v < 0) return; h = h << 4 | (unsigned)v; }
    if (name[16] && name[16] != L'_' && name[16] != L'.' && name[16] != L'-' && name[16] != L' ') return;
    const wchar_t *ext = wcsrchr(name, L'.'); if (!ext || !_wcsicmp(ext, L".txt") || !_wcsicmp(ext, L".csv") || !_wcsicmp(ext, L".md")) return;
    for (int i = 0; i < file_count; i++) if (files[i].hash == h) return;
    if (file_count >= 8192) return;
    size_t n = wcslen(dir) + wcslen(name) + 2; wchar_t *p = malloc(n * sizeof *p); if (!p) return; _snwprintf(p, n, L"%s\\%s", dir, name);
    wchar_t low[MAX_PATH]; wcsncpy(low, name, MAX_PATH - 1); low[MAX_PATH - 1] = 0; _wcslwr(low);
    files[file_count].hash = h; files[file_count].path = p;
    files[file_count].anchor = wcsstr(low, L"_anchor-left") ? -1 : wcsstr(low, L"_anchor-right") ? 1 : 0; file_count++;
}
static void scan(const wchar_t *dir, int depth) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW f; _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    HANDLE s = FindFirstFileW(pat, &f); if (s == INVALID_HANDLE_VALUE) return;
    do {
        if (f.cFileName[0] == L'.') continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 8) { wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, f.cFileName); scan(sub, depth + 1); } }
        else add_file(dir, f.cFileName);
    } while (FindNextFileW(s, &f));
    FindClose(s);
}

/* ------------------------------------------------------------ bitmaps */
typedef struct {
    uint32_t bm, data, w, h, flags; uint64_t hash;       /* identity: the guest bitmap and its header */
    uint8_t *px;                                         /* decoded indices, top row first */
    int file;                                            /* replacement file, -1 none */
    gpu3d_tex *tex; unsigned tw, th; int loaded;         /* replacement texture (loaded 1, failed -1) */
    float ref[3];                                        /* brightest palette light over its pixels so far */
    uint32_t counts_n; uint16_t used[256];               /* indices it uses (for the tint), up to 256 */
    int exported; unsigned drawn_gen; int drawn_x, drawn_y;
    uint16_t last_id; uint32_t last_seq; int last_x, last_y, last_mf; /* its latest placement (a redraw in place reuses it) */
} bitmap;
#define BITMAPS 4096u
static bitmap bitmaps[BITMAPS];

static uint8_t *decode(uint32_t bm, uint32_t *ow, uint32_t *oh) {
    uint32_t w = MEM32(bm + 4), pitch = MEM32(bm + 8), h = MEM32(bm + 12), fl = MEM32(bm + 16), data = MEM32(bm + 32);
    if (!w || !h || w > 4096 || h > 4096 || !readable(data, 2)) return NULL;
    uint8_t *px = calloc((size_t)w * h, 1); if (!px) return NULL;
    for (uint32_t r = 0; r < h; r++) {
        /* Row order, from the blitters: a run-length bitmap's row table is top row first (0x10044A90 pairs table
           row sy+k with screen row dy+k); a plain bitmap is a bottom-up DIB (0x10044B3A starts at row h-sy-n). */
        uint32_t y = (fl & 0x80) ? r : h - 1 - r;
        uint8_t *out = px + (size_t)y * w;
        if (fl & 0x80) {
            if (!readable(data + r * 2, 2)) { free(px); return NULL; }
            uint32_t p = data + MEM16(data + r * 2), x = 0;
            while (x < w) {
                if (!readable(p, 2)) { free(px); return NULL; }
                uint32_t b = MEM8(p++), n;
                if (b <= 0x7F) { n = b; uint8_t v = MEM8(p++); for (uint32_t i = 0; i < n && x < w; i++) out[x++] = v; if (!n) break; }
                else { n = b == 0xFF ? MEM8(p++) : 255 - b; if (!readable(p, n)) { free(px); return NULL; } for (uint32_t i = 0; i < n && x < w; i++) out[x++] = MEM8(p + i); p += n; }
            }
        } else {
            if (!readable(data + r * pitch, w)) { free(px); return NULL; }
            memcpy(out, (const void *)(uintptr_t)(data + r * pitch), w);
        }
    }
    *ow = w; *oh = h; return px;
}
static int file_for(uint64_t h) { for (int i = 0; i < file_count; i++) if (files[i].hash == h) return i; return -1; }
static bitmap *bitmap_of(uint32_t bm) {
    if (!readable(bm, 36)) return NULL;
    uint32_t data = MEM32(bm + 32), w = MEM32(bm + 4), h = MEM32(bm + 12), fl = MEM32(bm + 16);
    unsigned k = (bm >> 2) * 2654435761u & (BITMAPS - 1);
    for (unsigned n = 0; n < BITMAPS; n++, k = (k + 1) & (BITMAPS - 1)) {
        bitmap *b = &bitmaps[k];
        if (b->bm == bm && b->data == data && b->w == w && b->h == h && b->flags == fl) return b->px ? b : NULL;
        if (!b->bm || b->bm == bm) {
            if (b->px) free(b->px); if (b->tex) gpu3d_texture_free(&b->tex);
            memset(b, 0, sizeof *b); b->bm = bm; b->data = data; b->w = w; b->h = h; b->flags = fl; b->file = -1;
            uint32_t dw, dh; b->px = decode(bm, &dw, &dh); if (!b->px) return NULL;
            uint64_t x = 14695981039346656037ull; x = (x ^ w) * 1099511628211ull; x = (x ^ h) * 1099511628211ull;
            uint8_t seen[256] = {0};
            for (size_t i = 0; i < (size_t)w * h; i++) { x = (x ^ b->px[i]) * 1099511628211ull; seen[b->px[i]] = 1; }
            b->hash = x ? x : 1;
            for (int i = 1; i < 256; i++) if (seen[i]) b->used[b->counts_n++] = (uint16_t)i;
            b->file = file_for(b->hash);
            return b;
        }
    }
    for (unsigned i = 0; i < BITMAPS; i++) { free(bitmaps[i].px); if (bitmaps[i].tex) gpu3d_texture_free(&bitmaps[i].tex); }
    memset(bitmaps, 0, sizeof bitmaps); return bitmap_of(bm);
}

/* ------------------------------------------------------------ setup */
static void mkdirs(const wchar_t *path) {
    wchar_t b[MAX_PATH]; wcsncpy(b, path, MAX_PATH - 1); b[MAX_PATH - 1] = 0;
    for (wchar_t *s = b + 3; *s; s++) if (*s == L'\\') { *s = 0; CreateDirectoryW(b, NULL); *s = L'\\'; }
    CreateDirectoryW(b, NULL);
}
static void rescan(void) {
    for (int i = 0; i < file_count; i++) free(files[i].path); file_count = 0;
    for (unsigned i = 0; i < BITMAPS; i++) { bitmap *b = &bitmaps[i]; if (b->tex) gpu3d_texture_free(&b->tex); b->loaded = 0; b->file = b->px ? -2 : -1; }
    if (packs_on) scan(replace_dir, 0);
    for (unsigned i = 0; i < BITMAPS; i++) if (bitmaps[i].file == -2) bitmaps[i].file = file_for(bitmaps[i].hash);
    fprintf(stderr, "[art] packs %s: %d replacement pictures in %ls; export %s\n", packs_on ? "on" : "off", file_count, replace_dir, export_on ? "on" : "off");
}
static void init(void) {
    if (inited) return; inited = 1;
    const char *root = gnome_user_root(); if (!root) return;
    wchar_t base[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, root, -1, base, MAX_PATH);
    _snwprintf(export_dir, MAX_PATH, L"%s\\Art\\Export", base); _snwprintf(replace_dir, MAX_PATH, L"%s\\Art\\Replace", base);
    const char *e = getenv("GNOME_ART_EXPORT"), *p = getenv("GNOME_ART_PACKS"), *t = getenv("GNOME_TRACE_ART");
    export_on = e && atoi(e); packs_on = !p || atoi(p); trace_on = t && atoi(t);
    mkdirs(replace_dir); if (export_on) mkdirs(export_dir);
    rescan();
    watch = FindFirstChangeNotificationW(replace_dir, TRUE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
}
static int active(void) { init(); return export_on || (packs_on && file_count) || (watch && watch != INVALID_HANDLE_VALUE); }

/* ------------------------------------------------------------ export */
static uint32_t pal_now[256]; static int pal_bright; static unsigned pal_gen = 1, pal_steady;
static bitmap *pending[BITMAPS]; static unsigned pending_n;
/* Drawn now; exported at the next present where the palette has settled (menus fade in and out). */
static void queue_export(bitmap *b, int x, int y) {
    if (b->exported) return;
    if (b->drawn_gen != pal_gen || !b->drawn_gen) { b->drawn_x = x; b->drawn_y = y; }
    if (!b->drawn_gen && pending_n < BITMAPS) pending[pending_n++] = b;
    b->drawn_gen = pal_gen;
}
static void export_bitmap(bitmap *b, int x, int y) {
    if (b->exported) return; b->exported = 1;
    wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%s\\%016llX_%ux%u.png", export_dir, (unsigned long long)b->hash, b->w, b->h);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;
    uint8_t *rgba = malloc((size_t)b->w * b->h * 4); if (!rgba) return;
    for (size_t i = 0; i < (size_t)b->w * b->h; i++) { uint8_t v = b->px[i]; uint32_t c = pal_now[v]; rgba[i * 4] = (uint8_t)(c >> 16); rgba[i * 4 + 1] = (uint8_t)(c >> 8); rgba[i * 4 + 2] = (uint8_t)c; rgba[i * 4 + 3] = v ? 255 : 0; }
    gnome_texmod_png(path, rgba, b->w, b->h); free(rgba);
    wchar_t csv[MAX_PATH]; _snwprintf(csv, MAX_PATH, L"%s\\art.csv", export_dir);
    int fresh = GetFileAttributesW(csv) == INVALID_FILE_ATTRIBUTES; FILE *f = _wfopen(csv, L"ab");
    if (f) { if (fresh) fprintf(f, "picture,width,height,screen_x,screen_y,screen,first_seen\n");
        time_t now = time(NULL); char when[32]; strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
        unsigned st = MEM16(0x1013CF40);
        fprintf(f, "%016llX,%u,%u,%d,%d,%s,%s\n", (unsigned long long)b->hash, b->w, b->h, x, y, st == 0 ? "menus" : st == 4 ? "paused/still" : "mission", when); fclose(f); }
    if (trace_on) fprintf(stderr, "[art] exported %016llX_%ux%u at %d,%d\n", (unsigned long long)b->hash, b->w, b->h, x, y);
}

/* ------------------------------------------------------------ placements and owners */
/* Every picture the game puts on the screen is a placement, replaced or not: a replacement installed while
   playing then takes over what is already showing (a cockpit is drawn once per mission). A slot is reused only
   once no pixel is its (pixels); seq is the order the game drew them in. */
typedef struct { bitmap *b; int x, y, mirror, flip; uint32_t seq, pixels; } placement;
#define PLACES 4096u
static placement places[PLACES]; static uint16_t next_slot = 1; static uint32_t next_seq = 1;
static uint16_t owner[SW * SH];    /* 0: none; else a placement */
static int owners_any;
static uint16_t new_place(void) {
    for (unsigned n = 0; n < PLACES; n++) {
        uint16_t id = next_slot; next_slot = (uint16_t)(next_slot + 1 < PLACES ? next_slot + 1 : 1);
        if (!places[id].pixels) return id;
    }
    /* every slot shows something (not seen in play): start the map again */
    memset(owner, 0, sizeof owner); for (unsigned i = 0; i < PLACES; i++) places[i].pixels = 0; return new_place();
}

static int load_tex(bitmap *b) {
    if (b->loaded) return b->loaded > 0;
    b->loaded = -1; if (b->file < 0) return 0;
    unsigned w = 0, h = 0; extern uint32_t *gnome_texmod_decode_rgba(const wchar_t *, unsigned *, unsigned *);
    uint32_t *px = gnome_texmod_decode_rgba(files[b->file].path, &w, &h);
    if (px) {
        gpu3d_image img = {.bits = px, .w = (int)w, .h = (int)h, .pitch = (int)w * 4, .bpp = 32, .rmask = 0xFF0000, .gmask = 0xFF00, .bmask = 0xFF, .amask = 0xFF000000u};
        gpu3d_texture(&b->tex, 1, &img); free(px);
        if (b->tex) { b->loaded = 1; b->tw = w; b->th = h; }
    }
    fprintf(stderr, "[art] %016llX_%ux%u: %s %ls (%ux%u)\n", (unsigned long long)b->hash, b->w, b->h, b->loaded > 0 ? "replaced by" : "could not load", files[b->file].path, w, h);
    return b->loaded > 0;
}

static void place(bitmap *b, int x, int y, int cx0, int cy0, int cx1, int cy1, int mirror, int flip) {
    if (!b) return;
    /* The game repaints pieces of a picture already on screen (the background behind a button that changed):
       that is the same placement, so it keeps its place in the draw order instead of jumping on top. */
    uint16_t id; int mf = mirror | flip << 1;
    if (b->last_id && b->last_x == x && b->last_y == y && b->last_mf == mf && places[b->last_id].b == b && places[b->last_id].seq == b->last_seq)
        id = b->last_id;
    else {
        id = new_place(); places[id].seq = next_seq++; places[id].pixels = 0;
        b->last_id = id; b->last_seq = places[id].seq; b->last_x = x; b->last_y = y; b->last_mf = mf;
    }
    placement *p = &places[id]; p->b = b; p->x = x; p->y = y; p->mirror = mirror; p->flip = flip;
    if (cx0 < x) cx0 = x; if (cy0 < y) cy0 = y; if (cx1 > x + (int)b->w) cx1 = x + (int)b->w; if (cy1 > y + (int)b->h) cy1 = y + (int)b->h;
    if (cx0 < 0) cx0 = 0; if (cy0 < 0) cy0 = 0; if (cx1 > SW) cx1 = SW; if (cy1 > SH) cy1 = SH;
    for (int sy = cy0; sy < cy1; sy++) {
        int by = sy - y; if (flip) by = (int)b->h - 1 - by;
        for (int sx = cx0; sx < cx1; sx++) { int bx = sx - x; if (mirror) bx = (int)b->w - 1 - bx;
            if (b->px[(size_t)by * b->w + bx]) { uint16_t *o = &owner[sy * SW + sx]; if (*o != id) { if (*o) places[*o].pixels--; *o = id; p->pixels++; } } }
    }
    owners_any = 1;
}


/* Every blit of the sprite engine (0x100441E0, 0x1003FF00): dst is the 640x480 screen compose bitmap for
   anything on screen; (dx, dy) where on it, (sx, sy) from where in the bitmap. */
void gnome_art_blit(uint32_t dst, uint32_t bmp, int w, int h, int dx, int dy, int sx, int sy, uint32_t flags) {
    if (!active() || w <= 0 || h <= 0 || !readable(dst, 36) || MEM32(dst + 4) != SW || MEM32(dst + 12) != SH) return;
    bitmap *b = bitmap_of(bmp); if (!b) return;
    int mirror = (flags & 0xFF) != 0, flip = (flags & 0xFF00) != 0;
    int x = mirror ? dx - ((int)b->w - sx - w) : dx - sx, y = flip ? dy - ((int)b->h - sy - h) : dy - sy;
    if (export_on) queue_export(b, x, y);
    place(b, x, y, dx, dy, dx + w, dy + h, mirror, flip);
}

/* ------------------------------------------------------------ present */
static int n_draw; static uint16_t order_g[PLACES]; static uint32_t pal_draw[256];
/* Where the 3D view shows (the frame's pixels that came in as the key): a replacement does not cover what its
   original has hidden behind the 3D (a loading screen left in the game's 2D behind the view), only where the
   original is clear (its soft edges). */
static uint8_t is3d[SW * SH]; static int any3d;
/* Where the game put its 640x480 screen in the frame being shown. Menus go through GDI, and the game draws them at
   (1,1), as in 1997 (SetDIBitsToDevice to -319,-239 with the viewport origin at 320,240: graphics.c); missions
   through DirectDraw at (0,0). Ownership is kept in the game's own coordinates, so the frame is read, and the
   replacements drawn, shifted by this much. Without it every edge pixel of a menu replacement failed the colour
   check and the original showed through it in a speckle. */
static int off_x, off_y;
void gnome_art_offset(int x, int y) { off_x = x; off_y = y; }
static int screen_at(int sx, int sy) { sx += off_x; sy += off_y; return sx < 0 || sy < 0 || sx >= SW || sy >= SH ? -1 : sy * SW + sx; }
/* Brightness references are per palette source: menus (GDI palette) and missions (DirectDraw palette) light the
   same picture differently, so a switch starts the references again. */
void gnome_art_source(int source) {
    static int last = -1; if (source == last) return; last = source;
    for (unsigned i = 0; i < BITMAPS; i++) bitmaps[i].ref[0] = bitmaps[i].ref[1] = bitmaps[i].ref[2] = 0;
}
int gnome_art_present(uint32_t *over, const uint32_t *palette, uint32_t key) {
    n_draw = 0;
    init(); memcpy(pal_now, palette, sizeof pal_now);
    { static uint32_t last[256]; unsigned lit = 0; for (int i = 1; i < 256; i++) lit += (palette[i] & 0xFFFFFF) != 0; pal_bright = lit > 64;
      if (memcmp(last, palette, sizeof last)) { memcpy(last, palette, sizeof last); pal_gen++; pal_steady = 0; } else pal_steady++;
      if (export_on && pal_bright && pal_steady >= 3) {
          unsigned k = 0;
          for (unsigned i = 0; i < pending_n; i++) { bitmap *b = pending[i]; if (b->exported) continue;
              export_bitmap(b, b->drawn_x, b->drawn_y); }  /* fades change only the palette: what was drawn is still showing */
          pending_n = k; } }
    DWORD now = GetTickCount();
    if (watch && watch != INVALID_HANDLE_VALUE && WaitForSingleObject(watch, 0) == WAIT_OBJECT_0) { FindNextChangeNotification(watch); reload_due = now + 400 | 1; }
    if (reload_due && (int32_t)(now - reload_due) >= 0) { reload_due = 0; fprintf(stderr, "[art] Art\\Replace changed: reloading\n"); rescan(); }
    if (!owners_any || !file_count) return 0;
    any3d = 0; for (int i = 0; i < SW * SH; i++) any3d |= is3d[i] = (over[i] & 0xFFFFFF) == (key & 0xFFFFFF);
    /* Which placements still show: a pixel stays owned while the screen shows the placement's own colour there. */
    static uint8_t live[PLACES]; uint16_t *order = order_g; int n_live = 0; memset(live, 0, sizeof live);
    int any = 0, owned = 0;
    for (int i = 0; i < SW * SH; i++) {
        uint16_t id = owner[i]; if (!id) continue;
        placement *p = &places[id]; bitmap *b = p->b;
        int sx = i % SW, sy = i / SW, bx = b ? sx - p->x : -1, by = sy - p->y; if (b && p->mirror) bx = (int)b->w - 1 - bx; if (b && p->flip) by = (int)b->h - 1 - by;
        if (!b || !b->px || bx < 0 || by < 0 || bx >= (int)b->w || by >= (int)b->h) { owner[i] = 0; p->pixels--; continue; }
        uint8_t ix = b->px[(size_t)by * b->w + bx]; int j = screen_at(sx, sy);
        if (!ix || j < 0 || (over[j] & 0xFFFFFF) != (palette[ix] & 0xFFFFFF)) { owner[i] = 0; p->pixels--; continue; }
        owned = 1;
        if (b->file < 0) continue;                       /* showing, not replaced: kept for a replacement added later */
        if (!live[id]) { if (!load_tex(b)) continue; live[id] = 1; if (n_live < (int)PLACES) order[n_live++] = id; }
        over[j] = key; any = 1;
    }
    if (!owned) owners_any = 0;
    if (!any) return 0;
    /* Drawn in the order the game drew them. */
    for (int i = 1; i < n_live; i++) { uint16_t v = order[i]; int j = i; while (j > 0 && places[order[j - 1]].seq > places[v].seq) { order[j] = order[j - 1]; j--; } order[j] = v; }
    n_draw = n_live; memcpy(pal_draw, palette, sizeof pal_draw); return n_live;
}
/* Part [sx0,sx1]x[sy0,sy1] of a picture drawn over [x0,x1]x[y0,y1] with texture corners u0,u1 / v0,v1. */
static void quad(const gpu3d_state *st, uint32_t color, float x0, float x1, float y0, float y1, float u0, float u1, float v0, float v1,
                 float sx0, float sx1, float sy0, float sy1) {
    float ua = u0 + (u1 - u0) * (sx0 - x0) / (x1 - x0), ub = u0 + (u1 - u0) * (sx1 - x0) / (x1 - x0);
    float va = v0 + (v1 - v0) * (sy0 - y0) / (y1 - y0), vb = v0 + (v1 - v0) * (sy1 - y0) / (y1 - y0);
    sx0 += off_x; sx1 += off_x; sy0 += off_y; sy1 += off_y;   /* the game's coordinates -> the frame's */
    gpu3d_vertex q[4] = {{sx0, sy0, 0, 1, color, 0, ua, va}, {sx1, sy0, 0, 1, color, 0, ub, va}, {sx1, sy1, 0, 1, color, 0, ub, vb}, {sx0, sy1, 0, 1, color, 0, ua, vb}};
    uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
    gpu3d_triangles(q, 4, idx, 6, st);
}
void gnome_art_draw(void) {
    const uint32_t *palette = pal_draw; uint16_t *order = order_g;
    for (int k = 0; k < n_draw; k++) {
        placement *p = &places[order[k]]; bitmap *b = p->b;
        /* Tint: the palette's light over this picture's colours now, over the brightest seen. */
        double s[3] = {0}; for (uint32_t i = 0; i < b->counts_n; i++) { uint32_t c = palette[b->used[i]]; s[0] += c >> 16 & 255; s[1] += c >> 8 & 255; s[2] += c & 255; }
        float tint[3]; for (int c = 0; c < 3; c++) { if (s[c] > b->ref[c]) b->ref[c] = (float)s[c]; tint[c] = b->ref[c] > 0 ? (float)(s[c] / b->ref[c]) : 1; }
        uint32_t color = 0xFF000000u | (uint32_t)(tint[0] * 255 + 0.5f) << 16 | (uint32_t)(tint[1] * 255 + 0.5f) << 8 | (uint32_t)(tint[2] * 255 + 0.5f);
        /* Its rectangle: the original's height; a wider image extends sideways. */
        float x0 = (float)p->x, y0 = (float)p->y, x1 = x0 + b->w, y1 = y0 + b->h;
        float want = (float)b->h * b->tw / (b->th ? b->th : 1), extra = want - b->w;
        if (extra > 0.5f || extra < -0.5f) { int a = files[b->file].anchor; if (a == 0) { x0 -= extra / 2; x1 += extra / 2; } else if (a < 0) x1 += extra; else x0 -= extra; }
        float u0 = p->mirror ? 1.f : 0.f, u1 = p->mirror ? 0.f : 1.f, v0 = p->flip ? 1.f : 0.f, v1 = p->flip ? 0.f : 1.f;
        gpu3d_state st = {.tex = b->tex, .linear = 1, .clamp = 1, .texop = 2, .cull = 1, .blend = 1, .src = 2, .dst = 6};
        /* Bands of whole rows, or a row in pieces where the original is hidden behind the 3D. */
        int band = p->y, rows_end = p->y + (int)b->h;
        for (int r = p->y; r <= rows_end; r++) {
            int skip0[64], skip1[64], ns = 0;
            if (r < rows_end && any3d && r >= 0 && r < SH) {
                int by = r - p->y; if (p->flip) by = (int)b->h - 1 - by;
                int a0 = p->x < 0 ? 0 : p->x, a1 = p->x + (int)b->w > SW ? SW : p->x + (int)b->w;
                for (int x = a0; x < a1; x++) {
                    int bx = x - p->x; if (p->mirror) bx = (int)b->w - 1 - bx;
                    int k = screen_at(x, r), hide = k >= 0 && is3d[k] && b->px[(size_t)by * b->w + bx];
                    if (hide) { if (ns && skip1[ns - 1] == x) skip1[ns - 1] = x + 1; else if (ns < 64) { skip0[ns] = x; skip1[ns] = x + 1; ns++; } else skip1[ns - 1] = x + 1; }
                }
            }
            if (!ns && r < rows_end) continue;
            /* rows band..r-1 whole */
            if (r > band) quad(&st, color, x0, x1, y0, y1, u0, u1, v0, v1, x0, x1, (float)band, (float)r);
            if (r == rows_end) break;
            /* row r in the pieces between its hidden runs */
            float from = x0;
            for (int k = 0; k <= ns; k++) { float to = k < ns ? (float)skip0[k] : x1; if (to > from) quad(&st, color, x0, x1, y0, y1, u0, u1, v0, v1, from, to, (float)r, (float)r + 1); if (k < ns) from = (float)skip1[k]; }
            band = r + 1;
        }
    }
}
/* This frame's pictures reach past the 4:3 screen (a wide replacement): menus then use the wide view too. */
int gnome_art_extends(void) {
    for (int k = 0; k < n_draw; k++) {
        placement *p = &places[order_g[k]]; bitmap *b = p->b;
        if (!b->tex || b->file < 0) continue;
        float want = (float)b->h * b->tw / (b->th ? b->th : 1), extra = want - b->w;
        if (extra < 0.5f) continue;
        int a = files[b->file].anchor; float x0 = (float)p->x, x1 = x0 + b->w;
        if (a == 0) { x0 -= extra / 2; x1 += extra / 2; } else if (a < 0) x1 += extra; else x0 -= extra;
        if (x0 < -0.5f || x1 > SW + 0.5f) return 1;
    }
    return 0;
}
int gnome_art_wanted(void) { return active(); }
int gnome_art_replacing(void) { init(); return packs_on && file_count > 0; }
