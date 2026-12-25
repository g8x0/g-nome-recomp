/* What a hosted network game looks like on the relay's public game list (online.c sends it).

   Read twice a second on the game thread (from timertrace's tick), never written to:
   - render state MEM16(0x1013CF40): 1 while a mission plays (3 and 5 come and go inside one).
   - G2430: 1 on a network host, 2 on a joiner (set by the lobby, 7611); G2240 players in the
     score table 7929 (DPEnumPlayers in the lobby, 7715/7745).
   - The setup the host sends in message 1008 (scripts 7746/7747, copied on joiners by 7745):
     G1982 1 = deathmatch, 0 = co-op (script 7547 switches it and its map lists); G1983 team play;
     G2185 the map's row in the setup screen's lists: G2186 holds the map names (script 7552 fills
     the list rows with run_list_item G2186 item n -> string 16), G2188 the descriptions. The name is
     fetched the same way (string 16 kept and put back) whenever the row or list changes while the
     setup screen is loaded (its description text 7594 exists), and kept for the match.
     G984 == 9432 is King of the Hill (killfeed.c).
   gnome_gamelist_json() builds the listing only while this copy hosts (lobby or match):
   {"t":"list", name, map, mode, state, players, max 8, version, password}. GNOME_LIST_NAME,
   GNOME_LIST_PASSWORD and GNOME_VERSION come from the launcher. Never an address.
   Off unless GNOME_LIST=1 (the launcher's "List my game publicly"). GNOME_TRACE_GAMELIST=1 logs
   the raw values above whenever they change. */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"

#define RT() MEM32(0x10054788u)
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
#define FP_OFF 0x35CFu
#define RET_OFF 0x3E1Fu

enum { W_MENUS, W_LOBBY, W_MATCH };

typedef struct { int where, host, team, coop, koth, players; char map[48]; } game_t;

static CRITICAL_SECTION lock;
static volatile LONG ready;
static int trace;
static game_t now;

void sub_1001F1F7(void);    /* ExecStmt(stmt, int *advance) */
void sub_100227EE(void);    /* string id -> pointer (string variables are 1-based, 256 bytes) */
/* run_list_item G2186 item G2185 (-> string 16): script 7540 +0x04D8 with list G2188 -> G2186 */
static const uint8_t st_mapname[] = {0xd9,0x00, 0x8a,0x08,0x00,0x00, 0x00,0x00,0x00,0x00, 0x89,0x08,0x00,0x00, 0x00,0x00, 0x01,0x00};

typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, cur, fp, ret; } saved_t;
static void save(saved_t *s) { s->eax = g_eax; s->ecx = g_ecx; s->edx = g_edx; s->ebx = g_ebx; s->esp = g_esp; s->ebp = g_ebp; s->esi = g_esi; s->edi = g_edi; s->cur = g_cur_func; s->fp = MEM32(RT() + FP_OFF); s->ret = MEM32(RT() + RET_OFF); }
static void restore(const saved_t *s) { MEM32(RT() + FP_OFF) = s->fp; MEM32(RT() + RET_OFF) = s->ret; g_eax = s->eax; g_ecx = s->ecx; g_edx = s->edx; g_ebx = s->ebx; g_esp = s->esp; g_ebp = s->ebp; g_esi = s->esi; g_edi = s->edi; g_cur_func = s->cur; }

static uint32_t string_ptr(uint32_t id, uint32_t top) {
    g_esp = top - 0x200u; g_esp -= 4; MEM32(g_esp) = id; g_esp -= 4; MEM32(g_esp) = 0;
    sub_100227EE();
    return g_eax;
}
static void run(const uint8_t *st, size_t len, uint32_t top) {   /* as killfeed.c: copied below the guest stack, ExecStmt */
    uint32_t at = (top - 0x100u - (uint32_t)len) & ~3u, adv = at - 8u;
    for (size_t i = 0; i < len; i++) MEM8(at + i) = st[i];
    g_esp = adv - 16u;
    g_esp -= 4; MEM32(g_esp) = adv; g_esp -= 4; MEM32(g_esp) = at; g_esp -= 4; MEM32(g_esp) = 0;
    sub_1001F1F7();
}
static int map_name(char *out, size_t size) {
    saved_t s; save(&s);
    uint32_t p = string_ptr(16, s.esp), n = 0;
    uint8_t keep[256];
    if (p) {
        for (int i = 0; i < 256; i++) keep[i] = MEM8(p + i);
        run(st_mapname, sizeof st_mapname, s.esp);
        for (; n + 1 < size && MEM8(p + n) >= 0x20; n++) out[n] = (char)MEM8(p + n);
        for (int i = 0; i < 256; i++) MEM8(p + i) = keep[i];
    }
    out[n] = 0;
    restore(&s);
    return n > 0;
}

static uint32_t text_object(uint32_t id) {                         /* see gnome_texttrace_tick in timertrace.c */
    uint32_t table = MEM32(RT() + 0x3167u + 4u * (id / 0x1528u));
    return table ? MEM32(table + 12u * (id % 0x1528u) + 8u) : 0;
}

