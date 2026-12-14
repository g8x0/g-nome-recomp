/* Online play through G-Nome's relay (relay/src/index.js), for players behind routers that can't
   take incoming connections (Starlink and other carrier-grade NAT, phone internet) and with no port
   forwarding or VPN software.

   The game's DirectPlay (dplay32) is untouched: a joiner asks "looking for games" on UDP and then
   holds one TCP connection to the host, which relays everything. Here both of those go over one
   WebSocket per PC to the relay instead:
   - Joining (GNOME_ONLINE=join:CODE): this bridge listens on a free loopback port P (TCP and UDP)
     and points the game's search there (PCRECOMP_DPLAY_HOST=127.0.0.1, PCRECOMP_DPLAY_PORT=P).
     Its question and its connection go to the relay; the host's answer comes back with its port
     changed to P, so the game connects to this bridge.
   - Hosting (GNOME_ONLINE=host:CODE): for each joiner the relay names, this bridge asks the host
     game's own UDP port on 127.0.0.1 and opens one TCP connection to it, and passes bytes both ways.
   GNOME_ONLINE_RELAY is the relay's base address (wss://... or ws://... for local tests).
   Frames: joiner <-> relay [type][payload], host <-> relay [type][peer][payload].

   Public game list (GNOME_LIST=1, hosting only): while this copy hosts a network game (its lobby or
   the match), the bridge sends the relay a TEXT frame with what gamelist.c reads from the game
   (name, map, mode, players, version, password; never an address) when it changes, at most every
   6 s, and at least every 30 s so the relay's 90 s expiry keeps it. Back in the menus it sends
   {"t":"unlist"}. The relay answers {"t":"listed","id":...} (logged). */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

enum { F_OPEN = 1, F_DATA = 2, F_CLOSE = 3, F_QUERY = 4, F_ANSWER = 5, F_PING = 6, PEERS = 16, CHUNK = 16384 };

static int hosting;
static char code[16], relay[256];
static int game_port;                      /* host: the game's DirectPlay port; join: this bridge's port P */
static HINTERNET g_session, g_ws;          /* g_ws is set while connected */
static CRITICAL_SECTION lock, send_lock;
static SOCKET peer_sock[PEERS];            /* host: one game connection per joiner; join: [0] is the game's */
static SOCKET join_udp = INVALID_SOCKET;
static struct sockaddr_in join_asker; static int join_asked;
static volatile LONG sent_frames, got_frames;   /* the relay's free plan counts messages: logged each minute */

#define LOG(...) do { fprintf(stderr, "[online] " __VA_ARGS__); fflush(stderr); } while (0)

/* ---- WebSocket (WinHTTP) ---- */

static void ws_send(int type, int peer, const void *data, DWORD n) {
    static uint8_t frame[CHUNK + 2];
    if (n > CHUNK) return;
    EnterCriticalSection(&send_lock);
    HINTERNET ws = g_ws;
    if (ws) {
        DWORD k = 0;
        frame[k++] = (uint8_t)type;
        if (peer >= 0) frame[k++] = (uint8_t)peer;
        if (n) memcpy(frame + k, data, n);
        if (WinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, frame, k + n) == NO_ERROR) InterlockedIncrement(&sent_frames);
    }
    LeaveCriticalSection(&send_lock);
}

static void ws_send_text(const char *text) {
    EnterCriticalSection(&send_lock);
    if (g_ws && WinHttpWebSocketSend(g_ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)text, (DWORD)strlen(text)) == NO_ERROR) InterlockedIncrement(&sent_frames);
    LeaveCriticalSection(&send_lock);
}

