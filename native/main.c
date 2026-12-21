#include "env.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include "native32.h"
#include "dplay32.h"
#include "recomp_trace.h"
#include "present/present.h"
#include "modules.h"

static int all_native;
int gnome_profile_init(void);
void gnome_log_init(const char *evidence);
void gnome_probe_input_init(void);
void gnome_window_init(void);
void gnome_audio_init(const char *directory);
int gnome_audio_self_test(void);
void gnome_audio_shutdown(void);
void gnome_audio_set_gain(int percent);
static const char *native_module;
void sub_1001C130(void);
void gnome_capture_scene(void);
int gnome_graphics_flush(void);
/* GNOME_TRACE_PACING=1: once a second, how the game thread spent it: presents,
   RtService calls, our idle Sleep(1)s, and the thread's CPU time. Tells a
   frame cap in the game (CPU low, many sleeps) from a slow host (CPU ~1000). */
static void pacing(int presented,int slept){
    static int on=-1;static DWORD last;static unsigned n,p,z;static ULONGLONG cpu0;
    if(on<0)on=getenv("GNOME_TRACE_PACING")&&atoi(getenv("GNOME_TRACE_PACING"));if(!on)return;
    n++;p+=presented;z+=slept;DWORD now=GetTickCount();if(!last){last=now;return;}if(now-last<1000)return;
    FILETIME c,e,k,u;GetThreadTimes(GetCurrentThread(),&c,&e,&k,&u);ULONGLONG cpu=(((ULONGLONG)k.dwHighDateTime<<32|k.dwLowDateTime)+((ULONGLONG)u.dwHighDateTime<<32|u.dwLowDateTime))/10000;
    fprintf(stderr,"[pacing] ms=%lu presents=%u services=%u sleeps=%u cpu_ms=%llu state=%u\n",now-last,p,n,z,cpu-cpu0,MEM16(0x1013CF40));
    {uint32_t v=MEM32(0x1013CFB0);if(v)fprintf(stderr,"[pacing] view=%08X type=%u period=%u game_fps=%u\n",v,MEM32(v+0xEC),MEM32(v+0xF4),MEM32(0x1013A7D8));}
    cpu0=cpu;last=now;n=p=z=0;
}
/* GNOME_FRAME_MS=n (experiment): the game draws a mission frame only when its main view object's periodic
   tick comes due (RENDER.R32 0x1012999B: period +0xF4, measured 30 ms = its 30 fps). Objects advance by elapsed
   time (0x10128FB2), so a shorter period means more frames, not a faster game (2026-12-13: same positions at the
   same moments at 30 and 15 ms). Network games too: the two network sends that ride this tick are held to
   30 ms in gn_net_due below, so peers see what a 30 fps peer sends whatever either one's setting.
   Not every update script reads that elapsed time: when the view object is due, EVERY object's update script
   runs (0x10129BAF), so a script that steps a fixed amount per run runs 2-4x as often at 15/7 ms. Those keep
   the 30 ms tick in gn_tick_hold below (the eject flight, 2199). */
static void frame_period(void){
    static int want=-1;if(want<0){const char *e=getenv("GNOME_FRAME_MS");want=e?atoi(e):0;if(want<5||want>29)want=0;}
    if(!want)return;uint32_t v=MEM32(0x1013CFB0);if(!v||MEM32(v+0xEC)!=6)return;
    if(MEM32(v+0xF4)==30)MEM32(v+0xF4)=(uint32_t)want;
}
static void menu_ambience(void);
static void service(void) {
    static unsigned calls;
    frame_period();
    sub_1001C130();
    {int presented=gnome_graphics_flush();if(!presented)Sleep(1);pacing(presented,!presented);}
    gnome_capture_scene();
    {extern void gnome_window_service(void);gnome_window_service();}
    {extern void gnome_timertrace_tick(void);gnome_timertrace_tick();{extern void gnome_texttrace_tick(void);gnome_texttrace_tick();}}   /* timertrace.c: GNOME_TRACE_TIMERS=1 */
    {extern void gnome_test_kill_tick(void);gnome_test_kill_tick();}     /* timertrace.c: GNOME_TEST_KILL=seconds (tests) */
    {extern void gnome_freecam_tick(void);gnome_freecam_tick();}         /* freecam.c: photo mode (F7), spectator (F8) */
    menu_ambience();
    {extern void gnome_collide_tick(void);gnome_collide_tick();}   /* collide.c: frees units stuck in walls */
    {extern void gnome_mapmod_tick(void);gnome_mapmod_tick();}     /* mapmod.c: map mods saved while a mission runs */
    {extern void gnome_coop_tick(void);gnome_coop_tick();}     /* coop.c: co-op campaign log and tests */
    if(getenv("GNOME_NATIVE_PROBE") && ++calls%100000==0){uint32_t rt=MEM32(0x10054788);fprintf(stderr,"[service] calls=%u active=%u paused=%u render_state=%d\n",calls,rt?MEM8(rt+0x94D5):0,rt?MEM8(rt+0x94D0):0,(int)(int16_t)MEM16(0x1013CF40));}
}
static LONG WINAPI fault_report(EXCEPTION_POINTERS *p) {
    extern int gnome_graphics_watch(EXCEPTION_POINTERS *);
    if(gnome_graphics_watch(p))return EXCEPTION_CONTINUE_EXECUTION;
    if(p->ExceptionRecord->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION && p->ExceptionRecord->ExceptionCode!=EXCEPTION_ILLEGAL_INSTRUCTION && p->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT)return EXCEPTION_CONTINUE_SEARCH;
    fprintf(stderr,"[fault] code=%08lX pc=%p guest=%08X eax=%08X esp=%08X\n",p->ExceptionRecord->ExceptionCode,p->ExceptionRecord->ExceptionAddress,g_cur_func,g_eax,g_esp);
    native32_dump_icalls(20);recomp_trace_flush();
    return EXCEPTION_CONTINUE_SEARCH;
}
recomp_func_t gnome_graphics_lookup(uint32_t va);
void gnome_graphics_init(const char *out);
void gnome_diagnostic_graphics(const char *out);
void gnome_ddraw_create(void);
void gnome_show_camera(void);
void gnome_render_clump(void);
void gnome_end_camera(void);
void gnome_begin_camera(void);
void gnome_sprite_paint_rect(void);
void gnome_rw_palette(void);
/* GNOME_NETTRACE=1: one line per call the game's script makes into NETGN.R32's DirectPlay
   exports (DPInit, DPEnumSessions, DPJoinSession...), with four argument slots and the result.
   Diagnostic only: per-frame messaging exports (DPSendMsg, DPReceiveMsg, NetDPSend*) are left
   out. Built 2026-12-12 to see why joining a hosted game never reaches DirectPlay's Open. */
