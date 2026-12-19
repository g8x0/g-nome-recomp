/* Script mods: the game's scripts (missions, rules, menus) replaced by compiled scripts from a mod folder.

   G-Nome's game logic is bytecode in G-NOME.BIN: 2,342 type 19 resources, all resident in the BIN's script buffer
   (key 5). RTLIB32 runs one through 0x1001FCFE: it loads the resource if its slot is empty (0x1001186A, which for
   types 13-22 just points the slot into the script buffer) and calls ExecScript 0x1001FDC6 (hooked as
   gnome_exec_script, timertrace.c), which reads the slot (RtGetResource 0x1001182D: +0 data, +4 size) and steps
   ExecStmt over the bytes. A script's slot is never emptied again: the unload switch at 0x10010B82 maps type 19 to
   its empty case (index table 0x10010C99), so whatever the slot points at stays.

   So a mod script is just other bytes behind the same slot. At the first script run this reads every
   <user data>\Mods\<mod>\Scripts\<id>.gns (compiled by tools/gnome_script.py; raw bytecode, no header), checks it
   (the id must be a type 19 resource of this BIN, found through the resource table at rt+0xBCC with 0x10046B8C;
   the bytes must split into whole statements the way ExecStmt steps over them, so a damaged file cannot send the
   VM into the middle of a record), copies it into guest memory and points the slot at it. Before every run of an
   overridden id the slot is checked again, so nothing that reloads it can bring the original back.

   Mods are taken in name order; when two mods carry the same script the first one wins and the log says which was
   skipped. A mod folder holding a file named `disabled` is skipped. Nothing in the game's files changes: delete
   the .gns (or the mod folder) and the original runs again. Every copy in a network game must run the same scripts
   (each copy runs its own), so a mod is something all players install, and the log says when one is active.

   Log lines: "[scriptmod] ..." (one per script and a summary). GNOME_SCRIPT_MODS=0 turns it off. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "recomp_types.h"
#include "recomp_trace.h"
#include "win32hle.h"

void *hle_alloc(uint32_t n);          /* graphics.c: guest-visible, zeroed */
extern const char *gnome_user_root(void);
void sub_10046B8C(void);              /* RTLIB32 resource type of (handle rt+0xBCC, id): stdcall, 0 if out of range */

#define RT() MEM32(0x10054788u)
#define SLOT(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                  MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)

enum { MAX_ID = 0x10000, MAX_SIZE = 1u << 20, TYPE_SCRIPT = 19 };

typedef struct { uint32_t va, size; char mod[64]; } override_t;
static override_t *ovr[MAX_ID];
static int state = -1;                 /* -1 not loaded yet, 0 off / nothing, 1 on */

static uint32_t call2(void (*fn)(void), uint32_t a, uint32_t b) {   /* stdcall into RTLIB32, guest registers kept */
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 4; MEM32(g_esp) = b;
    g_esp -= 4; MEM32(g_esp) = a;
    g_esp -= 4; MEM32(g_esp) = 0;                                       /* return address: ret 8 pops it */
    fn();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}

/* Record sizes ExecStmt steps over (0 = not a fixed-size statement). Same table as tools/gnome_script.py FIXED. */
static uint8_t fixed_size(uint16_t op) {
    switch (op) {
    case 0x02: case 0x39: case 0xA3: return 2;
    case 0x1B: case 0x7A: case 0x8E: case 0xD2: return 4;
    case 0x23: case 0x3C: case 0x3D: case 0x3E: case 0x72: return 6;
    case 0x04: case 0x0D: case 0x14: case 0x6D: case 0x74: case 0x75: case 0xDF: case 0x78: case 0x8A: case 0xB4: case 0xD3: return 8;
    case 0xC6: return 9;
    case 0x1A: case 0xCA: case 0x1C: case 0x1E: case 0x5C: case 0x61: case 0x65: case 0x6A: case 0x71: case 0xB7: case 0xC3:
    case 0xD4: case 0xE1: return 0x0C;
    case 0xB9: case 0xD5: case 0xD6: return 0x0E;
    case 0x4D: case 0x60: case 0x8F: case 0x99: case 0x9C: case 0xE4: return 0x10;
    case 0x2B: case 0x3A: case 0x42: case 0x53: case 0x5A: case 0x6B: case 0x7C: case 0x95: case 0xB3: case 0xB8: case 0xC2:
    case 0xC4: case 0xD9: case 0xDE: case 0xE6: return 0x12;
    case 0x11: case 0x36: case 0x63: return 0x14;
    case 0x2C: return 0x16;
    case 0x3F: return 0x18;
    case 0x0B: case 0x59: return 0x1A;
    case 0x5E: return 0x1C;
    case 0x9A: case 0xA4: case 0xA7: return 0x1E;
    case 0x17: return 0x20;
    case 0xA9: return 0x22;
    case 0x10: case 0x91: return 0x26;
    case 0x40: return 0x28;
    case 0x0E: case 0xE0: return 0x2E;
    case 0x48: case 0xC0: return 0x32;
    default: return 0;
    }
}