/* Opens relay + "/room/CODE/<role>". Returns the WebSocket, or NULL with *status the HTTP answer (0: no connection). */
static HINTERNET ws_open(const char *role, DWORD *status) {
    *status = 0;
    int secure = !_strnicmp(relay, "wss://", 6) || !_strnicmp(relay, "https://", 8);
    const char *rest = strstr(relay, "://"); rest = rest ? rest + 3 : relay;
    char host[200]; int port = secure ? 443 : 80; size_t h = strcspn(rest, ":/");
    if (h >= sizeof host) return NULL;
    memcpy(host, rest, h); host[h] = 0;
    if (rest[h] == ':') port = atoi(rest + h + 1);
    const char *base = strchr(rest + h, '/');
    char path[300]; _snprintf(path, sizeof path, "%s/room/%s/%s", base && base[1] ? base : "", code, role); path[sizeof path - 1] = 0;
    if (path[0] == '/' && path[1] == '/') memmove(path, path + 1, strlen(path));
    wchar_t whost[200], wpath[300];
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 200); MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 300);
    HINTERNET c = WinHttpConnect(g_session, whost, (INTERNET_PORT)port, 0), r = NULL, ws = NULL;
    if (c) r = WinHttpOpenRequest(c, L"GET", wpath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    if (r && WinHttpSetOption(r, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0) &&
        WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD size = sizeof *status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, status, &size, WINHTTP_NO_HEADER_INDEX);
        if (*status == 101) ws = WinHttpWebSocketCompleteUpgrade(r, 0);
    }
    if (r) WinHttpCloseHandle(r);
    if (!ws && c) WinHttpCloseHandle(c);   /* on success the connection handle lives as long as the session; closed with it */
    return ws;
}

/* One whole message into buf. 1: binary, 2: text, -1: the connection ended. */
static int ws_recv(HINTERNET ws, uint8_t *buf, DWORD cap, DWORD *len) {
    DWORD got = 0;
    for (;;) {
        DWORD n = 0; WINHTTP_WEB_SOCKET_BUFFER_TYPE t;
        if (got >= cap || WinHttpWebSocketReceive(ws, buf + got, cap - got, &n, &t) != NO_ERROR) return -1;
        got += n;
        switch (t) {
        case WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE: *len = got; return 1;
        case WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE: *len = got; return 2;
        case WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE: case WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE: break;
        default: return -1;   /* close */
        }
    }
}

static const char *why(const char *role, DWORD status) {
    if (status == 0) return "could not reach the relay (no internet, or blocked by a firewall or proxy)";
    if (status == 404) return hosting ? "the relay does not know this address" : "no game is hosted with that code yet";
    if (status == 409) return "that code is already hosting a game";
    if (status == 403) return "that game is full";
    (void)role; return "the relay refused";
}

/* ---- loopback sockets ---- */

static SOCKET loopback_tcp(int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a = { AF_INET, htons((u_short)port) }; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { closesocket(s); return INVALID_SOCKET; }
    BOOL yes = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&yes, sizeof yes);
    return s;
}

static void drop_peer(int peer, int tell) {
    EnterCriticalSection(&lock);
    SOCKET s = peer_sock[peer]; peer_sock[peer] = INVALID_SOCKET;
    LeaveCriticalSection(&lock);
    if (s != INVALID_SOCKET) { closesocket(s); if (tell) ws_send(F_CLOSE, hosting ? peer : -1, NULL, 0); }
}

/* Game -> relay for one connection, until either side closes it. */
static DWORD WINAPI pipe_up(LPVOID arg) {
    int peer = (int)(intptr_t)arg;
    SOCKET s = peer_sock[peer];
    static __declspec(thread) uint8_t buf[CHUNK];
    for (;;) {
        int n = recv(s, (char *)buf, sizeof buf, 0);
        if (n <= 0) break;
        ws_send(F_DATA, hosting ? peer : -1, buf, (DWORD)n);
    }
    EnterCriticalSection(&lock); int mine = peer_sock[peer] == s; LeaveCriticalSection(&lock);
    if (mine) drop_peer(peer, 1);
    return 0;
}

static void to_game(int peer, const uint8_t *p, DWORD n) {
    EnterCriticalSection(&lock); SOCKET s = peer_sock[peer]; LeaveCriticalSection(&lock);
    for (DWORD sent = 0; s != INVALID_SOCKET && sent < n; ) { int r = send(s, (const char *)p + sent, (int)(n - sent), 0); if (r <= 0) { drop_peer(peer, 1); break; } sent += (DWORD)r; }
}

/* ---- hosting ---- */