void sub_102043CC(void);
void sub_102022ED(void);
void sub_10203052(void);
void sub_10203269(void);
void sub_10202E79(void);
void sub_102029CB(void);
void sub_1020351A(void);
void sub_10202BB4(void);
void sub_10202BE6(void);
void sub_102030F9(void);
void sub_10202359(void);
void sub_10202AC2(void);
void sub_102072DF(void);
void sub_102036DE(void);
void sub_102035CB(void);
void sub_10203636(void);
void sub_10202458(void);
void sub_1020265B(void);
void sub_102027E7(void);
void sub_102028EA(void);
void sub_10202214(void);
void sub_10202CC7(void);
void sub_102037C2(void);
void sub_1020441E(void);
void sub_102058B9(void);
void sub_10207400(void);
#define NT(va, name) static void nt_##va(void) { uint32_t a0 = MEM32(g_esp + 4), a1 = MEM32(g_esp + 8), a2 = MEM32(g_esp + 12), a3 = MEM32(g_esp + 16); \
    DWORD t0 = GetTickCount(); sub_##va(); fprintf(stderr, "[nettrace] %lu+%lums %s(%08X, %08X, %08X, %08X) -> %08X\n", t0, GetTickCount() - t0, name, a0, a1, a2, a3, g_eax); }
NT(102043CC, "DPBufToStr")
NT(102022ED, "DPCheckForConnect")
NT(10203052, "DPClose")
NT(10203269, "DPCreatePlayer")
NT(10202E79, "DPCreateSession")
NT(102029CB, "DPDeInit")
NT(1020351A, "DPDestroyPlayer")
NT(10202BB4, "DPEnableNewPlayers")
NT(10202BE6, "DPEnumInSession")
NT(102030F9, "DPEnumPlayers")
NT(10202359, "DPEnumProviders")
NT(10202AC2, "DPEnumSessions")
NT(102072DF, "DPGetIndex")
NT(102036DE, "DPGetMaxBufLen")
NT(102035CB, "DPGetNumPlayers")
NT(10203636, "DPGetPlayerInfo")
NT(10202458, "DPInit")
NT(1020265B, "DPInitINetAddress")
NT(102027E7, "DPInitPhoneAddress")
NT(102028EA, "DPInitSerialAddress")
NT(10202214, "DPIsValidVersion")
NT(10202CC7, "DPJoinSession")
NT(102037C2, "DPPlayerIsHost")
NT(1020441E, "DPStrToBuf")
NT(102058B9, "NetDPListen")
NT(10207400, "NetDPLostConnect")
/* Messages in play are too many for one line each: count DPSendMsg / DPReceiveMsg calls and the
   ones that returned non-zero (sent, or a message received), one summary line every 2 s. */
