#include "env.h"
/* Texture modding for the Hardware 3D renderer.

   Every frame of every game texture is named by a 64-bit FNV-1a hash of its
   8-bit pixel indices and size: "<16 hex digits>_<w>x<h>.png". The name does
   not depend on lighting, palette, run or mission, so a replacement made once
   keeps working.

   Export (GNOME_TEXTURE_DUMP=1, Companion "Export textures"): each texture the
   GPU path uploads is written once to <user data>\Textures\Export, coloured
   with the unshaded game palette; index 0 (the game's hole) is transparent.

   Replace (GNOME_TEXTURE_PACKS, on unless 0; Companion "Texture packs"): any
   image Windows can decode (PNG, JPG, BMP, TIFF, DDS...) anywhere under
   <user data>\Textures\Replace whose file name starts with those 16 hex digits
   is drawn instead, at its own size. Pixels with alpha below 128 are holes.
   The game's per-polygon lighting is applied on the GPU as a tint
   (rw_gpu_live.c). The Original renderer never uses replacements, so the
   game's own picture and behaviour stay as they were. */
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gpu3d/gpu3d.h"
#include "texmod.h"

extern const char *gnome_user_root(void);

#define SLOTS 8192u /* power of two; open addressing */
typedef struct { uint64_t hash; wchar_t *path; gpu3d_tex *gpu; int state; } entry; /* state 0 not loaded, 1 loaded, -1 failed */
static entry packs[SLOTS];
static unsigned pack_count;
static uint64_t seen[SLOTS * 2];
static int inited, dump_on, packs_on;
static wchar_t export_dir[MAX_PATH], replace_dir[MAX_PATH];

uint64_t gnome_texmod_hash(const uint8_t *px, unsigned w, unsigned h, unsigned pitch) {
    uint64_t x = 14695981039346656037ull;
    x = (x ^ w) * 1099511628211ull; x = (x ^ h) * 1099511628211ull;
    for (unsigned y = 0; y < h; y++)
        for (unsigned i = 0; i < w; i++) x = (x ^ px[y * pitch + i]) * 1099511628211ull;
    return x ? x : 1;
}

static int hexval(wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1; }

static void add_pack(const wchar_t *dir, const wchar_t *name) {
    uint64_t h = 0;
    for (int i = 0; i < 16; i++) { int v = hexval(name[i]); if (v < 0) return; h = h << 4 | (unsigned)v; }
    if (name[16] && name[16] != L'_' && name[16] != L'.' && name[16] != L'-' && name[16] != L' ') return;
    if (!h || pack_count >= SLOTS / 2) return;
    unsigned k = (unsigned)(h ^ h >> 32) & (SLOTS - 1);
    while (packs[k].hash && packs[k].hash != h) k = (k + 1) & (SLOTS - 1);
    if (packs[k].hash) return; /* first one found wins; reported below */
    size_t n = wcslen(dir) + wcslen(name) + 2;
    wchar_t *p = (wchar_t *)malloc(n * sizeof *p); if (!p) return;
    _snwprintf(p, n, L"%s\\%s", dir, name);
    packs[k].hash = h; packs[k].path = p; pack_count++;
}

static void scan(const wchar_t *dir, int depth) {
    wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW f;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    HANDLE s = FindFirstFileW(pat, &f); if (s == INVALID_HANDLE_VALUE) return;
    do {
        if (f.cFileName[0] == L'.') continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 8) { wchar_t sub[MAX_PATH]; _snwprintf(sub, MAX_PATH, L"%s\\%s", dir, f.cFileName); scan(sub, depth + 1); }
        } else add_pack(dir, f.cFileName);
    } while (FindNextFileW(s, &f));
    FindClose(s);
}

static void init(void) {
    if (inited) return; inited = 1;
    const char *root = gnome_user_root(); if (!root) return;
    wchar_t base[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, root, -1, base, MAX_PATH);
    wchar_t tex[MAX_PATH]; _snwprintf(tex, MAX_PATH, L"%s\\Textures", base);
    _snwprintf(export_dir, MAX_PATH, L"%s\\Export", tex);
    _snwprintf(replace_dir, MAX_PATH, L"%s\\Replace", tex);
    const char *d = getenv("GNOME_TEXTURE_DUMP"), *p = getenv("GNOME_TEXTURE_PACKS");
    dump_on = d ? atoi(d) : 0;
    packs_on = !p || atoi(p) != 0;
    /* Make the folders so a player can find where packs go. */
    CreateDirectoryW(tex, NULL); CreateDirectoryW(replace_dir, NULL);
    if (dump_on) CreateDirectoryW(export_dir, NULL);
    if (packs_on) scan(replace_dir, 0);
    fprintf(stderr, "[texmod] packs %s: %u replacement textures in %ls; export %s\n", packs_on ? "on" : "off", pack_count, replace_dir,
            dump_on ? "on" : "off");
}

