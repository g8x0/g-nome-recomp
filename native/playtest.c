#include "env.h"
/*
 * Playtest recorder, ported from the owner's FFMQ recomp (src/ffmq_playtest.c),
 * which follows Illusion of Gaia's owner-playtest method.
 *
 * Off unless GNOME_DIAG=1 (files go to <user data>\Diagnostics; the Companion
 * "Playtest recorder" option sets it) or GNOME_DIAG_DIR names a folder. When on:
 *
 *   Ctrl+Shift+B  a bug mark: mark-<id>.bmp (the next picture presented, the
 *                 real GPU picture with Hardware 3D) and a MARK line in the
 *                 session log. Marks count from 1 per session; the window
 *                 title shows "MARK n" for 2 s. Play is not paused.
 *                 Original renderer: also mark-<id>-motion/f000.bmp ... the
 *                 last 3 s of presented frames, ending on the marked one.
 *                 Hardware 3D: mark-<id>-after/f00.bmp ... the next 2 s
 *                 instead (its pictures exist only on the GPU, and the pinned
 *                 toolkit reads them back only for shots).
 *   Ctrl+Shift+N  after a mark: a one-line note box; saved as mark-<id>.txt.
 *   Ctrl+Shift+M  "copy for agent": mark-<id>-prompt.md for the latest mark,
 *                 also put on the clipboard.
 *   These keys are swallowed: the game never receives the messages, and its
 *   key polls do not see B/N/M while Ctrl+Shift is held.
 *
 *   session-<t>.txt  build (exe path, size, time, MD5), the GNOME_* settings,
 *                    then render-state changes, marks, notes and prompts.
 *   inputs-<t>.txt   every key/mouse message the game's window received:
 *                    "ms present msg wparam lparam".
 *   polls-<t>.txt    every CHANGE in what the game's key polls returned
 *                    (GetKeyState/GetAsyncKeyState): "ms present api vk value".
 *                    The FFMQ finding: input that a replay feeds per game poll
 *                    stays in step; input fed per frame drifts.
 *   hashes-<t>.txt   once a second "ms present state fnv(all) module:fnv ..."
 *                    over the writable sections of every guest module, so two
 *                    sessions can be compared second by second.
 *
 * Not ported: save states (G-Nome has none) and exact power-on replay (the
 * game's scripts run on real time). Logs are flushed every 30 s, at each mark
 * and at exit. Test hooks (seconds since start): GNOME_DIAG_MARK_AT (comma
 * list), GNOME_DIAG_NOTE_AT + GNOME_DIAG_NOTE_TEXT, GNOME_DIAG_PROMPT_AT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "native32.h"
#include "gpu3d/gpu3d.h"

#define W 640
#define H 480
static int s_on;
static char s_dir[MAX_PATH];
static long long s_session;
static FILE *s_log, *s_inputs, *s_polls, *s_hashes;
static DWORD s_t0;
static volatile LONG s_presents;
static unsigned s_mark_id, s_mark_n;
static unsigned s_state = 0xFFFF;
static int s_gpu;
static CRITICAL_SECTION s_lock;

typedef struct { char name[16]; uint32_t start, size; } region;
static region s_regions[64];
static int s_region_count;

static DWORD now_ms(void) { return GetTickCount() - s_t0; }
static void path_of(char *out, const char *leaf) { _snprintf(out, MAX_PATH, "%s\\%s", s_dir, leaf); out[MAX_PATH - 1] = 0; }
int gnome_playtest_active(void) { return s_on; }

static void write_bmp(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb"); if (!f) return;
    BITMAPFILEHEADER fh = {0}; BITMAPINFOHEADER ih = {0};
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + (DWORD)w * h * 4;
    ih.biSize = sizeof ih; ih.biWidth = w; ih.biHeight = -h; ih.biPlanes = 1; ih.biBitCount = 32;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(px, 4, (size_t)w * h, f); fclose(f);
}

static void exe_md5(const char *path, char out[33]) {
    strcpy(out, "unknown");
    HCRYPTPROV prov; HCRYPTHASH hash; FILE *f = fopen(path, "rb"); if (!f) return;
    if (CryptAcquireContextA(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(prov, CALG_MD5, 0, 0, &hash)) {
            static unsigned char buf[1 << 16]; size_t n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) CryptHashData(hash, buf, (DWORD)n, 0);
            unsigned char d[16]; DWORD dl = 16;
            if (CryptGetHashParam(hash, HP_HASHVAL, d, &dl, 0)) for (int i = 0; i < 16; i++) sprintf(out + i * 2, "%02x", d[i]);
            CryptDestroyHash(hash);
        }
        CryptReleaseContext(prov, 0);
    }
    fclose(f);
}

/* ---- guest memory hashes: writable sections read from each PE header ---- */
static void add_module(const char *name, uint32_t base) {
    const uint8_t *b = (const uint8_t *)(uintptr_t)base;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(b, &mi, sizeof mi) || mi.State != MEM_COMMIT) return;
    if (b[0] != 'M' || b[1] != 'Z') return;
    const uint8_t *pe = b + *(const uint32_t *)(b + 0x3C);
    if (pe[0] != 'P' || pe[1] != 'E') return;
    unsigned sections = *(const uint16_t *)(pe + 6), optional = *(const uint16_t *)(pe + 20);
    const uint8_t *s = pe + 24 + optional;
    for (unsigned i = 0; i < sections && s_region_count < 64; i++, s += 40) {
        uint32_t chars = *(const uint32_t *)(s + 36), vsize = *(const uint32_t *)(s + 8), rva = *(const uint32_t *)(s + 12);
        if (!(chars & 0x80000000u) || !vsize) continue;   /* IMAGE_SCN_MEM_WRITE */
        region *r = &s_regions[s_region_count++];
        _snprintf(r->name, sizeof r->name, "%.8s%.7s", name, (const char *)s);
        r->name[sizeof r->name - 1] = 0; r->start = base + rva; r->size = vsize;
    }
}
void gnome_playtest_modules(const native32_module_t *m, int n) {
    if (!s_on) return;
    for (int i = 0; i < n; i++) { char nm[9]; _snprintf(nm, 9, "%s", m[i].name); nm[8] = 0; char *d = strchr(nm, '.'); if (d) *d = 0; add_module(nm, m[i].base); }
    if (s_log) { fprintf(s_log, "regions:"); for (int i = 0; i < s_region_count; i++) fprintf(s_log, " %s@%08X+%X", s_regions[i].name, s_regions[i].start, s_regions[i].size); fprintf(s_log, "\n"); fflush(s_log); }
}
static uint32_t fnv(const uint8_t *p, uint32_t n, uint32_t h) { while (n--) { h ^= *p++; h *= 16777619u; } return h; }
static void hashes_write(void) {
    if (!s_hashes) return;
    uint32_t all = 2166136261u; char line[4096]; int o = 0;
    for (int i = 0; i < s_region_count && o < (int)sizeof line - 40; i++) {
        uint32_t h = fnv((const uint8_t *)(uintptr_t)s_regions[i].start, s_regions[i].size, 2166136261u);
        all = fnv((const uint8_t *)&h, 4, all);
        o += _snprintf(line + o, sizeof line - o, " %s:%08x", s_regions[i].name, h);
    }
    fprintf(s_hashes, "%lu %ld %u %08x%s\n", now_ms(), s_presents, s_state, all, line);
}