void gnome_gamelist_tick(void) {
    static int on = -1; static DWORD last; static game_t was; static uint32_t raw_was[8], row_was = 0xFFFFFFFFu, list_was;
    if (on < 0) {
        const char *l = getenv("GNOME_LIST"), *t = getenv("GNOME_TRACE_GAMELIST");
        trace = t && *t == '1'; on = (l && *l == '1') || trace;
    }
    if (!on || !RT()) return;
    DWORD t = GetTickCount();
    if (t - last < 500) return;
    last = t;
    if (!ready) { InitializeCriticalSection(&lock); InterlockedExchange(&ready, 1); }
    game_t p = was;
    int16_t state = (int16_t)MEM16(0x1013CF40u);
    int role = (int)G(2430);
    if (text_object(7594) && (int32_t)G(2185) >= 0 && G(2186) && (G(2185) != row_was || G(2186) != list_was)) {   /* the setup screen is loaded */
        char m[48];
        if (map_name(m, sizeof m)) strcpy(p.map, m);
        row_was = G(2185); list_was = G(2186);
        if (trace) { fprintf(stderr, "[gamelist] map row %d of list %u: \"%s\"\n", (int)row_was, list_was, p.map); fflush(stderr); }
    }
    int playing = state == 1 || ((state == 3 || state == 5) && was.where == W_MATCH);
    p.where = role == 1 || role == 2 ? (playing ? W_MATCH : W_LOBBY) : W_MENUS;
    p.host = role == 1;
    p.team = G(1983) != 0; p.coop = G(1982) == 0;
    p.koth = p.where == W_MATCH && G(984) == 9432u;
    p.players = (int)G(2240);
    uint32_t raw[8] = { (uint32_t)state, (uint32_t)role, G(2240), G(1982), G(1983), G(2185), G(2186), G(984) };
    if (trace && memcmp(raw, raw_was, sizeof raw)) {
        fprintf(stderr, "[gamelist] state %d role %d players %u deathmatch %u team %u map row %d list %u (\"%s\") G984 %u\n",
                (int)raw[0], role, raw[2], raw[3], raw[4], (int)raw[5], raw[6], p.map, raw[7]);
        fflush(stderr);
        memcpy(raw_was, raw, sizeof raw);
    }
    EnterCriticalSection(&lock); now = p; LeaveCriticalSection(&lock);
    was = p;
}

/* JSON string body: the game's text is the ANSI code page, the launcher's comes as UTF-8 (env_utf8) */
static void json_str(char *out, size_t size, const char *s, int ansi) {
    wchar_t w[128]; char u[400];
    if (ansi) { MultiByteToWideChar(CP_ACP, 0, s, -1, w, 128); w[127] = 0; WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, NULL, NULL); u[sizeof u - 1] = 0; s = u; }
    size_t k = 0;
    for (; *s && k + 7 < size; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[k++] = '\\'; out[k++] = (char)c; }
        else if (c < 0x20) k += (size_t)_snprintf(out + k, size - k, "\\u%04x", c);
        else out[k++] = (char)c;
    }
    out[k] = 0;
}

static const char *env_or(const char *name, const char *fallback) { const char *v = getenv(name); return v && *v ? v : fallback; }
/* A text the player typed in the launcher, as UTF-8 (getenv answers in the ANSI code page, which a text frame may
   not hold and which has no place for other alphabets). The relay reads at most 64 characters. */
static const char *env_utf8(const wchar_t *name, const char *fallback, char *out, int size) {
    wchar_t w[512]; DWORD n = GetEnvironmentVariableW(name, w, 512);
    if (!n || n >= 512) return fallback;
    w[64] = 0;
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, size, NULL, NULL) ? out : fallback;
}

/* online.c (any thread): the host's listing, or 0 when this copy isn't hosting a network game right now */
int gnome_gamelist_json(char *out, size_t size) {
    game_t p;
    if (!ready) return 0;
    EnterCriticalSection(&lock); p = now; LeaveCriticalSection(&lock);
    if (!p.host || p.where == W_MENUS) return 0;
    char name[200], map[200], pw[200], ver[64], text[200];
    json_str(name, sizeof name, env_utf8(L"GNOME_LIST_NAME", "G-Nome game", text, sizeof text), 0);
    json_str(map, sizeof map, p.map, 1);
    json_str(pw, sizeof pw, env_utf8(L"GNOME_LIST_PASSWORD", "", text, sizeof text), 0);
    json_str(ver, sizeof ver, env_or("GNOME_VERSION", "0"), 0);
    _snprintf(out, size, "{\"t\":\"list\",\"name\":\"%s\",\"map\":\"%s\",\"mode\":\"%s\",\"state\":\"%s\",\"players\":%d,\"max\":8,\"version\":\"%s\",\"password\":\"%s\"}",
              name, map, p.koth ? "koth" : p.coop ? "coop" : p.team ? "team" : "deathmatch",
              p.where == W_MATCH ? "playing" : "lobby", p.players > 0 ? p.players : 1, ver, pw);
    out[size - 1] = 0;
    return 1;
}