typedef struct { int peer; DWORD n; uint8_t q[64]; } Ask;
static DWORD WINAPI host_query(LPVOID arg) {   /* ask the host game's own UDP port, pass its answer back */
    Ask *a = arg; uint8_t answer[2048]; int n = -1;
    SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in to = { AF_INET, htons((u_short)game_port) }; to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (sendto(u, (const char *)a->q, (int)a->n, 0, (struct sockaddr *)&to, sizeof to) > 0) {
        fd_set rd; FD_ZERO(&rd); FD_SET(u, &rd); struct timeval tv = { 0, 500000 };
        if (select(0, &rd, NULL, NULL, &tv) > 0) n = recv(u, (char *)answer, sizeof answer, 0);
    }
    closesocket(u);
    if (n > 0) ws_send(F_ANSWER, a->peer, answer, (DWORD)n);
    free(a);
    return 0;
}

static void host_frame(const uint8_t *f, DWORD n) {
    if (n < 2 || f[1] == 0 || f[1] >= PEERS) return;
    int peer = f[1];
    switch (f[0]) {
    case F_OPEN: {
        drop_peer(peer, 0);
        SOCKET s = loopback_tcp(game_port);
        if (s == INVALID_SOCKET) { LOG("player %d arrived, but this game is not hosting yet (Network > Host > Internet TCP/IP)\n", peer); ws_send(F_CLOSE, peer, NULL, 0); break; }
        EnterCriticalSection(&lock); peer_sock[peer] = s; LeaveCriticalSection(&lock);
        LOG("player %d joined over the internet\n", peer);
        CloseHandle(CreateThread(NULL, 0, pipe_up, (LPVOID)(intptr_t)peer, 0, NULL));
        break; }
    case F_DATA: to_game(peer, f + 2, n - 2); break;
    case F_CLOSE: if (peer_sock[peer] != INVALID_SOCKET) LOG("player %d left\n", peer); drop_peer(peer, 0); break;
    case F_QUERY: {
        static DWORD said[PEERS];
        if (!said[peer] || GetTickCount() - said[peer] > 60000) { said[peer] = GetTickCount(); LOG("player %d is looking for games\n", peer); }
        if (n - 2 > sizeof ((Ask *)0)->q) break;
        Ask *a = malloc(sizeof *a); if (!a) break;
        a->peer = peer; a->n = n - 2; memcpy(a->q, f + 2, n - 2);
        CloseHandle(CreateThread(NULL, 0, host_query, a, 0, NULL));
        break; }
    }
}

/* ---- joining ---- */

static DWORD WINAPI join_listen(LPVOID arg) {   /* the game's TCP connection to "the host" */
    SOCKET ls = (SOCKET)(uintptr_t)arg;
    for (;;) {
        SOCKET s = accept(ls, NULL, NULL);
        if (s == INVALID_SOCKET) return 0;
        BOOL yes = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&yes, sizeof yes);
        drop_peer(0, 0);
        if (!g_ws) { LOG("the game tried to join, but the relay is not connected\n"); closesocket(s); continue; }
        EnterCriticalSection(&lock); peer_sock[0] = s; LeaveCriticalSection(&lock);
        ws_send(F_OPEN, -1, NULL, 0);
        CloseHandle(CreateThread(NULL, 0, pipe_up, (LPVOID)0, 0, NULL));
    }
}

static DWORD WINAPI join_ask(LPVOID unused) {   /* the game's "looking for games" questions */
    (void)unused; uint8_t q[512];
    for (;;) {
        struct sockaddr_in from; int fl = sizeof from;
        int n = recvfrom(join_udp, (char *)q, sizeof q, 0, (struct sockaddr *)&from, &fl);
        if (n < 0 && WSAGetLastError() != WSAECONNRESET && WSAGetLastError() != WSAEMSGSIZE) return 0;
        if (n <= 0) continue;
        EnterCriticalSection(&lock); join_asker = from; join_asked = 1; LeaveCriticalSection(&lock);
        ws_send(F_QUERY, -1, q, (DWORD)n);
    }
}