/* Whole statements, start to end? Returns NULL or what is wrong. */
static const char *check(const uint8_t *b, uint32_t n, uint32_t *at) {
    uint32_t p = 0;
    if (n < 2) return "empty";
    while (p < n) {
        *at = p;
        if (p + 2 > n) return "odd byte at the end";
        uint16_t op = (uint16_t)(b[p] | b[p + 1] << 8);
        int32_t len = fixed_size(op);
        if (!len) switch (op) {
            case 0x01: if (p + 10 > n) return "cut-off spawn"; len = 10 + 4 * b[p + 9]; break;
            case 0x5B: case 0xE3: if (p + 10 > n) return "cut-off if"; memcpy(&len, b + p + 6, 4); break;
            case 0xAF: case 0xA1: case 0xDB: if (p + 6 > n) return "cut-off record"; memcpy(&len, b + p + 2, 4); break;
            case 0x68: len = 6; break;
            case 0xA2: len = 2; break;
            case 0xDA: len = 16; break;
            case 0xDC: len = 12; break;
            default: return "unknown statement";
        }
        if (len < 2 || (uint32_t)len > n - p) return "record runs past the end";
        p += (uint32_t)len;
    }
    return NULL;
}

static void load_mod(const char *root, const char *mod, int *files, int *used) {
    char dir[MAX_PATH], pat[MAX_PATH], path[MAX_PATH];
    _snprintf(dir, sizeof dir, "%s\\Mods\\%s", root, mod); dir[MAX_PATH - 1] = 0;
    _snprintf(path, sizeof path, "%s\\disabled", dir); path[MAX_PATH - 1] = 0;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "[scriptmod] mod '%s' is turned off (has a 'disabled' file)\n", mod); return; }
    _snprintf(pat, sizeof pat, "%s\\Scripts\\*.gns", dir); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    uint32_t handle = MEM32(RT() + 0xBCCu);
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char *end; unsigned long id = strtoul(fd.cFileName, &end, 10);
        (*files)++;
        if (end == fd.cFileName || _stricmp(end, ".gns") || id >= MAX_ID) {
            fprintf(stderr, "[scriptmod] %s\\Scripts\\%s: the name must be <script id>.gns, skipped\n", mod, fd.cFileName); continue;
        }
        if (ovr[id]) { fprintf(stderr, "[scriptmod] script %lu: '%s' skipped, mod '%s' already replaces it\n", id, mod, ovr[id]->mod); continue; }
        uint32_t type = handle ? call2(sub_10046B8C, handle, (uint32_t)id) : 0;
        if (type != TYPE_SCRIPT) { fprintf(stderr, "[scriptmod] %s\\Scripts\\%s: resource %lu is not a script (type %u), skipped\n", mod, fd.cFileName, id, type); continue; }
        if (!fd.nFileSizeHigh && fd.nFileSizeLow > MAX_SIZE) { fprintf(stderr, "[scriptmod] %s: too big, skipped\n", fd.cFileName); continue; }
        _snprintf(path, sizeof path, "%s\\Scripts\\%s", dir, fd.cFileName); path[MAX_PATH - 1] = 0;
        FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "[scriptmod] %s: cannot open\n", path); continue; }
        uint32_t n = fd.nFileSizeLow; uint8_t *buf = hle_alloc(n + 2);          /* zeroed: an `end` after it */
        size_t got = fread(buf, 1, n, f); fclose(f);
        uint32_t at = 0; const char *bad = got == n ? check(buf, n, &at) : "read failed";
        if (bad) { fprintf(stderr, "[scriptmod] %s\\Scripts\\%s: %s at byte %u, skipped (the game's script %lu runs)\n", mod, fd.cFileName, bad, at, id); continue; }
        override_t *o = calloc(1, sizeof *o); if (!o) continue;
        o->va = hle_va(buf); o->size = n; _snprintf(o->mod, sizeof o->mod - 1, "%s", mod);
        ovr[id] = o; (*used)++;
        uint32_t slot = SLOT(id), orig = slot ? MEM32(slot + 4u) : 0;
        if (slot) { MEM32(slot) = o->va; MEM32(slot + 4u) = n; }
        if (orig) fprintf(stderr, "[scriptmod] script %lu replaced by mod '%s' (%u bytes; the game's has %u)\n", id, mod, n, orig);
        else fprintf(stderr, "[scriptmod] script %lu replaced by mod '%s' (%u bytes)\n", id, mod, n);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static int cmp_names(const void *a, const void *b) { return _stricmp((const char *)a, (const char *)b); }