void sub_1020392F(void); void sub_10203D1F(void);
void sub_102061E5(void);
void sub_10206E0A(void);
void sub_10206EE8(void);
void sub_1020735A(void);
void sub_10205E20(void);
void sub_10205B27(void);
NT(102061E5, "NetDPSendDamage")
NT(10206E0A, "NetDPSendDestObj")
NT(10206EE8, "NetDPSendPleaseKill")
NT(1020735A, "NetDPGetKiller")
NT(10205E20, "NetDPSendEject")
NT(10205B27, "NetDPSendCreDO")
static unsigned nt_send, nt_send_ok, nt_recv, nt_recv_ok; static DWORD nt_last;
static void nt_traffic(void) {
    DWORD now = GetTickCount(); if (!nt_last) nt_last = now;
    if (now - nt_last >= 2000) { fprintf(stderr, "[nettraffic] %lu send %u (non-zero %u) receive %u (non-zero %u)\n", now, nt_send, nt_send_ok, nt_recv, nt_recv_ok); nt_send = nt_send_ok = nt_recv = nt_recv_ok = 0; nt_last = now; }
}
static void nt_1020392F(void) { sub_1020392F(); nt_send++; nt_send_ok += g_eax != 0; nt_traffic(); }
static void nt_10203D1F(void) { sub_10203D1F(); nt_recv++; nt_recv_ok += g_eax != 0; nt_traffic(); }
static recomp_func_t nettrace_lookup(uint32_t va) {
    static int on = -1; if (on < 0) on = getenv("GNOME_NETTRACE") != NULL;
    if (!on) return NULL;
    switch (va) {
    case 0x102043CCu: return nt_102043CC;
    case 0x102022EDu: return nt_102022ED;
    case 0x10203052u: return nt_10203052;
    case 0x10203269u: return nt_10203269;
    case 0x10202E79u: return nt_10202E79;
    case 0x102029CBu: return nt_102029CB;
    case 0x1020351Au: return nt_1020351A;
    case 0x10202BB4u: return nt_10202BB4;
    case 0x10202BE6u: return nt_10202BE6;
    case 0x102030F9u: return nt_102030F9;
    case 0x10202359u: return nt_10202359;
    case 0x10202AC2u: return nt_10202AC2;
    case 0x102072DFu: return nt_102072DF;
    case 0x102036DEu: return nt_102036DE;
    case 0x102035CBu: return nt_102035CB;
    case 0x10203636u: return nt_10203636;
    case 0x10202458u: return nt_10202458;
    case 0x1020265Bu: return nt_1020265B;
    case 0x102027E7u: return nt_102027E7;
    case 0x102028EAu: return nt_102028EA;
    case 0x10202214u: return nt_10202214;
    case 0x10202CC7u: return nt_10202CC7;
    case 0x102037C2u: return nt_102037C2;
    case 0x1020441Eu: return nt_1020441E;
    case 0x102058B9u: return nt_102058B9;
    case 0x10207400u: return nt_10207400;
    case 0x102061E5u: return nt_102061E5;
    case 0x10206E0Au: return nt_10206E0A;
    case 0x10206EE8u: return nt_10206EE8;
    case 0x1020735Au: return nt_1020735A;
    case 0x10205E20u: return nt_10205E20;
    case 0x10205B27u: return nt_10205B27;
    case 0x1020392Fu: return nt_1020392F;
    case 0x10203D1Fu: return nt_10203D1F;
    default: return NULL;
    }
}
/* NETGN's DPEnumProviders lists what DirectPlay reports (pcrecomp's dplay32: TCP/IP only), then
   appends a hard-coded "MPath MPlayer" entry for Mpn.dll / MPLAYNOW.EXE, the Mplayer.com service
   that closed in 2001. Each entry reaches the menu script as one RtRunMsg(list, message) call.
   DirectPlay's entries (callback 0x1020178C) carry the provider description pointer at +0x0A;
   the MPath loop (0x102023C2) copies its name into a buffer instead and leaves +0x0A zero, with
   DPEnumProviders' own third argument at +0x02. Skip that one but report it added: the menu
   script needs DPEnumProviders' original nonzero result, or it shows an empty list. */
void sub_1001AF10(void);   /* Rtlib32 RtRunMsg */
void gnome_collide_flight(uint32_t id, int after);   /* collide.c */
static int gn_listing_providers, gn_providers_hidden; static uint32_t gn_provider_arg;
static void gn_enum_providers(void) {
    recomp_func_t traced = nettrace_lookup(0x10202359u);
    gn_listing_providers = 1; gn_providers_hidden = 0; gn_provider_arg = MEM32(g_esp + 12);
    if (getenv("GNOME_NETTRACE")) fprintf(stderr, "[providers] DPEnumProviders(%08X, %08X, %08X)\n", MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12));
    if (traced) traced(); else sub_10202359();
    gn_listing_providers = 0;
    /* The result is the row count the menu lets you pick from: without this the hidden entry left an
       empty row that still selected Mplayer. Never below 1, which the menu needs to show the list. */
    if (gn_providers_hidden && g_eax > (uint32_t)gn_providers_hidden) g_eax -= gn_providers_hidden;
}
/* Update scripts written for RENDER's 30 ms update tick. RENDER runs an object's update script by posting
   message 0x15 to RtRunMsg (0x10128DA7: +2 script, +9 argc 2, +0x0A object id = L0, +0x0E ms since its last
   update = L1), synchronously. Script 2199 flies an ejecting pilot (2241 -> 2196 installs it): every run it
   moves the pilot +6 in x and z and turns the player's camera pitch by +-600 (and counts G1781 down), while
   only the 2 s flight time is counted in ms. At GNOME_FRAME_MS 15/7 it ran 2-4x per 30 ms, so the pilot flew
   2-4x as far (out of the play area) and the camera tumbled 2-4x as far (measured mission 1-4: 62 runs at the
   original 30 ms, 150 at "120"). Such a script keeps its own 30 ms tick: a run less than 31 ms after its last
   is held, and the next one gets all the elapsed time, as RENDER's due test (last + 30 < now, 0x101299B4)
   gave it in 1997. At 30 ms (and in network games) every run is already >= 31 ms apart: nothing changes. */
#define GN_TICK_MS 30u
/* 2199 eject flight; 1742/1743 and 4398/4399 open/close animations that step a model one frame (property 14)
   per run, which played up to 4x fast at "120". */
