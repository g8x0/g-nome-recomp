#include "env.h"
/* Key-state hooks: private-desktop test input (GNOME_NATIVE_PROBE=isolated)
   and the native gamepad (gamepad.c). Without either, nothing is hooked. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "native32.h"
static BYTE held[256],pressed[256];
void gnome_probe_capture(unsigned step);
static int probe_mode;
int gnome_pad_held(int vk);int gnome_pad_pressed(int vk);int gnome_gamepad_active(void);
int gnome_playtest_active(void);int gnome_playtest_message(const MSG *m);SHORT gnome_playtest_key(int vk,SHORT v,int async);
int gnome_freecam_blocks_key(int vk);int gnome_freecam_message(const MSG *m);int gnome_freecam_enabled(void);
static SHORT WINAPI probe_key(int key) {
    if(gnome_freecam_blocks_key(key))return 0;   /* photo mode / spectator: the game holds nothing (freecam.c) */
    SHORT v=probe_mode?(key>=0&&key<256&&held[key]?(SHORT)0x8000:0):GetKeyState(key);
    if(gnome_pad_held(key))v=(SHORT)(v|0x8000);
    return gnome_playtest_key(key,v,0);
}
static SHORT WINAPI probe_async_key(int key) {
    SHORT v;
    if(gnome_freecam_blocks_key(key)){if(probe_mode&&key>=0&&key<256)pressed[key]=0;return 0;}
    if(probe_mode){if(key<0||key>=256)return 0;v=(held[key]?0x8000:0)|pressed[key];pressed[key]=0;}
    else v=GetAsyncKeyState(key);
    if(gnome_pad_held(key))v|=(SHORT)0x8000;
    if(gnome_pad_pressed(key))v|=1;
    return gnome_playtest_key(key,v,1);
}
int gnome_probe_isolated(void){return probe_mode;}
/* A key or mouse button the player holds: the probe's held keys in an isolated test, else the
   keyboard and mouse themselves (not the gamepad's keys). */
int gnome_key_physical(int vk){if(vk<0||vk>=256)return 0;return probe_mode?held[vk]!=0:(GetAsyncKeyState(vk)&0x8000)!=0;}
int gnome_replay_active(void);int gnome_replay_message(const MSG *m);
int gnome_mouselook_on(void);int gnome_mouselook_message(MSG *m);
static LRESULT WINAPI probe_dispatch(const MSG *message) {
    if(gnome_playtest_message(message))return 0;
    if(gnome_replay_message(message))return 0;   /* replay.c: Space skips a kill-cam */
    if(probe_mode&&message&&message->message==WM_APP+0x47&&message->wParam<256){unsigned key=(unsigned)message->wParam;held[key]=message->lParam!=0;if(held[key])pressed[key]=1;return 0;}
    if(probe_mode&&message&&message->message==WM_APP+0x48){gnome_probe_capture((unsigned)message->wParam);return 0;}
    if(gnome_freecam_message(message))return 0;   /* F7/F8 and everything while watching (freecam.c) */
    MSG copy;if(message&&gnome_mouselook_on()){copy=*message;if(gnome_mouselook_message(&copy))return 0;message=&copy;}
    return DispatchMessageA(message);
}
/* GNOME_TRACE_JOY=1: pass the winmm joystick calls through and log each one
   (first 40 calls, then every 500th) so joystick behaviour is evidence, not guesswork. */
typedef UINT (WINAPI *joy_pos_fn)(UINT,void*);typedef UINT (WINAPI *joy_caps_fn)(UINT,void*,UINT);typedef UINT (WINAPI *joy_cap_fn)(HWND,UINT,UINT,BOOL);
static joy_pos_fn real_pos,real_posex;static joy_caps_fn real_caps;static joy_cap_fn real_capture;static LONG joy_calls;static DWORD joy_t0;
static int joy_log(void){LONG n=InterlockedIncrement(&joy_calls);return n<=40||n%500==0;}
static UINT WINAPI joy_trace_pos(UINT id,void *info){UINT r=real_pos(id,info);if(joy_log()){UINT *j=(UINT*)info;fprintf(stderr,"[joy] %.2fs joyGetPos(%u)=%u x=%u y=%u z=%u buttons=%X\n",(GetTickCount()-joy_t0)/1000.0,id,r,j[0],j[1],j[2],j[3]);}return r;}
static UINT WINAPI joy_trace_posex(UINT id,void *info){UINT r=real_posex(id,info);if(joy_log()){UINT *j=(UINT*)info;fprintf(stderr,"[joy] %.2fs joyGetPosEx(%u,flags=%X)=%u x=%u y=%u z=%u r=%u buttons=%X pov=%u\n",(GetTickCount()-joy_t0)/1000.0,id,j[1],r,j[2],j[3],j[4],j[5],j[8],j[10]);}return r;}
static UINT WINAPI joy_trace_caps(UINT id,void *caps,UINT size){UINT r=real_caps(id,caps,size);if(joy_log())fprintf(stderr,"[joy] %.2fs joyGetDevCapsA(%u)=%u name=%.32s\n",(GetTickCount()-joy_t0)/1000.0,id,r,r?"":(char*)caps+4);return r;}
static UINT WINAPI joy_trace_capture(HWND h,UINT id,UINT period,BOOL changed){UINT r=real_capture(h,id,period,changed);fprintf(stderr,"[joy] %.2fs joySetCapture(%u,period=%u,changed=%d)=%u\n",(GetTickCount()-joy_t0)/1000.0,id,period,changed,r);return r;}
void gnome_probe_input_init(void) {
    {const char *j=getenv("GNOME_TRACE_JOY");HMODULE w=j&&atoi(j)?LoadLibraryA("winmm.dll"):NULL;
     if(w){joy_t0=GetTickCount();real_pos=(joy_pos_fn)GetProcAddress(w,"joyGetPos");real_posex=(joy_pos_fn)GetProcAddress(w,"joyGetPosEx");
       real_caps=(joy_caps_fn)GetProcAddress(w,"joyGetDevCapsA");real_capture=(joy_cap_fn)GetProcAddress(w,"joySetCapture");
       native32_redirect("joyGetPos",joy_trace_pos);native32_redirect("joyGetPosEx",joy_trace_posex);
       native32_redirect("joyGetDevCapsA",joy_trace_caps);native32_redirect("joySetCapture",joy_trace_capture);fprintf(stderr,"[joy] tracing winmm joystick calls\n");}}
    const char *mode=getenv("GNOME_NATIVE_PROBE");probe_mode=mode&&!strcmp(mode,"isolated");
    if(probe_mode||gnome_gamepad_active()||gnome_playtest_active()||gnome_freecam_enabled()){native32_redirect("GetKeyState",probe_key);native32_redirect("GetAsyncKeyState",probe_async_key);}
    if(probe_mode||gnome_playtest_active()||gnome_mouselook_on()||gnome_freecam_enabled()||gnome_replay_active())native32_redirect("DispatchMessageA",probe_dispatch);
}
