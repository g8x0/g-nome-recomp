/* Opens the multiplayer port on the player's router while they host (GNOME_UPNP=1),
   through Windows' own UPnP NAT client (NATUPnP.dll, no extra download), and closes it at exit.
   GNOME_UPNP=check only asks whether a router answers and changes nothing.
   It runs on its own thread: a router that does not answer can take seconds. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <ole2.h>
#include <natupnp.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static const CLSID gn_clsid_upnpnat = {0xAE1E00AA, 0x3FD5, 0x403C, {0x8A, 0x27, 0x2B, 0xBD, 0xC3, 0x0C, 0xD0, 0xE1}};
static const IID gn_iid_upnpnat = {0xB171C812, 0xCC76, 0x485A, {0x94, 0xD8, 0xB6, 0xB3, 0xA2, 0x79, 0x4E, 0x99}};

static volatile LONG gn_upnp_started;
static long gn_upnp_port;
static int gn_upnp_mapped;

/* The address of the interface Windows routes toward the internet. connect() on UDP sends nothing. */
static int gn_local_address(wchar_t* out, size_t n) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = {0}, me = {0};
    int len = sizeof me, ok = 0;
    if (s == INVALID_SOCKET) return 0;
    a.sin_family = AF_INET, a.sin_port = htons(53);
    inet_pton(AF_INET, "192.0.2.1", &a.sin_addr);   /* TEST-NET-1: only used to pick the route */
    if (!connect(s, (struct sockaddr*)&a, sizeof a) && !getsockname(s, (struct sockaddr*)&me, &len) && me.sin_addr.s_addr) {
        char text[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &me.sin_addr, text, sizeof text);
        swprintf(out, n, L"%hs", text);
        ok = 1;
    }
    closesocket(s);
    return ok;
}

static IStaticPortMappingCollection* gn_mappings(IUPnPNAT** nat) {
    IStaticPortMappingCollection* list = NULL;
    *nat = NULL;
    if (FAILED(CoCreateInstance(&gn_clsid_upnpnat, NULL, CLSCTX_INPROC_SERVER, &gn_iid_upnpnat, (void**)nat)) || !*nat) return NULL;
    if (FAILED((*nat)->lpVtbl->get_StaticPortMappingCollection(*nat, &list))) list = NULL;
    return list;
}

static void gn_upnp_close(void) {
    if (!gn_upnp_mapped) return;
    gn_upnp_mapped = 0;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return;
    IUPnPNAT* nat;
    IStaticPortMappingCollection* list = gn_mappings(&nat);
    if (list) {
        BSTR tcp = SysAllocString(L"TCP"), udp = SysAllocString(L"UDP");
        list->lpVtbl->Remove(list, gn_upnp_port, tcp);
        list->lpVtbl->Remove(list, gn_upnp_port, udp);
        SysFreeString(tcp), SysFreeString(udp);
        list->lpVtbl->Release(list);
        fprintf(stderr, "[upnp] closed port %ld\n", gn_upnp_port);
    }
    if (nat) nat->lpVtbl->Release(nat);
    CoUninitialize();
}

static DWORD WINAPI gn_upnp_thread(void* unused) {
    (void)unused;
    const char* mode = getenv("GNOME_UPNP");
    int check = mode && !strcmp(mode, "check");
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 0;
    wchar_t here[64];
    IUPnPNAT* nat;
    IStaticPortMappingCollection* list = gn_mappings(&nat);
    for (int tries = 1; !list && tries < 4; tries++) {   /* the first answer can come before the router search finishes */
        if (nat) nat->lpVtbl->Release(nat);
        Sleep(2000);
        list = gn_mappings(&nat);
    }
    if (!list) fprintf(stderr, "[upnp] no router answered (UPnP is off or not supported); players outside this network need a VPN such as Tailscale or ZeroTier\n");
    else if (check) fprintf(stderr, "[upnp] a router answers; GNOME_UPNP=1 would forward port %ld\n", gn_upnp_port);
    else if (!gn_local_address(here, 64)) fprintf(stderr, "[upnp] cannot tell this PC's network address\n");
    else {
        BSTR tcp = SysAllocString(L"TCP"), udp = SysAllocString(L"UDP"), client = SysAllocString(here), name = SysAllocString(L"G-Nome multiplayer");
        IStaticPortMapping* m = NULL;
        HRESULT a = list->lpVtbl->Add(list, gn_upnp_port, tcp, gn_upnp_port, client, VARIANT_TRUE, name, &m);
        if (m) m->lpVtbl->Release(m), m = NULL;
        HRESULT b = list->lpVtbl->Add(list, gn_upnp_port, udp, gn_upnp_port, client, VARIANT_TRUE, name, &m);
        if (m) m->lpVtbl->Release(m);
        gn_upnp_mapped = SUCCEEDED(a) || SUCCEEDED(b);
        fprintf(stderr, "[upnp] forward port %ld to %ls: TCP %s, UDP %s\n", gn_upnp_port, here, SUCCEEDED(a) ? "ok" : "refused", SUCCEEDED(b) ? "ok" : "refused");
        if (gn_upnp_mapped) atexit(gn_upnp_close);
        SysFreeString(tcp), SysFreeString(udp), SysFreeString(client), SysFreeString(name);
    }
    if (list) list->lpVtbl->Release(list);
    if (nat) nat->lpVtbl->Release(nat);
    CoUninitialize();
    return 0;
}

/* Called when this copy creates a multiplayer session. Once per run. */
void gnome_upnp_hosting(void) {
    const char* mode = getenv("GNOME_UPNP");
    const char* port = getenv("PCRECOMP_DPLAY_PORT");
    if (!mode || !*mode || !strcmp(mode, "0")) return;
    if (InterlockedExchange(&gn_upnp_started, 1)) return;
    gn_upnp_port = port && atoi(port) > 0 ? atoi(port) : 47700;
    HANDLE t = CreateThread(NULL, 0, gn_upnp_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