/* ---- window title flash ---- */
static HWND game_window(void) {
    HWND h = FindWindowA("VIEW_CLASS", NULL); DWORD pid = 0;
    if (h) GetWindowThreadProcessId(h, &pid);
    return h && pid == GetCurrentProcessId() ? h : NULL;
}
static char s_title[256]; static DWORD s_title_until;
static void flash_title(const char *text, DWORD ms) {
    HWND h = game_window(); if (!h) return;
    if (!s_title_until) GetWindowTextA(h, s_title, sizeof s_title);
    SetWindowTextA(h, text); s_title_until = GetTickCount() + ms;
}

/* ---- motion: Original renderer keeps the last 3 s; Hardware 3D shoots the next 2 s ---- */
enum { MOTION = 45, MOTION_EVERY_MS = 66 };
static uint32_t *s_ring; static int s_ring_head, s_ring_count; static DWORD s_ring_last;
static int s_after_left; static unsigned s_after_id; static DWORD s_after_next; static int s_after_index;
static int s_shot_due; static unsigned s_shot_id;

static void flush_all(void) {
    if (s_log) fflush(s_log); if (s_inputs) fflush(s_inputs);
    if (s_polls) fflush(s_polls); if (s_hashes) fflush(s_hashes);
}

static void do_mark(void) {
    unsigned id = (unsigned)time(NULL); if (id <= s_mark_id) id = s_mark_id + 1;
    s_mark_id = id; s_mark_n++;
    char leaf[96], path[MAX_PATH];
    _snprintf(leaf, sizeof leaf, "mark-%u.bmp", id); path_of(path, leaf);
    s_shot_due = 1; s_shot_id = id;
    if (s_log) fprintf(s_log, "%lu MARK #%u present=%ld state=%u renderer=%s mark-%u.bmp\n", now_ms(), s_mark_n, s_presents, s_state, s_gpu ? "hardware" : "original", id);
    if (!s_gpu && s_ring && s_ring_count) {
        char dir[MAX_PATH]; _snprintf(leaf, sizeof leaf, "mark-%u-motion", id); path_of(dir, leaf); CreateDirectoryA(dir, NULL);
        for (int i = 0; i < s_ring_count; i++) {
            int slot = (s_ring_head - s_ring_count + i + MOTION) % MOTION;
            char f[MAX_PATH]; _snprintf(f, sizeof f, "%s\\f%03d.bmp", dir, i);
            write_bmp(f, s_ring + (size_t)slot * W * H, W, H);
        }
    } else if (s_gpu) {
        char dir[MAX_PATH]; _snprintf(leaf, sizeof leaf, "mark-%u-after", id); path_of(dir, leaf); CreateDirectoryA(dir, NULL);
        s_after_left = 10; s_after_id = id; s_after_next = GetTickCount() + 200; s_after_index = 0;
    }
    hashes_write(); flush_all();
    char t[96]; _snprintf(t, sizeof t, "G-Nome - MARK %u", s_mark_n); flash_title(t, 2000);
}