int gnome_texmod_wanted(void) { init(); return dump_on || packs_on; }

/* ---- PNG writer (stored deflate: no compression library needed) ---- */
static uint32_t crc_table[256];
static uint32_t crc(uint32_t c, const uint8_t *b, size_t n) {
    if (!crc_table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ v >> 1 : v >> 1; crc_table[i] = v; }
    c = ~c; while (n--) c = crc_table[(c ^ *b++) & 255] ^ c >> 8; return ~c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n) {
    uint8_t h[8]; be32(h, n); memcpy(h + 4, type, 4); fwrite(h, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    uint32_t c = crc(crc(0, (const uint8_t *)type, 4), data, n); be32(h, c); fwrite(h, 1, 4, f);
}
static int write_png(const wchar_t *path, const uint8_t *rgba, unsigned w, unsigned h) {
    size_t raw = (size_t)h * (w * 4 + 1), blocks = raw / 65535 + 1;
    uint8_t *z = (uint8_t *)malloc(2 + raw + blocks * 5 + 4); if (!z) return 0;
    uint8_t *line = (uint8_t *)malloc(raw); if (!line) { free(z); return 0; }
    for (unsigned y = 0; y < h; y++) { line[y * (w * 4 + 1)] = 0; memcpy(line + y * (w * 4 + 1) + 1, rgba + (size_t)y * w * 4, w * 4); }
    size_t o = 0; z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw; i++) { a = (a + line[i]) % 65521; b = (b + a) % 65521; }
    for (size_t i = 0; i < raw || i == 0;) {
        size_t n = raw - i > 65535 ? 65535 : raw - i;
        z[o++] = i + n >= raw; z[o++] = (uint8_t)n; z[o++] = (uint8_t)(n >> 8); z[o++] = (uint8_t)~n; z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, line + i, n); o += n; i += n; if (!n) break;
    }
    be32(z + o, b << 16 | a); o += 4;
    FILE *f = _wfopen(path, L"wb"); int ok = 0;
    if (f) {
        static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
        uint8_t ihdr[13]; be32(ihdr, w); be32(ihdr + 4, h); ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
        chunk(f, "IHDR", ihdr, 13); chunk(f, "IDAT", z, (uint32_t)o); chunk(f, "IEND", NULL, 0);
        ok = !ferror(f); fclose(f);
    }
    free(line); free(z); return ok;
}

void gnome_texmod_dump(uint64_t hash, const uint8_t *px, unsigned w, unsigned h, unsigned pitch, const uint32_t *pal) {
    init(); if (!dump_on) return;
    unsigned k = (unsigned)(hash ^ hash >> 32) & (SLOTS * 2 - 1);
    while (seen[k] && seen[k] != hash) k = (k + 1) & (SLOTS * 2 - 1);
    if (seen[k]) return; seen[k] = hash;
    wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%s\\%016llX_%ux%u.png", export_dir, (unsigned long long)hash, w, h);
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * h * 4); if (!rgba) return;
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
        uint8_t v = px[y * pitch + x]; uint32_t c = pal[v]; uint8_t *o = rgba + ((size_t)y * w + x) * 4;
        o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c; o[3] = v ? 255 : 0;
    }
    write_png(path, rgba, w, h); free(rgba);
    if (dump_on >= 2) { /* diagnostic: the raw indices beside the picture */
        _snwprintf(path, MAX_PATH, L"%s\\%016llX_%ux%u.idx", export_dir, (unsigned long long)hash, w, h);
        FILE *f = _wfopen(path, L"wb"); if (f) { for (unsigned y = 0; y < h; y++) fwrite(px + y * pitch, 1, w, f); fclose(f); }
    }
}
void gnome_texmod_dump_raw(const char *name, const void *data, size_t n) {
    init(); if (dump_on < 2) return;
    wchar_t path[MAX_PATH]; _snwprintf(path, MAX_PATH, L"%s\\%hs", export_dir, name);
    FILE *f = _wfopen(path, L"wb"); if (f) { fwrite(data, 1, n, f); fclose(f); }
}

/* ---- Replacement loading through WIC ---- */
static IWICImagingFactory *wic;
static uint32_t *decode(const wchar_t *path, unsigned *w, unsigned *h) {
    if (!wic) {
        CoInitializeEx(NULL, COINIT_MULTITHREADED);
        if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic))) return NULL;
    }
    IWICBitmapDecoder *dec = NULL; IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *cv = NULL; uint32_t *px = NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(wic, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(wic, &cv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(cv, w, h)) && *w && *h && *w <= 4096 && *h <= 4096 &&
        (px = (uint32_t *)malloc((size_t)*w * *h * 4)) != NULL) {
        if (FAILED(IWICFormatConverter_CopyPixels(cv, NULL, *w * 4, *w * *h * 4, (BYTE *)px))) { free(px); px = NULL; }
    }
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    return px;
}