static const uint32_t gn_tick_scripts[] = { 2199, 1742, 1743, 4398, 4399 };
static struct { uint32_t object, elapsed; DWORD seen; } gn_tick[16];
static int gn_tick_hold(uint32_t message) {
    if (!message || MEM8(message + 9) != 2) return 0;
    uint32_t script = MEM32(message + 2), object = MEM32(message + 0x0A), ms = MEM32(message + 0x0E);
    int listed = 0;
    for (unsigned i = 0; i < sizeof gn_tick_scripts / sizeof *gn_tick_scripts; i++) if (gn_tick_scripts[i] == script) listed = 1;
    if (!listed) return 0;
    DWORD now = timeGetTime(); int slot = -1, oldest = 0;
    for (int i = 0; i < 16; i++) {
        if (gn_tick[i].object == object && now - gn_tick[i].seen < 1000) { slot = i; break; }
        if (gn_tick[i].seen < gn_tick[oldest].seen || !gn_tick[i].object) oldest = i;
    }
    if (slot < 0) { slot = oldest; gn_tick[slot].object = object; gn_tick[slot].elapsed = 0; }   /* a new flight */
    gn_tick[slot].seen = now;
    gn_tick[slot].elapsed += ms;
    if (gn_tick[slot].elapsed <= GN_TICK_MS) return 1;
    MEM32(message + 0x0E) = gn_tick[slot].elapsed > 250 ? 250 : gn_tick[slot].elapsed;   /* RENDER's own clamp (0x10128FF7) */
    gn_tick[slot].elapsed = 0;
    return 0;
}
/* Network sends that ride the update tick. In a network game the player's update script (1727, and 2199
   while ejecting) calls 5964 on every run: it drains NetDPListen, then runs 5960 over list G1987 (our own
   networked objects). 5960 sends NetDPSendUpdDO for every object of class >= 300 there (missiles of weapon
   type 7 we fired, added by 1682 -> 5962) on EVERY run, and asks NetDPDelta whether our mech needs a
   NetDPSendUpdNDO (gated by the slowest player's latency, 100-1000 ms, but tested once per run). The rest is
   time-based (the property 143 heartbeat counts elapsed ms) or event-based (shots, damage, kills, the
   scripts' NetDPSendMsg), and received updates set absolute state. So at a shorter frame period these two
   calls are held to RENDER's 31 ms grid per object: the network sees what a 30 fps peer sends. */
static struct { uint32_t object; DWORD due; } gn_net_tick[64];
static int gn_net_due(uint32_t object) {
    DWORD now = timeGetTime(); int slot = -1, oldest = 0;
    for (int i = 0; i < 64; i++) {
        if (gn_net_tick[i].object == object) { slot = i; break; }
        if (!gn_net_tick[i].object || (int32_t)(gn_net_tick[i].due - gn_net_tick[oldest].due) < 0) oldest = i;
    }
    if (slot < 0) { slot = oldest; gn_net_tick[slot].object = object; gn_net_tick[slot].due = now; }
    int32_t late = (int32_t)(now - gn_net_tick[slot].due);
    if (late < 0) return 0;                                                    /* inside this object's 31 ms */
    /* A 31 ms grid (RENDER's due test: last + 30 < now): a short period averages one per 31 ms, and a 30 fps
       peer, whose runs are already >= 31 ms apart by RENDER's clock, is never held by timer jitter. */
    gn_net_tick[slot].due = late < (int32_t)GN_TICK_MS ? gn_net_tick[slot].due + GN_TICK_MS + 1 : now + GN_TICK_MS + 1;
    return 1;
}
void sub_10206789(void); void sub_10206839(void);
static void gn_send_upd_do(void) {                                     /* NETGN NetDPSendUpdDO(ctx, obj), cdecl */
    if (!gn_net_due(MEM32(g_esp + 8))) { g_eax = 0; g_esp += 4; return; }      /* not due: pop the return address only */
    sub_10206789();
}
static void gn_delta(void) {                                           /* NETGN NetDPDelta(ctx, obj, ...): 0 = no update */
    if (!gn_net_due(MEM32(g_esp + 8) ^ 0x80000000u)) { g_eax = 0; g_esp += 4; return; }
    sub_10206839();
}
static void gn_run_msg(void) {
    uint32_t message = MEM32(g_esp + 8);
    if (gn_tick_hold(message)) { g_eax = 0; g_esp += 4; return; }   /* not due yet; cdecl: pop the return address only */
    if (gn_listing_providers && getenv("GNOME_NETTRACE")) fprintf(stderr, "[providers] RtRunMsg(%08X, %08X) +2=%08X +9=%02X +A=%08X arg=%08X\n", MEM32(g_esp + 4), message,
        message ? MEM32(message + 2) : 0, message ? MEM8(message + 9) : 0, message ? MEM32(message + 0x0A) : 0, gn_provider_arg);
    if (gn_listing_providers && message && MEM32(message + 2) == gn_provider_arg && MEM8(message + 9) == 2 && MEM32(message + 0x0A) == 0) {
        gn_providers_hidden++; g_eax = 1; g_esp += 4; return;   /* "added", as before (the menu script needs the nonzero result); cdecl: pop the return address only */
    }
    /* The eject flight checks for walls after each run (collide.c): script 2199 moves the pilot with SetPosition. */
    uint32_t eject = message && MEM8(message + 9) == 2 && MEM32(message + 2) == 2199u ? MEM32(message + 0x0A) : 0;
    if (eject) gnome_collide_flight(eject, 0);
    sub_1001AF10();
    if (eject) gnome_collide_flight(eject, 1);
}
/* The Join screen refreshes its game list with a synchronous DPEnumSessions(timeout 1000 ms) every
   few seconds, and dplay32 waits out the whole timeout even when a host answered at once, so the
   menu froze for a second at a time and clicks on the list were lost. Hosts on a LAN, a VPN or a
   direct address answer in well under 300 ms. */