static void do_note(const char *test_text) {
    if (!s_mark_id) return;
    char leaf[64], path[MAX_PATH]; _snprintf(leaf, sizeof leaf, "mark-%u.txt", s_mark_id); path_of(path, leaf);
    if (test_text) { FILE *f = fopen(path, "w"); if (f) { fputs(test_text, f); fputc('\n', f); fclose(f); } }
    else {
        char q[MAX_PATH * 2], cmd[4096]; size_t o = 0;   /* PowerShell single-quoted: ' doubles */
        for (const char *c = path; *c && o + 2 < sizeof q; c++) { if (*c == '\'') q[o++] = '\''; q[o++] = *c; }
        q[o] = 0;
        _snprintf(cmd, sizeof cmd,
                  "powershell.exe -NoProfile -WindowStyle Hidden -Command \"Add-Type -AssemblyName Microsoft.VisualBasic; "
                  "$t = [Microsoft.VisualBasic.Interaction]::InputBox('What is wrong at MARK %u?', 'G-Nome mark note'); "
                  "if ($t) { Set-Content -LiteralPath '%s' -Value $t -Encoding UTF8 }\"", s_mark_n, q);
        STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }
    if (s_log) { fprintf(s_log, "%lu NOTE mark-%u.txt #%u\n", now_ms(), s_mark_id, s_mark_n); fflush(s_log); }
}

