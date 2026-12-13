/* The presenter owns modern window placement; the guest keeps its subclass. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "native32.h"
#include "present/present.h"
void *gnome_present_game_proc(void);
static int owned(HWND hwnd){char cls[64];return g_present_owns_window&&GetClassNameA(hwnd,cls,sizeof cls)&&!strcmp(cls,"VIEW_CLASS");}
static BOOL WINAPI move_window(HWND hwnd,int x,int y,int w,int h,BOOL repaint){if(owned(hwnd))return TRUE;return MoveWindow(hwnd,x,y,w,h,repaint);}
static BOOL WINAPI position_window(HWND hwnd,HWND after,int x,int y,int w,int h,UINT flags){
    if(owned(hwnd))flags|=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
    return SetWindowPos(hwnd,after,x,y,w,h,flags);
}
static LONG WINAPI set_long(HWND hwnd,int index,LONG value){
    if(owned(hwnd)){
        if(index==GWL_WNDPROC)return (LONG)(uintptr_t)present_swap_game_proc((void*)(uintptr_t)value);
        if(index==GWL_STYLE||index==GWL_EXSTYLE)return GetWindowLongA(hwnd,index);
    }
    return SetWindowLongA(hwnd,index,value);
}
static LONG WINAPI get_long(HWND hwnd,int index){if(owned(hwnd)&&index==GWL_WNDPROC)return (LONG)(uintptr_t)gnome_present_game_proc();return GetWindowLongA(hwnd,index);}
/* Keep playing in the background (GNOME_BACKGROUND_PLAY=1, the launcher's Display option). The game
   pauses itself when told it lost focus (WM_ACTIVATEAPP / WM_ACTIVATE off / WM_KILLFOCUS). With the
   option on, a native subclass on top of everything else swallows those, so the game never learns it
   went to the background. Without it, the game pauses as in 1997 and its sound is muted until it is
   in front again (gnome_audio_focus). gnome_window_service runs from the game loop and re-applies the
   subclass if the presenter replaced the window procedure (fullscreen switches). */
void gnome_audio_focus(int in_front);
static WNDPROC below;static HWND subclassed;static int keep_playing=-1;
static LRESULT CALLBACK focus_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp){
    if(message==WM_ACTIVATEAPP)gnome_audio_focus(keep_playing||wp!=0);
    if(keep_playing){
        if(message==WM_ACTIVATEAPP&&!wp)return 0;
        if(message==WM_ACTIVATE&&LOWORD(wp)==WA_INACTIVE)return 0;
        if(message==WM_KILLFOCUS)return 0;
    }
    return CallWindowProcA(below,hwnd,message,wp,lp);
}
void gnome_window_service(void){
    static DWORD last;DWORD now=GetTickCount();if(now-last<500)return;last=now;
    if(keep_playing<0){const char *e=getenv("GNOME_BACKGROUND_PLAY");keep_playing=e&&atoi(e);}
    {static int trace=-1;if(trace<0)trace=getenv("GNOME_TRACE_FOCUS")&&atoi(getenv("GNOME_TRACE_FOCUS"));uint32_t rt=MEM32(0x10054788);if(trace&&rt)fprintf(stderr,"[focus] t=%lu paused=%u active=%u foreground=%p\n",now,MEM8(rt+0x94D0),MEM8(rt+0x94D5),(void*)GetForegroundWindow());}
    HWND w=FindWindowA("VIEW_CLASS",NULL);if(!w||GetWindowThreadProcessId(w,NULL)!=GetCurrentThreadId())return;
    WNDPROC current=(WNDPROC)GetWindowLongPtrA(w,GWLP_WNDPROC);
    if(w!=subclassed||current!=focus_proc){
        below=(WNDPROC)SetWindowLongPtrA(w,GWLP_WNDPROC,(LONG_PTR)focus_proc);subclassed=w;
        if(!keep_playing)gnome_audio_focus(GetForegroundWindow()==w||!GetForegroundWindow());}
    /* Keep playing also means a window that never got focus runs: Windows may open it without activating it
       (started from another program), and the game waits paused until its first activation. Give it that. */
    {uint32_t rt=MEM32(0x10054788);
     if(keep_playing&&rt&&below&&!MEM8(rt+0x94D5)){CallWindowProcA(below,w,WM_ACTIVATEAPP,TRUE,0);CallWindowProcA(below,w,WM_ACTIVATE,WA_ACTIVE,0);}}
}
void gnome_window_init(void){native32_redirect("MoveWindow",move_window);native32_redirect("SetWindowPos",position_window);native32_redirect("SetWindowLongA",set_long);native32_redirect("GetWindowLongA",get_long);}