static void gn_enum_sessions(void) {
    if (MEM32(g_esp + 12) > 300) MEM32(g_esp + 12) = 300;
    recomp_func_t traced = nettrace_lookup(0x10202AC2u);
    if (traced) traced(); else sub_10202AC2();
}
/* Hosting: after DPCreateSession succeeds, ask the router to forward the port if the player turned that on. */
void gnome_upnp_hosting(void);
static void gn_create_session(void) {
    recomp_func_t traced = nettrace_lookup(0x10202E79u);
    if (traced) traced(); else sub_10202E79();
    if (g_eax) gnome_upnp_hosting();
}
static void gn_join_session(void) {
    recomp_func_t traced = nettrace_lookup(0x10202CC7u);
    if (traced) traced(); else sub_10202CC7();
}
/* Called (via tools/patch_lift.py) where NETGN would launch Mplayer.com: the provider list hides that
   entry, but its empty row could still be clicked and opened the dead service's "Connect to Mplayer"
   dialog. Return 0, which NETGN treats as "not launched", without loading Mpn.dll. cdecl, no arguments. */
void gn_mplayer_gone(void) { g_eax = 0; g_esp += 4; }
/* The menu's background loop after a network game. The front end plays it with script 8315
   (DSPlayWave(8398, 10000, 0, loop, 0, 200, 1)) and a mission unloads it. Leaving single player
   (5998) and the "game over" message (6001) call 8315 again, but the network routes that end at the
   score screen, a lost connection or the host's abort (7737, 7943) never do, so in 1997 too the menu
   stayed silent after any network game. Every one of those routes calls DPDeInit: a second and a half
   later (long after 6001's own 8315, so never twice), once no mission is running, the loop is started
   the way 8315 does it if it is not already loaded. A lobby that was left still has it, so that stays. */
void sub_1011FD0C(void); void sub_102029CB(void);
static uint32_t gn_wave_ctx; static DWORD gn_ambience_due;
static void gn_play_wave(void) { gn_wave_ctx = MEM32(g_esp + 4); sub_1011FD0C(); }
static void gn_dp_deinit(void) {
    recomp_func_t traced = nettrace_lookup(0x102029CBu);
    if (traced) traced(); else sub_102029CB();
    gn_ambience_due = timeGetTime() + 1500; if (!gn_ambience_due) gn_ambience_due = 1;
}
static int gn_wave_loaded(uint32_t id) {
    uint32_t table = MEM32(0x1013CF38u + 0x4B8), count = MEM32(0x1013CF38u + 0x4B4);
    for (uint32_t i = 0; table && i < count && i < 4096; i++) if (MEM32(table + i * 80 + 0x18) == id) return 1;
    return 0;
}
static void menu_ambience(void) {
    if (!gn_ambience_due || (int32_t)(timeGetTime() - gn_ambience_due) < 0) return;
    if ((int16_t)MEM16(0x1013CF40u) == 1) return;                 /* a mission is still running: wait for the menu */
    gn_ambience_due = 0;
    if (!gn_wave_ctx || gn_wave_loaded(8398)) return;
    static const uint32_t args[8] = {0, 8398, 10000, 0, 1, 0, 200, 1};
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    for (int i = 7; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = i ? args[i] : gn_wave_ctx; }
    g_esp -= 4; MEM32(g_esp) = 0;                                  /* return address: the callee's ret pops it */
    sub_1011FD0C();
    fprintf(stderr, "[sound] menu loop restarted after the network game (%s)\n", g_eax ? "playing" : "failed");
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
}
/* A torso sent to an angle lands on it. Space (action 9, script 1964 -> 1965) recentres with
   SetTargetTwistAngle(player, 0, 24) (0x10117408), and each update (1727; 419 for AI turrets) adds
   StepTwist's answer (0x101177A4) to the twist, property 24 (hundredths of a degree), via script 2072.
   StepTwist keeps the angle still to go as a float (+0x70), but returns each step truncated to an
   integer (ftol), so every run drops up to 0.01 degree that the float never misses: when the float
   says "arrived" and clears +0x70, property 24 is short by the sum (measured mission 1-1, 70 degrees
   back to centre: 30 ms ticks -20, 7 ms -48, network game -21), and nothing ever corrects it, so
   shots fly off the crosshair's line. That was so in 1997 too. The step that settles a pending
   angle now returns exactly what is left to the angle that was asked for. */