/* Any image file -> a keyed GPU texture, the way replacement textures are made
   (also used by model replacements, modelmod.c). */
gpu3d_tex *gnome_texmod_load(const wchar_t *path, unsigned *ow, unsigned *oh) {
    unsigned w = 0, h = 0; uint32_t *px = decode(path, &w, &h); gpu3d_tex *t = NULL;
    if (ow) *ow = w; if (oh) *oh = h;
    if (!px) return NULL;
    for (size_t i = 0; i < (size_t)w * h; i++) { uint32_t c = px[i]; px[i] = (c >> 24) < 128 ? 0 : (c & 0xFFFFFF) ? (c & 0xFFFFFF) : 0x010101; }
    gpu3d_image img = {.bits = px, .w = (int)w, .h = (int)h, .pitch = (int)w * 4, .bpp = 32,
                       .rmask = 0xFF0000, .gmask = 0xFF00, .bmask = 0xFF, .keyed = 1, .key_lo = 0, .key_hi = 0};
    gpu3d_texture(&t, 1, &img); free(px); return t;
}
/* An image file as 0xAARRGGBB pixels, alpha premultiplied (for blending with ONE, INVSRCALPHA). */
uint32_t *gnome_texmod_decode_rgba(const wchar_t *path, unsigned *w, unsigned *h) {
    uint32_t *px = decode(path, w, h); if (!px) return NULL;
    for (size_t i = 0; i < (size_t)*w * *h; i++) { uint32_t c = px[i], a = c >> 24;
        px[i] = a << 24 | ((c >> 16 & 255) * a / 255) << 16 | ((c >> 8 & 255) * a / 255) << 8 | (c & 255) * a / 255; }
    return px;
}
int gnome_texmod_png(const wchar_t *path, const uint8_t *rgba, unsigned w, unsigned h) { return write_png(path, rgba, w, h); }

/* Hot reload: the Replace folder changed (modders save over a file and look).
   Every loaded replacement is dropped and the folder scanned again; the
   generation tells rw_gpu_live.c to forget the textures it holds. */
static unsigned generation = 1;
unsigned gnome_texmod_generation(void) { return generation; }
void gnome_texmod_reload(void) {
    init();
    for (unsigned i = 0; i < SLOTS; i++) { if (packs[i].gpu) gpu3d_texture_free(&packs[i].gpu); free(packs[i].path); }
    memset(packs, 0, sizeof packs); pack_count = 0;
    if (packs_on) scan(replace_dir, 0);
    generation++;
    fprintf(stderr, "[texmod] reloaded: %u replacement textures\n", pack_count);
}
const wchar_t *gnome_texmod_replace_dir(void) { init(); return replace_dir; }

gpu3d_tex *gnome_texmod_replacement(uint64_t hash) {
    init(); if (!packs_on || !pack_count) return NULL;
    unsigned k = (unsigned)(hash ^ hash >> 32) & (SLOTS - 1);
    while (packs[k].hash && packs[k].hash != hash) k = (k + 1) & (SLOTS - 1);
    entry *e = &packs[k]; if (!e->hash) return NULL;
    if (e->state == 0) {
        unsigned w = 0, h = 0; uint32_t *px = decode(e->path, &w, &h);
        e->state = -1;
        if (px) {
            /* BGRA -> keyed RGB: alpha < 128 is a hole (key 0); opaque black
               moves to 0x010101 so it is not taken for the key. The toolkit
               then bleeds hole colours from neighbours, as for the originals. */
            for (size_t i = 0; i < (size_t)w * h; i++) { uint32_t c = px[i]; px[i] = (c >> 24) < 128 ? 0 : (c & 0xFFFFFF) ? (c & 0xFFFFFF) : 0x010101; }
            gpu3d_image img = {.bits = px, .w = (int)w, .h = (int)h, .pitch = (int)w * 4, .bpp = 32,
                               .rmask = 0xFF0000, .gmask = 0xFF00, .bmask = 0xFF, .keyed = 1, .key_lo = 0, .key_hi = 0};
            gpu3d_texture(&e->gpu, 1, &img); free(px);
            if (e->gpu) e->state = 1;
        }
        fprintf(stderr, "[texmod] %016llX: %s %ls (%ux%u)\n", (unsigned long long)hash, e->state > 0 ? "replaced by" : "could not load", e->path, w, h);
    }
    return e->state > 0 ? e->gpu : NULL;
}