static void join_frame(const uint8_t *f, DWORD n) {
    switch (f[0]) {
    case F_DATA: to_game(0, f + 1, n - 1); break;
    case F_CLOSE: drop_peer(0, 0); break;
    case F_ANSWER: {
        static uint8_t a[2048]; static int said;
        if (n - 1 < 4 || n - 1 > sizeof a) break;
        memcpy(a, f + 1, n - 1);
        DWORD p = (DWORD)game_port; memcpy(a + (n - 1) - 4, &p, 4);   /* dplay32's answer ends with the port to connect to: this bridge */
        EnterCriticalSection(&lock); struct sockaddr_in to = join_asker; int ok = join_asked; LeaveCriticalSection(&lock);
        if (ok) sendto(join_udp, (const char *)a, (int)(n - 1), 0, (struct sockaddr *)&to, sizeof to);
        if (!said) { said = 1; LOG("found the host's game\n"); }
        break; }
    }
}

/* ---- the public game list (hosting with GNOME_LIST=1) ---- */

int gnome_gamelist_json(char *out, size_t size);   /* gamelist.c */
static volatile LONG list_reset;                      /* set on each new relay connection: send the listing again */

static DWORD WINAPI lister(LPVOID unused) {
    (void)unused;
    static char sent[1024], now[1024];
    DWORD at = 0; int listed = 0;
    for (;; Sleep(1000)) {
        if (InterlockedExchange(&list_reset, 0)) { sent[0] = 0; listed = 0; }
        if (!g_ws) continue;
        DWORD t = GetTickCount();
        if (gnome_gamelist_json(now, sizeof now)) {
            if ((strcmp(now, sent) && t - at >= 6000) || t - at >= 30000 || !listed) {
                ws_send_text(now); strcpy(sent, now); at = t; listed = 1;
            }
        } else if (listed) {
            ws_send_text("{\"t\":\"unlist\"}"); sent[0] = 0; listed = 0;
            LOG("taken off the public game list\n");
        }
    }
}

static void relay_text(const char *t) {
    static char last[32];
    const char *id = strstr(t, "\"listed\"") ? strstr(t, "\"id\":\"") : NULL;
    if (id) {
        char v[32]; int k = 0;
        for (id += 6; *id && *id != '"' && k < 31; id++) v[k++] = *id;
        v[k] = 0;
        if (strcmp(v, last)) { strcpy(last, v); LOG("listed on the public game list (%s)\n", v); }
    } else if (strstr(t, "\"list-error\"")) LOG("the public game list refused this game: %.200s\n", t);
}

/* ---- the relay connection, kept up for the whole run ---- */

static DWORD WINAPI keepalive(LPVOID unused) {   /* the relay drops connections that say nothing for a while */
    (void)unused;
    for (int tick = 1;; tick++) {
        Sleep(20000); ws_send(F_PING, hosting ? 0 : -1, NULL, 0);
        if (tick % 3 == 0) { LONG s = InterlockedExchange(&sent_frames, 0), g = InterlockedExchange(&got_frames, 0); if (s > 3 || g) LOG("last minute: %ld messages sent, %ld received\n", s, g); }
    }
}

static DWORD WINAPI relay_loop(LPVOID unused) {
    (void)unused;
    static uint8_t buf[CHUNK + 64];
    DWORD last_status = 1; int connected_once = 0;
    for (;;) {
        DWORD status;
        HINTERNET ws = ws_open(hosting ? "host" : "join", &status);
        if (!ws) {
            if (status != last_status) LOG("%s %s: %s (status %lu); trying again every few seconds\n", hosting ? "hosting" : "joining", code, why(hosting ? "host" : "join", status), status);
            last_status = status; Sleep(status == 404 && !hosting ? 2000 : 4000); continue;
        }
        last_status = 1;
        EnterCriticalSection(&send_lock); g_ws = ws; LeaveCriticalSection(&send_lock);
        InterlockedExchange(&list_reset, 1);
        if (hosting) LOG("%s online game %s: players join with that code\n", connected_once ? "reconnected the" : "hosting the", code);
        else LOG("%s the relay for game %s\n", connected_once ? "reconnected to" : "connected to", code);
        connected_once = 1;
        for (;;) {
            DWORD n; int r = ws_recv(ws, buf, sizeof buf, &n);
            if (r < 0) break;
            if (r == 2) { if (hosting && n < sizeof buf) { buf[n] = 0; relay_text((const char *)buf); } continue; }
            if (r == 0 || n == 0) continue;
            InterlockedIncrement(&got_frames);
            if (hosting) host_frame(buf, n); else join_frame(buf, n);
        }
        EnterCriticalSection(&send_lock); g_ws = NULL; LeaveCriticalSection(&send_lock);
        USHORT cs = 0; BYTE reason[128]; DWORD rl = 0;
        WinHttpWebSocketQueryCloseStatus(ws, &cs, reason, sizeof reason - 1, &rl); reason[rl] = 0;
        LOG("the relay connection ended%s%s%s\n", rl ? " (" : "", rl ? (char *)reason : "", rl ? ")" : "");
        WinHttpCloseHandle(ws);
        for (int i = 0; i < PEERS; i++) drop_peer(i, 0);
        Sleep(2000);
    }
}