void sub_101177A4(void); void sub_10117408(void); void sub_1012A4A2(void);
void gnome_mouselook_recentred(void);
static struct { uint32_t unit; int32_t target; } gn_twist[64];
static uint32_t gn_unit_data(uint32_t id) {                       /* as 0x101177CA: the unit's record */
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 4; MEM32(g_esp) = id;
    g_esp -= 4; MEM32(g_esp) = MEM32(MEM32(0x1013D618u) + 0x4A8u);
    g_esp -= 4; MEM32(g_esp) = 0;                                  /* return address: the callee's ret pops it */
    sub_1012A4A2();
    uint32_t data = g_eax ? MEM32(g_eax) : 0;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return data;
}
static int32_t gn_unit_prop(uint32_t data, uint32_t n) { return (int32_t)MEM32(data + 0xECu + (MEM32(data + 0xE4u) << 4) + 4u * n); }
static int gn_twist_slot(uint32_t unit, int add) {
    int free_slot = -1;
    for (int i = 0; i < 64; i++) { if (gn_twist[i].unit == unit) return i; if (!gn_twist[i].unit && free_slot < 0) free_slot = i; }
    return add ? (free_slot >= 0 ? free_slot : (int)(unit % 64)) : -1;
}
static void gn_set_twist_angle(void) {                            /* cdecl (ctx, unit, angle, twist property) */
    uint32_t unit = MEM32(g_esp + 8); int32_t angle = (int32_t)MEM32(g_esp + 12);
    sub_10117408();
    int i = gn_twist_slot(unit, 1); gn_twist[i].unit = unit; gn_twist[i].target = angle;
    uint32_t rt = MEM32(0x10054788u);
    if (angle == 0 && rt && unit == MEM32(rt + 0x3E2Fu + 4u * 973u)) gnome_mouselook_recentred();   /* G973: the player's unit */
}
static void gn_step_twist(void) {                                 /* cdecl (ctx, unit, ms, twist property, limit property) */
    uint32_t unit = MEM32(g_esp + 8), twist_prop = MEM32(g_esp + 16);
    uint32_t data = gn_unit_data(unit);
    float before = data ? *(float *)&MEM32(data + 0x70u) : 0.0f;
    sub_101177A4();
    if (!data || before == 0.0f || *(float *)&MEM32(data + 0x70u) != 0.0f) return;   /* nothing pending, or not there yet */
    int i = gn_twist_slot(unit, 0); if (i < 0) return;
    gn_twist[i].unit = 0;
    int32_t rest = gn_twist[i].target - gn_unit_prop(data, twist_prop);
    if (rest - (int32_t)g_eax >= -200 && rest - (int32_t)g_eax <= 200) g_eax = (uint32_t)rest;   /* only ever a truncation's worth */
}
int gnome_mouselook_on(void);void gn_check_action(void);int gnome_gamepad_active(void);void gn_range_axis(void);int gnome_view_distance(void);void gn_set_camera_clipping(void);void gn_set_fog_depth(void);
recomp_func_t recomp_lookup_manual(uint32_t va) {
    if (va == 0x101177A4u) return gn_step_twist;                  /* RENDER StepTwist / SetTargetTwistAngle: torso lands on its angle */
    if (va == 0x10117408u) return gn_set_twist_angle;
    if (va == 0x10202359u) return gn_enum_providers;
    if (va == 0x10202E79u) return gn_create_session;
    if (va == 0x10202AC2u) return gn_enum_sessions;
    if (va == 0x10202CC7u) return gn_join_session;
    if (va == 0x1001AF10u) return gn_run_msg;
    if (va == 0x10206789u) return gn_send_upd_do;                 /* NETGN NetDPSendUpdDO / NetDPDelta: 31 ms per object */
    if (va == 0x10206839u) return gn_delta;
    if (va == 0x102029CBu) return gn_dp_deinit;                   /* NETGN's DPDeInit and RENDER's DSPlayWave: menu_ambience */
    if (va == 0x1011FD0Cu) return gn_play_wave;
    if (va == 0x1010C631u && (gnome_mouselook_on() || gnome_gamepad_active())) return gn_check_action;   /* RENDER's CheckActionState: mouselook.c, gamepad.c */
    if (va == 0x10109E99u && gnome_view_distance() != 100) return gn_set_camera_clipping;   /* draw distance: viewdist.c */
    if (va == 0x1010A108u && gnome_view_distance() != 100) return gn_set_fog_depth;
    if (va == 0x1010D184u && gnome_gamepad_active()) return gn_range_axis;   /* RENDER's RangeJoystickAxis: the pad's throttle, gamepad.c */
    {extern recomp_func_t gnome_test_kill_lookup(uint32_t);recomp_func_t t=gnome_test_kill_lookup(va);if(t)return t;}   /* timertrace.c: tests only */
    {extern recomp_func_t gnome_modes_lookup(uint32_t);recomp_func_t m=gnome_modes_lookup(va);if(m)return m;}   /* modes.c: NETGN DPReceiveMsg, the mode in message 1008 */
    recomp_func_t f = nettrace_lookup(va); return f ? f : gnome_graphics_lookup(va);
}
/* recomp_types.h's recomp_is_import: an indirect call to anything outside the
   guest images (a Windows function, a host redirect, a native32 shim) is an
   import. Telling the resolver so sends it straight to recomp_lookup_import
   instead of the manual and dispatch searches first; the resolve cache only
   holds lifted targets, so without this every import call paid both
   (measured 2026-12-12: recomp_lookup 7% of gameplay with the cache on). */
