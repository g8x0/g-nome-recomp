/* The presenter owns modern window placement; the guest keeps its subclass. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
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
void gnome_window_init(void){native32_redirect("MoveWindow",move_window);native32_redirect("SetWindowPos",position_window);native32_redirect("SetWindowLongA",set_long);native32_redirect("GetWindowLongA",get_long);}