static void do_prompt(void) {
    if (!s_mark_id) return;
    char leaf[96], path[MAX_PATH], note[600] = "";
    _snprintf(leaf, sizeof leaf, "mark-%u.txt", s_mark_id); path_of(path, leaf);
    FILE *nf = fopen(path, "rb");
    if (nf) {
        size_t n = fread(note, 1, sizeof note - 1, nf); fclose(nf); note[n] = 0;
        char *t = note;
        if ((unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF) memmove(t, t + 3, strlen(t + 3) + 1);
        for (char *e = t + strlen(t); e > t && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ');) *--e = 0;
    }
    char *txt = malloc(8192); if (!txt) return;
    unsigned id = s_mark_id;
    _snprintf(txt, 8192,
              "G-Nome recomp bug report: MARK %u (session %lld)\n\n"
              "What's wrong: %s\n\n"
              "Where: renderer %s, render state %u, %lu ms into the session, present %ld\n\n"
              "Files (in %s):\n"
              "- mark-%u.bmp: the picture on screen\n"
              "- %s\n"
              "- session-%lld.txt: build MD5, settings and the MARK line (#%u)\n"
              "- inputs-%lld.txt / polls-%lld.txt: every input message and every change the game's key polls saw\n"
              "- hashes-%lld.txt: guest memory hashes once a second\n\n"
              "Please: find the cause from these files and the code (rw_gpu_live.c for Hardware 3D), reproduce it on the private test desktop "
              "(tools/hidden_run.py + native_probe.py or gnome_bot.py), fix it, and capture the same moment again to prove the fix.\n",
              s_mark_n, s_session, note[0] ? note : "(no note: see the screenshot and the clip)",
              s_gpu ? "Hardware 3D" : "Original", s_state, now_ms(), s_presents, s_dir, id,
              s_gpu ? "mark-<id>-after/f00.bmp ...: the 2 s after the mark" : "mark-<id>-motion/f000.bmp ...: the 3 s before the mark, the last is the marked frame",
              s_session, s_mark_n, s_session, s_session, s_session);
    { char *p = strstr(txt, "<id>"); if (p) { char tmp[32]; _snprintf(tmp, sizeof tmp, "%u", id); size_t tl = strlen(tmp); memmove(p + tl, p + 4, strlen(p + 4) + 1); memcpy(p, tmp, tl); } }
    _snprintf(leaf, sizeof leaf, "mark-%u-prompt.md", id); path_of(path, leaf);
    FILE *pf = fopen(path, "w"); if (pf) { fputs(txt, pf); fclose(pf); }
    if (OpenClipboard(NULL)) {
        EmptyClipboard(); size_t n = strlen(txt) + 1; HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
        if (g) { memcpy(GlobalLock(g), txt, n); GlobalUnlock(g); if (!SetClipboardData(CF_TEXT, g)) GlobalFree(g); }
        CloseClipboard();
    }
    free(txt);
    char t[96]; _snprintf(t, sizeof t, "G-Nome - MARK %u copied for the agent", s_mark_n); flash_title(t, 3000);
    if (s_log) { fprintf(s_log, "%lu PROMPT mark-%u-prompt.md #%u\n", now_ms(), id, s_mark_n); fflush(s_log); }
}

/* ---- hooks called by probe_input.c ---- */
static int combo(void) { return (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000); }
static int hotkey(int vk) { return vk == 'B' || vk == 'N' || vk == 'M'; }
int gnome_playtest_message(const MSG *m) {
    if (!s_on || !m) return 0;
    UINT msg = m->message;
    int key = msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP;
    int mouse = msg >= WM_LBUTTONDOWN && msg <= WM_MBUTTONDBLCLK;
    if (key && hotkey((int)m->wParam) && combo()) {
        if (msg == WM_KEYDOWN && !(m->lParam & 0x40000000)) {
            EnterCriticalSection(&s_lock);
            if (m->wParam == 'B') do_mark(); else if (m->wParam == 'N') do_note(NULL); else do_prompt();
            LeaveCriticalSection(&s_lock);
        }
        return 1;   /* swallowed */
    }
    if ((key || mouse || msg == WM_CHAR) && s_inputs)
        fprintf(s_inputs, "%lu %ld %04X %08lX %08lX\n", now_ms(), s_presents, msg, (unsigned long)m->wParam, (unsigned long)m->lParam);
    return 0;
}
SHORT gnome_playtest_key(int vk, SHORT v, int async) {
    if (!s_on) return v;
    if (hotkey(vk) && combo()) v = 0;
    static SHORT last[2][256]; static unsigned char seen[2][256];
    if (vk >= 0 && vk < 256) {
        SHORT keep = (SHORT)(v & 0x8000);   /* the held bit; the toggle/pressed bits are noise */
        if (!seen[async][vk] || last[async][vk] != keep) {
            seen[async][vk] = 1; last[async][vk] = keep;
            if (s_polls) fprintf(s_polls, "%lu %ld %s %u %d\n", now_ms(), s_presents, async ? "async" : "key", vk, keep ? 1 : 0);
        }
    }
    return v;
}

/* ---- per present: timers, render state, motion, test hooks ---- */
static int at_list(const char *list, DWORD sec_ms, DWORD prev_ms) {
    for (const char *e = list; e && *e;) {
        DWORD t = (DWORD)(atof(e) * 1000);
        if (t > prev_ms && t <= sec_ms) return 1;
        e = strchr(e, ','); if (e) e++;
    }
    return 0;
}
void gnome_playtest_present(const uint32_t *rgb, int gpu, unsigned state) {
    if (!s_on) return;
    EnterCriticalSection(&s_lock);
    InterlockedIncrement(&s_presents); s_gpu = gpu;
    static DWORD prev, last_hash, last_flush;
    DWORD t = now_ms();
    if (state != s_state) { if (s_log) fprintf(s_log, "%lu STATE %u -> %u present=%ld\n", t, s_state, state, s_presents); s_state = state; }
    if (t - last_hash >= 1000) { last_hash = t; hashes_write(); }
    if (t - last_flush >= 30000) { last_flush = t; flush_all(); }
    if (!gpu && rgb) {
        if (!s_ring) s_ring = malloc((size_t)MOTION * W * H * 4);
        if (s_ring && GetTickCount() - s_ring_last >= MOTION_EVERY_MS) {
            s_ring_last = GetTickCount();
            memcpy(s_ring + (size_t)s_ring_head * W * H, rgb, (size_t)W * H * 4);
            s_ring_head = (s_ring_head + 1) % MOTION; if (s_ring_count < MOTION) s_ring_count++;
        }
    }
    if (at_list(getenv("GNOME_DIAG_MARK_AT"), t, prev)) do_mark();
    if (at_list(getenv("GNOME_DIAG_NOTE_AT"), t, prev)) do_note(getenv("GNOME_DIAG_NOTE_TEXT") ? getenv("GNOME_DIAG_NOTE_TEXT") : "");
    if (at_list(getenv("GNOME_DIAG_PROMPT_AT"), t, prev)) do_prompt();
    if (s_shot_due) {
        char leaf[64], path[MAX_PATH]; _snprintf(leaf, sizeof leaf, "mark-%u.bmp", s_shot_id); path_of(path, leaf);
        if (gpu) { if (!gpu3d_shot_pending()) { gpu3d_shot(path); s_shot_due = 0; } }
        else { if (rgb) write_bmp(path, rgb, W, H); s_shot_due = 0; }
    }
    if (s_after_left && GetTickCount() >= s_after_next && !gpu3d_shot_pending() && !s_shot_due) {
        char path[MAX_PATH]; _snprintf(path, sizeof path, "%s\\mark-%u-after\\f%02d.bmp", s_dir, s_after_id, s_after_index++);
        gpu3d_shot(path); s_after_left--; s_after_next = GetTickCount() + 200;
    }
    if (s_title_until && GetTickCount() >= s_title_until) { HWND h = game_window(); if (h) SetWindowTextA(h, s_title); s_title_until = 0; }
    prev = t;
    LeaveCriticalSection(&s_lock);
}

static void at_exit(void) {
    if (!s_on) return;
    if (s_log) fprintf(s_log, "%lu EXIT presents=%ld marks=%u\n", now_ms(), s_presents, s_mark_n);
    hashes_write(); flush_all();
}

void gnome_playtest_init(void) {
    const char *dir = getenv("GNOME_DIAG_DIR"), *on = getenv("GNOME_DIAG");
    if (dir && *dir) _snprintf(s_dir, sizeof s_dir, "%s", dir);
    else if (on && atoi(on)) {
        const char *root = getenv("GNOME_USER_DATA"); char base[MAX_PATH];
        if (root && *root) _snprintf(base, sizeof base, "%s", root);
        else { DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base); if (!n || n >= sizeof base) return; strcat_s(base, sizeof base, "\\GNomeStatic"); }
        CreateDirectoryA(base, NULL);
        _snprintf(s_dir, sizeof s_dir, "%s\\Diagnostics", base);
    } else return;
    s_dir[sizeof s_dir - 1] = 0;
    CreateDirectoryA(s_dir, NULL);
    InitializeCriticalSection(&s_lock);
    s_session = (long long)time(NULL); s_t0 = GetTickCount();
    char leaf[64], path[MAX_PATH];
#define OPEN(var, name) _snprintf(leaf, sizeof leaf, name "-%lld.txt", s_session); path_of(path, leaf); var = fopen(path, "w")
    OPEN(s_log, "session"); OPEN(s_inputs, "inputs"); OPEN(s_polls, "polls"); OPEN(s_hashes, "hashes");
#undef OPEN
    if (!s_log) return;
    s_on = 1;
    char exe[MAX_PATH], md5[33]; GetModuleFileNameA(NULL, exe, sizeof exe); exe_md5(exe, md5);
    WIN32_FILE_ATTRIBUTE_DATA fa; SYSTEMTIME st = {0}; unsigned long long size = 0;
    if (GetFileAttributesExA(exe, GetFileExInfoStandard, &fa)) { size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow; FileTimeToSystemTime(&fa.ftLastWriteTime, &st); }
    fprintf(s_log, "G-Nome playtest session %lld\nexe: %s\nsize: %llu  modified: %04u-%02u-%02u %02u:%02u:%02u UTC  md5: %s\n",
            s_session, exe, size, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, md5);
    char *env = GetEnvironmentStringsA();
    for (char *e = env; e && *e; e += strlen(e) + 1) if (!_strnicmp(e, "GNOME_", 6) || !_strnicmp(e, "PCRECOMP_", 9)) fprintf(s_log, "setting: %s\n", e);
    if (env) FreeEnvironmentStringsA(env);
    fprintf(s_log, "keys: Ctrl+Shift+B mark, Ctrl+Shift+N note, Ctrl+Shift+M copy for agent\n");
    fprintf(s_inputs, "# ms present message wparam lparam (hex): every key/mouse message the game's window received\n");
    fprintf(s_polls, "# ms present api vk held: every change in what the game's key polls returned\n");
    fprintf(s_hashes, "# ms present render_state fnv32(all) then fnv32 per writable guest section\n");
    flush_all();
    atexit(at_exit);
    fprintf(stderr, "[playtest] recording to %s (session %lld)\n", s_dir, s_session);
}