static int gnome_is_import(uint32_t va) { return !native32_in_guest(va); }
#define ARG(n) MEM32(g_esp + 4 + 4 * (n))
static void dp_create(void) {
    g_eax = dplay32_create((void **)(uintptr_t)ARG(1));
    g_esp += 16;
}
static void dp_enumerate(void) {
    g_eax = dplay32_enumerate((void *)(uintptr_t)ARG(0), (void *)(uintptr_t)ARG(1));
    g_esp += 12;
}
/* IDirectPlayLobby::EnumAddressTypes, which the pinned dplay32 leaves unsupported. NETGN asks
   it which address the chosen provider needs (its callback maps DPAID_INet to 1, a phone number
   to 2, a COM port to 3) and, given DPERR_UNSUPPORTED, crashes on the Network screen as soon as
   "Internet TCP/IP Connection For DirectPlay" is picked (traced 2026-12-12). dplay32's only
   provider is TCP/IP, so the answer is always the internet address. Patched into the lobby's
   table from here so .tools/pcrecomp stays unchanged; the same method belongs upstream. */
static const GUID kDPAID_INet = { 0xc4a54da0, 0xe0af, 0x11cf, { 0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e } };
typedef BOOL (WINAPI *address_type_cb)(const GUID *type, void *context, DWORD flags);
static HRESULT WINAPI gn_enum_address_types(void *self, void *cb, const GUID *sp, void *context, DWORD flags) {
    (void)self; (void)sp; (void)flags;
    if (!cb) return 0x80070057; /* DPERR_INVALIDPARAMS */
    ((address_type_cb)cb)(&kDPAID_INet, context, 0);
    return 0;
}
static void dp_lobby(void) {
    void **out = (void **)(uintptr_t)ARG(1);
    g_eax = dplay32_lobby_create(out);
    if (g_eax == 0 && out && *out) {
        void **table = *(void ***)*out;
        DWORD old;
        if (table[6] != (void *)gn_enum_address_types && VirtualProtect(&table[6], sizeof(void *), PAGE_READWRITE, &old)) {
            table[6] = (void *)gn_enum_address_types;
            VirtualProtect(&table[6], sizeof(void *), old, &old);
        }
    }
    /* DirectPlayLobbyCreateA(lpGUIDDSP, lplpDPL, lpUnk, lpData, dwDataSize): five stdcall
       arguments and the return address. This popped 28 until 2026-12-12; NETGN's frame hid the
       extra 4 bytes until its saved registers came back wrong and Rtlib32 crashed on return. */
    g_esp += 24;
}
static native32_shim_t host_shims[] = {
    {"DirectDrawCreate", gnome_ddraw_create, 0},
    {"DPLAYX.dll#1", dp_create, 0},
    {"DPLAYX.dll#2", dp_enumerate, 0},
    {"DPLAYX.dll#4", dp_lobby, 0},
};
/* G-NOME.EXE's WinMain starts with FindWindowA("VIEW_CLASS", NULL): if a G-Nome window already
   exists it activates that one and quits. Two players on one PC (a local multiplayer test) need
   both copies, so GNOME_MULTI_INSTANCE=1 makes the game's own lookup of its window class miss.
   Every other FindWindowA, and the default behaviour, are unchanged. */