void gnome_online_init(void) {
    const char *mode = getenv("GNOME_ONLINE"), *base = getenv("GNOME_ONLINE_RELAY");
    if (!mode || !*mode || !base || !*base) return;
    if (!_strnicmp(mode, "host:", 5)) hosting = 1; else if (_strnicmp(mode, "join:", 5)) return;
    int k = 0;
    for (const char *p = mode + 5; *p && k < (int)sizeof code - 1; p++) if (*p != '-' && *p != ' ') code[k++] = (char)toupper((unsigned char)*p);
    code[k] = 0;
    if (k < 6) { LOG("the game code \"%s\" is too short\n", mode + 5); return; }
    lstrcpynA(relay, base, sizeof relay);
    while (*relay && relay[strlen(relay) - 1] == '/') relay[strlen(relay) - 1] = 0;
    WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
    InitializeCriticalSection(&lock); InitializeCriticalSection(&send_lock);
    for (int i = 0; i < PEERS; i++) peer_sock[i] = INVALID_SOCKET;
    g_session = WinHttpOpen(L"G-Nome", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!g_session) g_session = WinHttpOpen(L"G-Nome", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!g_session) { LOG("WinHTTP is not available\n"); return; }
    if (hosting) {
        const char *p = getenv("PCRECOMP_DPLAY_PORT"); game_port = p && atoi(p) > 0 ? atoi(p) : 47700;
    } else {
        /* A loopback port for both TCP and UDP, then point the game's search at it. */
        SOCKET ls = INVALID_SOCKET;
        for (int tries = 0; tries < 20 && join_udp == INVALID_SOCKET; tries++) {
            ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            struct sockaddr_in a = { AF_INET, 0 }; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int al = sizeof a;
            if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 4) || getsockname(ls, (struct sockaddr *)&a, &al)) { closesocket(ls); ls = INVALID_SOCKET; continue; }
            SOCKET u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (bind(u, (struct sockaddr *)&a, sizeof a)) { closesocket(u); closesocket(ls); ls = INVALID_SOCKET; continue; }
            join_udp = u; game_port = ntohs(a.sin_port);
        }
        if (join_udp == INVALID_SOCKET) { LOG("could not open a local port for joining\n"); return; }
        char port[16]; _snprintf(port, sizeof port, "%d", game_port);
        _putenv_s("PCRECOMP_DPLAY_HOST", "127.0.0.1"); _putenv_s("PCRECOMP_DPLAY_PORT", port);
        CloseHandle(CreateThread(NULL, 0, join_listen, (LPVOID)(uintptr_t)ls, 0, NULL));
        CloseHandle(CreateThread(NULL, 0, join_ask, NULL, 0, NULL));
        LOG("joining online game %s: in the game choose Network > Join > Internet TCP/IP\n", code);
    }
    CloseHandle(CreateThread(NULL, 0, relay_loop, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, keepalive, NULL, 0, NULL));
    const char *list = getenv("GNOME_LIST");
    if (hosting && list && *list == '1') { CloseHandle(CreateThread(NULL, 0, lister, NULL, 0, NULL)); LOG("this game goes on the public game list while it hosts\n"); }
}