static void init(void) {
    const char *e = getenv("GNOME_SCRIPT_MODS");
    state = 0;
    if (e && *e == '0') { fprintf(stderr, "[scriptmod] off (GNOME_SCRIPT_MODS=0)\n"); fflush(stderr); return; }
    const char *root = gnome_user_root(); if (!root) return;
    char pat[MAX_PATH]; _snprintf(pat, sizeof pat, "%s\\Mods\\*", root); pat[MAX_PATH - 1] = 0;
    static char names[256][64]; int count = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.' && strlen(fd.cFileName) < 64 && count < 256)
            strcpy(names[count++], fd.cFileName);
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    qsort(names, count, sizeof names[0], cmp_names);
    int files = 0, used = 0;
    for (int i = 0; i < count; i++) load_mod(root, names[i], &files, &used);
    if (used) fprintf(stderr, "[scriptmod] %d game script%s replaced by mods (every player in a network game needs the same mods)\n", used, used == 1 ? "" : "s");
    else fprintf(stderr, "[scriptmod] no script mods (%s\\Mods\\<mod>\\Scripts\\<id>.gns)\n", root);
    fflush(stderr);
    state = used > 0;
}

/* From gnome_exec_script (timertrace.c), before each script runs; its slot is loaded by then (0x1001FCFE). */
void gnome_scriptmod_enter(uint32_t sid) {
    if (state < 0) { if (!RT()) return; init(); }
    if (state <= 0 || sid >= MAX_ID || !ovr[sid]) return;
    uint32_t slot = SLOT(sid);
    if (slot && MEM32(slot) != ovr[sid]->va) {
        MEM32(slot) = ovr[sid]->va; MEM32(slot + 4u) = ovr[sid]->size;
    }
    static uint8_t seen[MAX_ID / 8];
    if (!(seen[sid >> 3] & (1u << (sid & 7)))) {
        seen[sid >> 3] |= (uint8_t)(1u << (sid & 7));
        fprintf(stderr, "[scriptmod] script %u runs from mod '%s'\n", sid, ovr[sid]->mod); fflush(stderr);
    }
}

/* Text mods: the game's own words (mission objectives, mission names, menu and HUD labels) from a mod folder.

   Every constant text in G-Nome is one string in the BIN's string pool (key 4): a script names it as 0x8000 | its
   offset, and RTLIB32 turns that into a pointer in exactly one place, ResGetConstStr 0x10046941 (stdcall: resource
   handle rt+0xBCC, offset; returns [handle+0x294] + offset while offset < [handle+0x3FC]). Its one direct caller is
   the string-id resolver 0x100227EE that FORMAT_STRING, text items and every builtin taking a string use; calls from
   the other modules go through the dispatch table. tools/patch_lift.py routes both to gnome_const_str below, which
   answers with the mod's text instead. Nothing in the pool is overwritten, so a replacement can be any length.

   <user data>\Mods\<mod>\Text.txt, UTF-8, one string per line: its id in hex, a tab (or spaces), the new text.
   `\n` is a line break and `\\` a backslash; lines starting with # are comments. tools/gnome_script.py `strings`
   writes every id with its text in this layout, e.g. `8D81	Obtain IFF code from motor pool`. Mods are read in
   name order and the first mod to replace a string wins; a mod folder with a `disabled` file is skipped.
   GNOME_TEXT_MODS=0 (or the launcher's script mods switch, GNOME_SCRIPT_MODS=0) turns it off.
   GNOME_TRACE_STRINGS=1 logs each replaced string as the game asks for it. Log lines: "[textmod] ...". */
void sub_10046941(void);              /* RTLIB32 ResGetConstStr */

enum { MAX_TEXT = 0x8000, MAX_LINE = 2048 };
static uint32_t *text_va;              /* [offset] -> guest address of the replacement, 0 = the game's own */
static char (*text_mod)[64];
static int text_state = -1;

static int pool_start(uint32_t handle, uint32_t off) {     /* off is where a string begins in the pool */
    uint32_t base = MEM32(handle + 0x294u), size = MEM32(handle + 0x3FCu);
    return base && off < size && (off == 0 || MEM8(base + off - 1u) == 0);
}