static HWND WINAPI gn_find_window(const char *cls, const char *title) {
    if (cls && !IS_INTRESOURCE(cls) && !lstrcmpiA(cls, "VIEW_CLASS")) return NULL;
    return FindWindowA(cls, title);
}
static DWORD WINAPI run_game(void *unused) {
    (void)unused;
    timeBeginPeriod(1);
    /* dplay32's call log (PCRECOMP_DPLOG=1) goes to stdout; unbuffered, so the last calls
       before an exit or crash reach the log. */
    if(getenv("PCRECOMP_DPLOG"))setvbuf(stdout,NULL,_IONBF,0);
    if(getenv("GNOME_DIAGNOSTIC_SYNC_GDI"))GdiSetBatchLimit(1);
    if (!native32_attach_imports(0x00400000)) return 3;
    native32_call_guest(0x00401290, 0, NULL);
    gnome_audio_shutdown();
    timeEndPeriod(1);
    fprintf(stderr,"[exit] guest entry returned eax=%08X last_error=%lu\n",g_eax,GetLastError());
    return 0;
}
int main(int argc, char **argv) {
    const char *game = NULL, *maps = NULL;
    int headless = 0;
    int diagnostic_system_ddraw=0;
    int diagnostic_native_rw=0;
    int audio_self_test=0;
    const char *evidence = NULL;
    present_load_settings();
    for (int i = 1; i < argc; i++) {
        int trace_args = recomp_trace_arg(argc, argv, i);
        if (trace_args) { i += trace_args - 1; continue; }
        if(present_arg(argc,argv,&i))continue;
        if (!strcmp(argv[i], "--game-dir") && i+1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--map-dir") && i+1 < argc) maps = argv[++i];
        else if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--all-native")) all_native = 1;
        else if (!strcmp(argv[i], "--diagnostic-system-ddraw")) diagnostic_system_ddraw=1;
        else if (!strcmp(argv[i], "--diagnostic-native-rw")) diagnostic_native_rw=1;
        else if (!strcmp(argv[i], "--audio-self-test")) audio_self_test=1;
        else if (!strcmp(argv[i], "--music-volume")&&i+1<argc) gnome_audio_set_gain(atoi(argv[++i]));
        else if (!strcmp(argv[i], "--evidence") && i+1<argc) evidence=argv[++i];
        else if (!strcmp(argv[i], "--native-module") && i+1 < argc) native_module = argv[++i];
    }
    if(audio_self_test&&game){gnome_audio_init(game);return gnome_audio_self_test();}
    if (!game || !maps) { fprintf(stderr, "Use --game-dir PATH --map-dir PATH [--headless] [--all-native]\n"); return 2; }
    if (headless) { int rc = native32_headless(); if (rc >= 0) return rc; }
    char exe[MAX_PATH]; _snprintf(exe, sizeof exe, "%s\\G-NOME.EXE", maps);
    for (unsigned i = 1; i < sizeof modules / sizeof modules[0]; i++)
        native32_hold_range(modules[i].base, 0x100000);
    native32_hold_range(0x50000000,0x2000);
    native32_hold_image(exe, 0x00400000);
    /* Only the held gameplay process opens the log. The bootstrap waits
       for that child and must not lock the same file before relaunch. */
    gnome_log_init(evidence);
    SetCurrentDirectoryA(game);
    SetDllDirectoryA(game);
    native32_init();
    gnome_window_init();
    {extern void gnome_playtest_init(void);gnome_playtest_init();}
    {extern void gnome_gamepad_init(void);gnome_gamepad_init();}
    {extern void gnome_mouselook_init(void);gnome_mouselook_init();}
    {extern void gnome_online_init(void);gnome_online_init();}   /* online.c: play through the relay */
    gnome_probe_input_init();
    if(!gnome_profile_init()){fprintf(stderr,"Cannot initialize the G-Nome user profile.\n");return 5;}
    {void gnome_filetrace_init(void);gnome_filetrace_init();}
    {void gnome_crash_init(void);gnome_crash_init();}
    gnome_audio_init(game);
    AddVectoredExceptionHandler(0,fault_report);
    if(diagnostic_system_ddraw)gnome_diagnostic_graphics(evidence);else gnome_graphics_init(evidence);
    if(getenv("GNOME_MULTI_INSTANCE"))native32_redirect("FindWindowA",(void*)gn_find_window);
    native32_set_command_line("G-NOME.EXE");
    native32_palette_device();
    if (!native32_modules_map(maps, game, modules, sizeof modules / sizeof modules[0])) return 3;
    {extern void gnome_playtest_modules(const native32_module_t*,int);gnome_playtest_modules(modules,sizeof modules/sizeof modules[0]);}
    _snprintf(exe,sizeof exe,"%s\\host-shims.dll",maps);
    if(!native32_map(exe,0x50000000))return 3;
    { DWORD old,dep=0;BOOL permanent=0;MEMORY_BASIC_INFORMATION mi;
      VirtualQuery((void*)0x50001000,&mi,sizeof mi);
      GetProcessDEPPolicy(GetCurrentProcess(),&dep,&permanent);
      fprintf(stderr,"[host-callbacks] protection=%lX DEP=%lX permanent=%d\n",mi.Protect,dep,permanent);
      if(!VirtualProtect((void*)0x50001000,0x1000,PAGE_NOACCESS,&old))return 3;
    }
    if (native32_modules_bind(host_shims+(diagnostic_system_ddraw?1:0), sizeof host_shims / sizeof host_shims[0]-(diagnostic_system_ddraw?1:0))) return 4;
    if(!native_module||_stricmp(native_module,"RTLIB32.DLL"))native32_replace(0x1001C130,service);
    native32_replace(0x1040ACE0,gnome_show_camera);
    if(!diagnostic_native_rw)native32_replace(0x104080B0,gnome_render_clump);
    native32_replace(0x1040AC90,gnome_end_camera);
    native32_replace(0x1040AC50,gnome_begin_camera);
    {void gnome_widescreen_init(void);gnome_widescreen_init();}
    {void gnome_modelimport_init(void);gnome_modelimport_init();}   /* modelimport.c: model mods (GNOME_MODEL_MODS) */
    native32_replace(0x1003913D,gnome_sprite_paint_rect);
    native32_replace(0x1040BD60,gnome_rw_palette);
    {extern void gnome_rw_gpu_init(void);gnome_rw_gpu_init();}
    recomp_is_import=gnome_is_import;
    for (unsigned i = 0; i < sizeof modules / sizeof modules[0]; i++) {
        if (all_native || (diagnostic_native_rw&&!_strnicmp(modules[i].name,"RW",2)) || (native_module && !_stricmp(native_module, modules[i].name))) {
            native32_set_native(modules[i].base);
            fprintf(stderr, "[mode] original native machine code: %s\n", modules[i].name);
        }
    }
    HANDLE t = CreateThread(NULL, 16*1024*1024, run_game, NULL, 0, NULL);
    if (!t) return 5;
    {extern void gnome_profiler_start(HANDLE);gnome_profiler_start(t);}
    WaitForSingleObject(t, INFINITE);
    {extern void gnome_profiler_stop(void);gnome_profiler_stop();}
    DWORD code; GetExitCodeThread(t, &code); CloseHandle(t);
    gnome_audio_shutdown();
    return code;
}
