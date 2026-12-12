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
    cpu0=cpu;last=now;n=p=z=0;
}
static void service(void) {
    static unsigned calls;
    sub_1001C130();
    {int presented=gnome_graphics_flush();if(!presented)Sleep(1);pacing(presented,!presented);}
    gnome_capture_scene();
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
recomp_func_t recomp_lookup_manual(uint32_t va) { return gnome_graphics_lookup(va); }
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
static void dp_lobby(void) {
    g_eax = dplay32_lobby_create((void **)(uintptr_t)ARG(1));
    g_esp += 28;
}
static native32_shim_t host_shims[] = {
    {"DirectDrawCreate", gnome_ddraw_create, 0},
    {"DPLAYX.dll#1", dp_create, 0},
    {"DPLAYX.dll#2", dp_enumerate, 0},
    {"DPLAYX.dll#4", dp_lobby, 0},
};
static DWORD WINAPI run_game(void *unused) {
    (void)unused;
    timeBeginPeriod(1);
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
    gnome_probe_input_init();
    if(!gnome_profile_init()){fprintf(stderr,"Cannot initialize the G-Nome user profile.\n");return 5;}
    {void gnome_filetrace_init(void);gnome_filetrace_init();}
    gnome_audio_init(game);
    AddVectoredExceptionHandler(0,fault_report);
    if(diagnostic_system_ddraw)gnome_diagnostic_graphics(evidence);else gnome_graphics_init(evidence);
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