static void text_file(const char *root, const char *mod, uint32_t handle, int *used) {
    char path[MAX_PATH], line[MAX_LINE];
    _snprintf(path, sizeof path, "%s\\Mods\\%s\\disabled", root, mod); path[MAX_PATH - 1] = 0;
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return;
    _snprintf(path, sizeof path, "%s\\Mods\\%s\\Text.txt", root, mod); path[MAX_PATH - 1] = 0;
    FILE *f = fopen(path, "rb"); if (!f) return;
    int n = 0, ln = 0;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *p = line;
        if (ln == 1 && (uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;   /* BOM */
        size_t k = strlen(p); while (k && (p[k - 1] == '\n' || p[k - 1] == '\r')) p[--k] = 0;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') continue;
        char *end; unsigned long id = strtoul(p, &end, 16);
        if (end == p || (*end != ' ' && *end != '\t') || id < 0x8000 || id >= 0x8000 + MAX_TEXT) {
            fprintf(stderr, "[textmod] %s\\Text.txt line %d: start with a string id such as 8D81, then a tab and the text\n", mod, ln); continue;
        }
        uint32_t off = (uint32_t)(id - 0x8000);
        if (!pool_start(handle, off)) { fprintf(stderr, "[textmod] %s\\Text.txt line %d: %04lX is not a string of this game, skipped\n", mod, ln, id); continue; }
        if (text_va[off]) { fprintf(stderr, "[textmod] string %04lX: '%s' skipped, mod '%s' already replaces it\n", id, mod, text_mod[off]); continue; }
        while (*end == ' ' || *end == '\t') end++;
        char raw[MAX_LINE]; size_t r = 0;                     /* escapes */
        for (const char *s = end; *s && r + 1 < sizeof raw; s++) {
            if (s[0] == '\\' && s[1] == 'n') { raw[r++] = '\n'; s++; }
            else if (s[0] == '\\' && s[1] == '\\') { raw[r++] = '\\'; s++; }
            else raw[r++] = *s;
        }
        raw[r] = 0;
        wchar_t w[MAX_LINE]; char ansi[MAX_LINE];             /* UTF-8 file, ANSI game text */
        int wn = MultiByteToWideChar(CP_UTF8, 0, raw, -1, w, MAX_LINE);
        int an = wn ? WideCharToMultiByte(CP_ACP, 0, w, -1, ansi, sizeof ansi, NULL, NULL) : 0;
        if (!an) { memcpy(ansi, raw, r + 1); an = (int)r + 1; }
        char *g = hle_alloc((uint32_t)an + 1); memcpy(g, ansi, (size_t)an);
        text_va[off] = hle_va(g); _snprintf(text_mod[off], 63, "%s", mod); n++;
    }
    fclose(f);
    if (n) fprintf(stderr, "[textmod] mod '%s': %d string%s\n", mod, n, n == 1 ? "" : "s");
    *used += n;
}

static void text_init(uint32_t handle) {
    text_state = 0;
    const char *e = getenv("GNOME_TEXT_MODS"), *s = getenv("GNOME_SCRIPT_MODS");   /* the launcher's one switch covers both */
    if ((e && *e == '0') || (s && *s == '0')) { fprintf(stderr, "[textmod] off (%s=0)\n", e && *e == '0' ? "GNOME_TEXT_MODS" : "GNOME_SCRIPT_MODS"); fflush(stderr); return; }
    const char *root = gnome_user_root(); if (!root) return;
    text_va = calloc(MAX_TEXT, sizeof *text_va); text_mod = calloc(MAX_TEXT, sizeof *text_mod);
    if (!text_va || !text_mod) return;
    char pat[MAX_PATH]; _snprintf(pat, sizeof pat, "%s\\Mods\\*", root); pat[MAX_PATH - 1] = 0;
    static char names[256][64]; int count = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.' && strlen(fd.cFileName) < 64 && count < 256)
            strcpy(names[count++], fd.cFileName);
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    qsort(names, count, sizeof names[0], cmp_names);
    int used = 0;
    for (int i = 0; i < count; i++) text_file(root, names[i], handle, &used);
    if (used) fprintf(stderr, "[textmod] %d game string%s replaced by mods\n", used, used == 1 ? "" : "s");
    fflush(stderr);
    text_state = used > 0;
}

/* ResGetConstStr boundary (tools/patch_lift.py): the game's string, or the mod's. */
void gnome_const_str(void) {
    uint32_t handle = MEM32(g_esp + 4u), off = MEM32(g_esp + 8u);
    sub_10046941();
    if (text_state < 0 && handle && MEM32(handle + 0x294u) && RT() && handle == MEM32(RT() + 0xBCCu)) text_init(handle);
    if (text_state > 0 && g_eax && off < MAX_TEXT && text_va[off] && handle == MEM32(RT() + 0xBCCu)) {
        g_eax = text_va[off];
        if (getenv("GNOME_TRACE_STRINGS")) { fprintf(stderr, "[textmod] string %04X from mod '%s'\n", 0x8000u | off, text_mod[off]); fflush(stderr); }
    }
}
