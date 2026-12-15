#include "env.h"
/* Toolkit DirectDraw semantics are a memory interface only; D3D11 presents it.
 * No system ddraw.dll, compatibility DLL, browser, or display-mode switching. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <time.h>
#include "native32.h"
#include "win32hle.h"
#include "present/present.h"
#include "present/present_int.h"

static struct { const char *name; recomp_func_t fn; uint32_t va; } methods[512];
static int method_count;
void (*hle_dd_primary_hook)(void);
uint32_t (*hle_dd_qi_hook)(const uint8_t *);
uint32_t (*hle_dd_surface_qi_hook)(uint32_t, const uint8_t *);
static const char *evidence;
static unsigned frames;
static HWND game_window;
static uint32_t frame_palette[256];
/* Menus and still screens are composed through GDI: their colours come from the window's logical palette, not
   the DirectDraw one. 2D art modding (artmod.c) matches pixels against whichever palette made the frame. */
static uint32_t gdi_rgb[256];static int gdi_rgb_ok,frame_from_gdi;
static void note_gdi_palette(const PALETTEENTRY *e,UINT n){for(UINT i=0;i<256;i++)gdi_rgb[i]=i<n?((uint32_t)e[i].peRed<<16)|((uint32_t)e[i].peGreen<<8)|e[i].peBlue:0;gdi_rgb_ok=n>0;}
static int frame_fading;
/* A menu fade scales the composed colours, so no pixel matches its palette colour until it ends. */
int gnome_frame_fading(void){return frame_from_gdi&&frame_fading;}
int gnome_frame_palette(uint32_t out[256]){if(!frame_from_gdi||!gdi_rgb_ok)return 0;memcpy(out,gdi_rgb,sizeof gdi_rgb);return 1;}
static int in_present;
static unsigned clump_draws;
static unsigned camera_ends;
void sub_1040BD60(void);
void gnome_rw_palette(void) {
    uint32_t start=MEM32(g_esp+4),count=MEM32(g_esp+8),entries=MEM32(g_esp+12);
    sub_1040BD60();
    if(evidence){uint32_t ctx=MEM32(0x104525D4);fprintf(stderr,"[rw-palette] first=%u count=%u input=%08X result=%u driver=%08X\n",start,count,entries,g_eax,ctx?MEM32(ctx+0x278):0);
        if(entries&&count>0&&count<=256){char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\rw-palette-input.bin",evidence);FILE *f=fopen(path,"wb");if(f){fwrite((void*)(uintptr_t)entries,4,count,f);fclose(f);}}}
}
void sub_10103C7C(void);
void gnome_texture_bitmap(void) {
    uint32_t id=MEM32(g_esp+4),bm=MEM32(g_esp+8);
    if(evidence&&id>=2482&&id<=2485&&bm){int w=MEM32(bm+8),h=MEM32(bm+12);uint32_t px=MEM32(bm+32),flags=MEM32(bm+16);
        fprintf(stderr,"[rock-bitmap] id=%u bitmap=%08X %dx%d flags=%X pixels=%08X\n",id,bm,w,h,flags,px);
        if(px&&w>0&&h>0&&w<=2048&&h<=2048){char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\rock-%u.bin",evidence,id);FILE *f=fopen(path,"wb");if(f){for(int y=0;y<h;y++)fwrite((void*)(uintptr_t)(px+((flags&0x40)?y:h-1-y)*w),1,w,f);fclose(f);}}
    }
    sub_10103C7C();
    if(evidence&&id>=2482&&id<=2485&&g_eax){uint32_t r=MEM32(g_eax+0x14);if(r){fprintf(stderr,"[rock-raster] texture=%08X raster=%08X pixels=%08X %ux%ux%u pitch=%u flags=%08X\n",g_eax,r,MEM32(r),MEM32(r+4),MEM32(r+8),MEM32(r+12),MEM32(r+16),MEM32(r+40));
        if(MEM32(r)&&MEM32(r+4)==128&&MEM32(r+8)==128&&MEM32(r+12)==8&&MEM32(r+16)>=128){char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\uploaded-rock-%u.bin",evidence,id);FILE *f=fopen(path,"wb");if(f){for(int y=0;y<128;y++)fwrite((void*)(uintptr_t)(MEM32(r)+y*MEM32(r+16)),1,128,f);fclose(f);}}}}
}
static int blittrace(void);
extern unsigned gnome_present_index(void);
static int retaining_world;
void sub_1003CD49(void);
void gnome_compose_background(void) {
    if(blittrace()){uint32_t c=MEM32(0x10060428);fprintf(stderr,"[compose-bg] present=%u state=%u retain=%d ctx=%08X lock=%u bgmode=%08X/%08X/%08X dst=%08X\n",gnome_present_index(),MEM16(0x1013CF40),retaining_world,c,c?MEM32(c+0x18D0):0,c?MEM32(c+0x1418):0,c?MEM32(c+0x1410):0,c?MEM32(c+0x1414):0,MEM32(0x1013D3D8));}
    if(blittrace()&&!retaining_world&&MEM16(0x1013CF40)==3){static int n;if(n++<4){fprintf(stderr,"[compose-bg] unretained in state 3: args %08X %08X caller-fn %08X\n",MEM32(g_esp+4),MEM32(g_esp+8),g_cur_func);native32_dump_icalls(16);}}
    /* Keep the rendered world whenever the game composes its gameplay screen
       (render state 3, or 1 between frames, once a world has been rendered; NOT 4:
       the black world under PAUSE is original), not only inside RENDER's own
       SpritePaintRect: a WM_PAINT repaint (window uncovered, alt-tab back) takes
       the same compose path through BeginPaint and its background clear blanked
       the windshield for one frame (HANDOFF "black windshield"). */
    {uint32_t c=MEM32(0x10060428);
     if(!retaining_world&&!getenv("GNOME_DIAGNOSTIC_CLEAR_WORLD")&&!getenv("GNOME_DIAGNOSTIC_PAINT_CLEAR")&&camera_ends&&(MEM16(0x1013CF40)==3||MEM16(0x1013CF40)==1)&&c&&c==MEM32(0x1013D3D4)&&MEM32(c+0x1414)==MEM32(0x1013D3D8)){g_esp+=12;return;}}
    if(retaining_world){g_esp+=12;return;}
    sub_1003CD49();
}
void sub_1003913D(void);
/* 2D art modding (artmod.c) sees every bitmap the sprite engine blits. */
void sub_100441E0(void);void sub_1003FF00(void);
extern void gnome_art_blit(uint32_t dst,uint32_t bmp,int w,int h,int dx,int dy,int sx,int sy,uint32_t flags);
static void blit_args(void){gnome_art_blit(MEM32(g_esp+4),MEM32(g_esp+8),(int32_t)MEM32(g_esp+12),(int32_t)MEM32(g_esp+16),(int32_t)MEM32(g_esp+20),(int32_t)MEM32(g_esp+24),(int32_t)MEM32(g_esp+28),(int32_t)MEM32(g_esp+32),MEM32(g_esp+36));}
void gnome_blit_a(void){blit_args();sub_100441E0();}
void gnome_blit_b(void){blit_args();sub_1003FF00();}
void gnome_sprite_paint_rect(void) {
    static DWORD last;
    uint32_t ctx=MEM32(g_esp+4);int trace=evidence&&GetTickCount()-last>1500&&MEM16(0x1013CF40)==3;
    if(trace){last=GetTickCount();fprintf(stderr,"[paint-world] ctx=%08X expected=%08X lock=%u mode=%u bg=%08X bitmap=%08X renderer_bitmap=%08X\n",ctx,MEM32(0x1013D3D4),MEM32(ctx+0x18E0),MEM32(ctx+0x18D0),MEM32(ctx+0x1410),MEM32(ctx+0x1414),MEM32(0x1013D3D8));}
    int retain=!getenv("GNOME_DIAGNOSTIC_CLEAR_WORLD")&&MEM16(0x1013CF40)==3&&ctx==MEM32(0x1013D3D4)&&MEM32(ctx+0x1414)==MEM32(0x1013D3D8);
    if(blittrace())fprintf(stderr,"[paint-rect] present=%u state=%u ctx=%08X expected=%08X bitmap=%08X renderer_bitmap=%08X retain=%d\n",gnome_present_index(),MEM16(0x1013CF40),ctx,MEM32(0x1013D3D4),MEM32(ctx+0x1414),MEM32(0x1013D3D8),retain);
    if(retain)retaining_world++;
    sub_1003913D();
    if(retain)retaining_world--;
}
static void *watched_page;
static DWORD watched_protection;
static int watch_done;
int gnome_graphics_watch(EXCEPTION_POINTERS *p) {
    if(!watched_page||p->ExceptionRecord->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION||p->ExceptionRecord->NumberParameters<2||p->ExceptionRecord->ExceptionInformation[0]!=1)return 0;
    uintptr_t address=p->ExceptionRecord->ExceptionInformation[1];
    if(address<(uintptr_t)watched_page||address>=(uintptr_t)watched_page+4096)return 0;
    DWORD old;VirtualProtect(watched_page,4096,watched_protection,&old);watched_page=NULL;watch_done=1;
    fprintf(stderr,"[raster-writer] address=%p pc=%p lifted=%08X\n",(void*)address,p->ExceptionRecord->ExceptionAddress,g_cur_func);native32_dump_icalls(12);return 1;
}
void sub_1040AC50(void);
static void sync_renderer_palette(void) {
    static uint32_t previous[256];uint32_t colors[256];
    if(getenv("GNOME_DIAGNOSTIC_STALE_RW_PALETTE")||MEM16(0x1013CF40)!=3)return;
    native32_system_palette(colors);if(!memcmp(previous+10,colors+10,236*4))return;
    memcpy(previous,colors,sizeof previous);PALETTEENTRY entries[236];
    for(int i=0;i<236;i++){uint32_t c=colors[i+10];entries[i].peRed=c>>16;entries[i].peGreen=c>>8;entries[i].peBlue=c;entries[i].peFlags=0;}
    uint32_t regs[]={g_eax,g_ebx,g_ecx,g_edx,g_esi,g_edi,g_ebp,g_esp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_cur_func};
    double fp[8];memcpy(fp,g_st,sizeof fp);int top=g_fp_top;uint16_t cw=g_fpu_cw;
    uint32_t args[]={10,236,(uint32_t)(uintptr_t)entries,0};native32_call_guest(0x1040BD60,4,args);
    if(evidence)fprintf(stderr,"[palette-sync] current emulated display palette -> RenderWare, result=%u\n",g_eax);
    g_eax=regs[0];g_ebx=regs[1];g_ecx=regs[2];g_edx=regs[3];g_esi=regs[4];g_edi=regs[5];g_ebp=regs[6];g_esp=regs[7];g_flag_k=regs[8];g_flag_a=regs[9];g_flag_b=regs[10];g_flag_cf=regs[11];g_cur_func=regs[12];memcpy(g_st,fp,sizeof fp);g_fp_top=top;g_fpu_cw=cw;
}
/* GNOME_TRACE_CAMERA=1: one line per RenderWare camera begin/end/show with the
   camera, render state and how much of its raster is non-zero (index 0 = black),
   to find which call sequence produces a frame. */
static int camtrace(void){static int on=-1;if(on<0)on=getenv("GNOME_TRACE_CAMERA")&&atoi(getenv("GNOME_TRACE_CAMERA"));return on;}
static void camtrace_line(const char *what,uint32_t camera){
    static DWORD t0;if(!t0)t0=GetTickCount();
    uint32_t r=camera?MEM32(camera+0xF4):0,pixels=r?MEM32(r):0;int w=r?MEM32(r+4):0,h=r?MEM32(r+8):0,pitch=r?MEM32(r+16):0;unsigned nz=0,total=0;
    int vw=camera?MEM32(camera+0x5C)-MEM32(camera+0x54):0,vh=camera?MEM32(camera+0x60)-MEM32(camera+0x58):0;if(vw>0&&vw<=w)w=vw;if(vh>0&&vh<=h)h=vh;
    /* nonzero = palette index != 0; black = the system palette's colour is black
       (a cleared raster may use a non-zero index that is black). */
    uint32_t pal[256];native32_system_palette(pal);unsigned black=0;
    if(pixels&&w>0&&h>0&&w<=2048&&h<=2048&&pitch>=w&&MEM32(r+12)==8)for(int y=0;y<h;y+=4)for(int x=0;x<w;x+=4){unsigned v=MEM8(pixels+y*pitch+x);total++;if(v)nz++;if((pal[v]&0xF8F8F8)==0)black++;}
    extern unsigned gnome_present_index(void);
    fprintf(stderr,"[cam] %lu present=%u %s camera=%08X main=%d state=%u raster=%08X pixels=%08X pitch=%d nonzero=%u/%u black=%u/%u\n",GetTickCount()-t0,gnome_present_index(),what,camera,camera==MEM32(0x1013CF58),MEM16(0x1013CF40),r,pixels,pitch,nz,total,black,total);
}
void gnome_begin_camera(void) {
    uint32_t camera=MEM32(g_esp+4);static unsigned calls;
    sync_renderer_palette();
    {extern void gnome_freecam_begin(uint32_t);gnome_freecam_begin(camera);}   /* freecam.c: photo mode / spectator, whole screen */
    {extern void gnome_widescreen_begin(uint32_t);gnome_widescreen_begin(camera);}
    {extern void gnome_replay_camera_begin(uint32_t);gnome_replay_camera_begin(camera);}   /* replay.c: kill-cam */
    if(camtrace())camtrace_line("begin-before",camera);
    sub_1040AC50();
    if(camtrace())camtrace_line("begin-after",camera);
    extern void gnome_rw_gpu_begin(uint32_t camera);gnome_rw_gpu_begin(camera);
    if(evidence&&calls++<8)fprintf(stderr,"[camera-begin] camera=%08X result=%08X state=%u error=%u/%u\n",camera,g_eax,MEM16(0x1013CF40),MEM32(0x104510A4),MEM32(0x10454ED0));
}
void sub_1040AC90(void);
void gnome_end_camera(void) {
    uint32_t camera=MEM32(g_esp+4);
    static unsigned end_calls;
    if(evidence&&end_calls++<8)fprintf(stderr,"[camera-end-call] camera=%08X state=%u\n",camera,MEM16(0x1013CF40));
    sub_1040AC90();
    {extern void gnome_replay_camera_end(uint32_t);gnome_replay_camera_end(camera);}   /* replay.c: put the live scene back */
    if(camtrace())camtrace_line("end",camera);
    extern void gnome_rw_gpu_end(void);gnome_rw_gpu_end();
    {extern void gnome_freecam_end(uint32_t);gnome_freecam_end(camera);}
    camera_ends++;
    if(getenv("GNOME_DIAGNOSTIC_WATCH")&&!watched_page&&!watch_done&&camera==MEM32(0x1013CF58)&&MEM16(0x1013CF40)==3){uint32_t raster=MEM32(camera+0xF4);if(raster&&MEM32(raster)){watched_page=(void*)(uintptr_t)((MEM32(raster)+100*MEM32(raster+16)+200)&~4095u);if(!VirtualProtect(watched_page,4096,PAGE_READONLY,&watched_protection))watched_page=NULL;}}
    static DWORD last;
    if(!evidence||!camera||GetTickCount()-last<1500)return;
    last=GetTickCount();
    uint32_t r=MEM32(camera+0xF4),pixels=r?MEM32(r):0;
    int w=r?MEM32(r+4):0,h=r?MEM32(r+8):0,pitch=r?MEM32(r+16):0;
    int vw=MEM32(camera+0x5C)-MEM32(camera+0x54),vh=MEM32(camera+0x60)-MEM32(camera+0x58);
    if(vw>0&&vw<=w)w=vw;if(vh>0&&vh<=h)h=vh;
    if(!pixels||w<1||h<1||w>2048||h>2048||pitch<w||MEM32(r+12)!=8)return;
    unsigned histogram[256]={0};uint32_t pal[256],*rgb=malloc(w*h*4);native32_system_palette(pal);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){unsigned v=MEM8(pixels+y*pitch+x);histogram[v]++;rgb[y*w+x]=pal[v];}
    char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\end-camera.bmp",evidence);present_write_bmp(path,rgb,w,h,w*4);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){unsigned v=MEM8(pixels+y*pitch+x);rgb[y*w+x]=v*0x010101;}
    _snprintf(path,sizeof path,"%s\\end-camera-indices.bmp",evidence);present_write_bmp(path,rgb,w,h,w*4);free(rgb);
    fprintf(stderr,"[end-camera] sequence=%u state=%u camera=%08X raster=%08X pixels=%08X %dx%d pitch=%d indices:",camera_ends,MEM16(0x1013CF40),camera,r,pixels,w,h,pitch);
    for(int i=0;i<256;i++)if(histogram[i])fprintf(stderr," %d:%u",i,histogram[i]);fprintf(stderr,"\n");
}
void sub_104080B0(void);
void gnome_render_clump(void) {clump_draws++;sub_104080B0();if(evidence&&clump_draws<5)fprintf(stderr,"[clump-return] result=%08X error=%u/%u\n",g_eax,MEM32(0x104510A4),MEM32(0x10454ED0));}
static HDC WINAPI game_beginpaint(HWND w,PAINTSTRUCT *p) {
    HDC dc=BeginPaint(w,p);
    if(blittrace())fprintf(stderr,"[beginpaint] present=%u state=%u rc=%ld,%ld-%ld,%ld erase=%d\n",gnome_present_index(),MEM16(0x1013CF40),p->rcPaint.left,p->rcPaint.top,p->rcPaint.right,p->rcPaint.bottom,p->fErase);
    if(dc&&getenv("NATIVE32_HEADLESS")){char cls[64];GetClassNameA(w,cls,sizeof cls);if(!strcmp(cls,"VIEW_CLASS"))SetRect(&p->rcPaint,0,0,640,480);}
    return dc;
}
static BOOL WINAPI game_client_rect(HWND w,RECT *r) {
    char cls[64];GetClassNameA(w,cls,sizeof cls);
    if(!strcmp(cls,"VIEW_CLASS")){SetRect(r,0,0,640,480);return TRUE;}
    return GetClientRect(w,r);
}
static int WINAPI game_metrics(int which) {
    if(which==SM_CXSCREEN||which==SM_CXVIRTUALSCREEN)return 640;
    if(which==SM_CYSCREEN||which==SM_CYVIRTUALSCREEN)return 480;
    return GetSystemMetrics(which);
}
static int gdi_screen_x,gdi_screen_y;   /* artmod.c: where the game drew its 640x480 screen into the GDI frame */
void gnome_art_offset(int x,int y);
static void show_bitmap(HWND hwnd,const void *px,int w,int h,int bpp,int pitch,const RGBQUAD *pal,int topdown) {
    if(w==640&&h==480)gnome_art_offset(gdi_screen_x,gdi_screen_y);
    static uint32_t *rgb;static size_t capacity;
    if(!px||w<1||h<1||w>8192||h>8192)return;
    if(capacity<(size_t)w*h){capacity=(size_t)w*h;rgb=realloc(rgb,capacity*4);if(!rgb)abort();}
    for(int y=0;y<h;y++){
        const uint8_t *row=(const uint8_t*)px+(topdown?y:h-1-y)*pitch;
        for(int x=0;x<w;x++){
            uint32_t c=0;
            if(bpp==8){RGBQUAD p=pal[row[x]];c=((uint32_t)p.rgbRed<<16)|((uint32_t)p.rgbGreen<<8)|p.rgbBlue;}
            else if(bpp==32)c=((const uint32_t*)row)[x]&0xFFFFFF;
            else if(bpp==24)c=((uint32_t)row[x*3+2]<<16)|((uint32_t)row[x*3+1]<<8)|row[x*3];
            else if(bpp==16){uint32_t v=((const uint16_t*)row)[x];c=(((v>>11)*255/31)<<16)|((((v>>5)&63)*255/63)<<8)|((v&31)*255/31);}
            rgb[y*w+x]=c;
        }
    }
    /* Photo mode / spectator (freecam.c), Original renderer: the whole-screen picture without the HUD. */
    {int gnome_freecam_present_sw(uint32_t*,int,int);int gnome_gpu_live_on(void);if(!gnome_gpu_live_on())gnome_freecam_present_sw(rgb,w,h);}
    /* GNOME_ASPECT=stretch: the picture takes the window's shape (present_fit, the mouse mapping and Hardware 3D all follow). */
    int aw=4,ah=3;{int gnome_gpu_stretch(void);RECT c;if(gnome_gpu_stretch()&&GetClientRect(hwnd,&c)&&c.right>0&&c.bottom>0){aw=c.right;ah=c.bottom;}}
    present_frame f={rgb,w,h,32,w*4,NULL,aw,ah};
    game_window=hwnd;present_show(hwnd,&f);frames++;
    if(evidence&&(frames<=3||frames==30||frames%60==0)){
        char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\frame-%u.bmp",evidence,frames);present_write_bmp(path,rgb,w,h,w*4);
        fprintf(stderr,"[frame] %u %dx%dx%d GDI-memory -> native D3D11 presenter\n",frames,w,h,bpp);
    }
}
static HWND view_from_dc(HDC dc) {
    HWND w=WindowFromDC(dc);char cls[64]={0};if(w)GetClassNameA(w,cls,sizeof cls);
    return !strcmp(cls,"VIEW_CLASS")?w:NULL;
}
static HDC composite_dc;
static void *composite_pixels;
static int composite_dirty;
static void copy_mapping(HDC target,HDC destination);
static HDC composition(HDC destination) {
    if(!composite_dc){BITMAPINFO info={0};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=640;info.bmiHeader.biHeight=-480;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        composite_dc=CreateCompatibleDC(NULL);HBITMAP bm=CreateDIBSection(composite_dc,&info,DIB_RGB_COLORS,&composite_pixels,NULL,0);if(!bm||!composite_pixels)abort();SelectObject(composite_dc,bm);}
    HPALETTE pal=GetCurrentObject(destination,OBJ_PAL);if(pal){SelectPalette(composite_dc,pal,FALSE);RealizePalette(composite_dc);}
    copy_mapping(composite_dc,destination);
    return composite_dc;
}
/* An 8-bit screen in 1997 stored palette indices: when a menu faded in with AnimatePalette, everything
   already on screen changed colour with it. The composite holds RGB, fixed when each piece is drawn,
   so a menu background drawn while the palette was still black stayed black, and only pieces drawn
   later (buttons, the bottom bar) appeared: the "missing menu graphics". index_dc keeps the palette
   index of every pixel drawn from an 8-bit palette DIB, mask_dc which pixels those are (white) as
   opposed to anything drawn with fixed colours (black). game_animate_palette recolours them. */
static HDC index_dc,mask_dc;static BYTE *index_pixels,*mask_pixels;
static HDC eight_bit_surface(BYTE **pixels,int mask){
    struct{BITMAPINFOHEADER h;RGBQUAD c[256];}info={{sizeof(BITMAPINFOHEADER),640,-480,1,8,BI_RGB,0,0,0,256,0}};
    for(int i=0;i<256;i++){BYTE v=mask?(i==1?255:0):(BYTE)i;info.c[i].rgbRed=info.c[i].rgbGreen=info.c[i].rgbBlue=v;}
    HDC dc=CreateCompatibleDC(NULL);void *bits=NULL;HBITMAP bm=CreateDIBSection(dc,(BITMAPINFO*)&info,DIB_RGB_COLORS,&bits,NULL,0);
    if(!bm||!bits)abort();SelectObject(dc,bm);memset(bits,0,640*480);*pixels=bits;return dc;
}
static void copy_mapping(HDC target,HDC destination){
    POINT point;SIZE extent;
    SetMapMode(target,GetMapMode(destination));
    if(GetWindowOrgEx(destination,&point))SetWindowOrgEx(target,point.x,point.y,NULL);
    if(GetViewportOrgEx(destination,&point))SetViewportOrgEx(target,point.x,point.y,NULL);
    if(GetWindowExtEx(destination,&extent))SetWindowExtEx(target,extent.cx,extent.cy,NULL);
    if(GetViewportExtEx(destination,&extent))SetViewportExtEx(target,extent.cx,extent.cy,NULL);
}
static void indexed_surfaces(HDC destination){
    if(!index_dc){index_dc=eight_bit_surface(&index_pixels,0);mask_dc=eight_bit_surface(&mask_pixels,1);}
    copy_mapping(index_dc,destination);copy_mapping(mask_dc,destination);
}
/* Anything drawn with fixed colours: those pixels no longer follow the palette. */
static int fadetrace(void);
static void fixed_colours(HDC destination,int x,int y,int w,int h){
    if(fadetrace())fprintf(stderr,"[fade] t=%lu fixed %dx%d\n",GetTickCount(),w,h);
    if(!index_dc)return;indexed_surfaces(destination);PatBlt(mask_dc,x,y,w,h,BLACKNESS);
}
/* A palette DIB (DIB_PAL_COLORS: its colour table holds palette indices): draw the same call again,
   with a colour table of unique greys (grey k = palette index), into the index surface. */
static void palette_indices(HDC destination,int x,int y,int w,int h,int sx,int sy,int sw,int sh,UINT start,UINT lines,const void *bits,const BITMAPINFO *info,int stretch){
    if(!bits||!info||info->bmiHeader.biBitCount!=8){fixed_colours(destination,x,y,w,h);return;}
    indexed_surfaces(destination);
    if(fadetrace())fprintf(stderr,"[fade] t=%lu indexed %dx%d\n",GetTickCount(),w,h);
    struct{BITMAPINFOHEADER h;RGBQUAD c[256];}grey={info->bmiHeader};
    int used=info->bmiHeader.biClrUsed&&info->bmiHeader.biClrUsed<=256?(int)info->bmiHeader.biClrUsed:256;
    const WORD *table=(const WORD*)((const BYTE*)info+info->bmiHeader.biSize);
    for(int i=0;i<used;i++){BYTE v=(BYTE)table[i];grey.c[i].rgbRed=grey.c[i].rgbGreen=grey.c[i].rgbBlue=v;}
    grey.h.biClrUsed=used;grey.h.biSize=sizeof(BITMAPINFOHEADER);
    if(stretch){StretchDIBits(index_dc,x,y,w,h,sx,sy,sw,sh,bits,(BITMAPINFO*)&grey,DIB_RGB_COLORS,SRCCOPY);PatBlt(mask_dc,x,y,w,h,WHITENESS);}
    else{SetDIBitsToDevice(index_dc,x,y,w,h,sx,sy,start,lines,bits,(BITMAPINFO*)&grey,DIB_RGB_COLORS);PatBlt(mask_dc,x,y,w,h,WHITENESS);}
}
static void show_composition(HWND hwnd);
static int fade_armed; /* the game just ran a palette fade (a burst of AnimatePalette steps): fade the next picture in */
static int fadetrace(void){static int on=-1;if(on<0)on=getenv("GNOME_TRACE_FADE")&&atoi(getenv("GNOME_TRACE_FADE"));return on;}
static BOOL WINAPI game_animate_palette(HPALETTE palette,UINT first,UINT count,const PALETTEENTRY *entries){
    BOOL result=AnimatePalette(palette,first,count,entries);
    {static DWORD last;static unsigned run;DWORD now=GetTickCount();run=now-last<150?run+1:1;last=now;if(run>=16)fade_armed=1;}
    if(index_dc&&composite_pixels&&game_window&&!getenv("GNOME_DIAGNOSTIC_FROZEN_PALETTE")){
        PALETTEENTRY now[256]={0};UINT n=GetPaletteEntries(palette,0,256,now);uint32_t rgb[256];note_gdi_palette(now,n);
        for(UINT i=0;i<256;i++)rgb[i]=i<n?((uint32_t)now[i].peRed<<16)|((uint32_t)now[i].peGreen<<8)|now[i].peBlue:0;
        GdiFlush();uint32_t *out=composite_pixels;unsigned changed=0;
        for(int i=0;i<640*480;i++)if(mask_pixels[i]){uint32_t c=rgb[index_pixels[i]];if((out[i]&0xFFFFFF)!=c){out[i]=c;changed++;}}
        if(changed)show_composition(game_window);
        if(fadetrace())fprintf(stderr,"[fade] t=%lu animate first=%u count=%u changed=%u e128=%06X\n",GetTickCount(),first,count,changed,rgb[128]);
    }
    return result;
}
int gnome_graphics_flush(void);
static void show_composition(HWND hwnd) {game_window=hwnd;composite_dirty=1;if(getenv("GNOME_DIAGNOSTIC_IMMEDIATE_PRESENT"))gnome_graphics_flush();}
/* Menu fade-in. In 1997 each menu screen rose out of black over about 1.2 s (measured from footage of
   the original on Windows 98: 7.4 s to 8.6 s). Here the game's palette steps all land in the same
   few milliseconds, so the screen jumped from black to full colour. Instead of re-creating the old
   palette timing, the fade is done when frames are shown: once the game has run a palette fade (a
   burst of AnimatePalette steps), the next picture shown (outside 3D play) rises from black over
   FADE_MS, as the original looked. Movies and hard cuts never run palette fades and are left alone.
   GNOME_NO_FADE=1 turns it off. */
#define FADE_MS 1200
static DWORD fade_start;static uint32_t *fade_pixels;
static int frame_black(const uint32_t *px){
    unsigned lit=0;for(int i=0;i<640*480;i+=7){uint32_t c=px[i];if(((c>>16)&255)+((c>>8)&255)+(c&255)>24&&++lit>200)return 0;}
    return 1;
}
int gnome_graphics_flush(void) {
    if(!game_window)return 0;
    /* A movie mod's picture replaces the Smacker frames the game composed (moviemod.cpp). */
    {extern int gnome_movie_active(void);extern const uint32_t *gnome_movie_picture(int*,int*,int*);
     if(gnome_movie_active()){int mw,mh,changed;const uint32_t *px=gnome_movie_picture(&mw,&mh,&changed);
      if(px){composite_dirty=0;if(!changed)return 0;show_bitmap(game_window,px,mw,mh,32,mw*4,NULL,1);return 1;}}}
    DWORD now=GetTickCount();int fading=fade_start&&now-fade_start<FADE_MS;
    /* Menus: the game only draws when something changes (0 presents a second on a still menu, which overlays
       such as Steam's report as a frozen 15 fps). In the front end and on still screens (states 0 and 4: menus, intro, pause, after a mission; 1 and 3 are mission play), show the last frame again at the display's
       rate; the swap chain waits for vblank, so this paces itself. Game timing is untouched: it is the same
       frame, presented from the game's own idle loop. GNOME_MENU_REFRESH=0 turns it off. */
    static int refresh=-1;if(refresh<0)refresh=!getenv("GNOME_MENU_REFRESH")||atoi(getenv("GNOME_MENU_REFRESH"))!=0;
    static LARGE_INTEGER freq,last;LARGE_INTEGER t;QueryPerformanceCounter(&t);if(!freq.QuadPart)QueryPerformanceFrequency(&freq);
    int repeat=!composite_dirty&&!fading&&!fade_start&&refresh&&(MEM16(0x1013CF40)==0||MEM16(0x1013CF40)==4)&&last.QuadPart&&(t.QuadPart-last.QuadPart)*1000>=freq.QuadPart*8;
    frame_from_gdi=1;
    if(repeat){show_bitmap(game_window,composite_pixels,640,480,32,640*4,NULL,1);QueryPerformanceCounter(&last);return 1;}
    if(!composite_dirty&&!fading){if(fade_start){fade_start=0;composite_dirty=1;}else return 0;}
    last=t;
    composite_dirty=0;GdiFlush();
    static int off=-1;if(off<0)off=getenv("GNOME_NO_FADE")&&atoi(getenv("GNOME_NO_FADE"));
    int black=frame_black(composite_pixels);
    if(!off&&!black&&fade_armed&&MEM16(0x1013CF40)!=3){fade_armed=0;fade_start=now?now:1;fading=1;if(fadetrace())fprintf(stderr,"[fade] t=%lu start\n",now);}
    if(fading&&MEM16(0x1013CF40)==3){fade_start=0;fading=0;}
    frame_fading=fading;
    if(fading){
        if(!fade_pixels)fade_pixels=malloc(640*480*4);
        unsigned k=(unsigned)((now-fade_start)*256u/FADE_MS);if(k>256)k=256;
        for(int i=0;i<640*480;i++){uint32_t c=((const uint32_t*)composite_pixels)[i];
            fade_pixels[i]=((((c&0xFF00FFu)*k)>>8)&0xFF00FFu)|((((c&0x00FF00u)*k)>>8)&0x00FF00u);}
        show_bitmap(game_window,fade_pixels,640,480,32,640*4,NULL,1);
    }else show_bitmap(game_window,composite_pixels,640,480,32,640*4,NULL,1);
    return 1;
}
void gnome_probe_capture(unsigned step) {
    if(!evidence||!composite_pixels)return;GdiFlush();char path[MAX_PATH];
    _snprintf(path,sizeof path,"%s\\phase-%u.bmp",evidence,step);present_write_bmp(path,composite_pixels,640,480,640*4);
    FILETIME created,exited,kernel,user;ULARGE_INTEGER k,u;
    if(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)){k.LowPart=kernel.dwLowDateTime;k.HighPart=kernel.dwHighDateTime;u.LowPart=user.dwLowDateTime;u.HighPart=user.dwHighDateTime;
        fprintf(stderr,"[probe-phase] step=%u cpu_ms=%llu render_state=%u dplayx=%p\n",step,(k.QuadPart+u.QuadPart)/10000,MEM16(0x1013CF40),GetModuleHandleA("dplayx.dll"));}
}
static void bitmap_palette(HDC dc,const BITMAPINFO *info,UINT usage,RGBQUAD out[256]) {
    memset(out,0,256*sizeof *out);
    if(usage==DIB_PAL_COLORS){
        PALETTEENTRY entries[256]={0};uint32_t fallback[256];native32_system_palette(fallback);
        UINT n=GetPaletteEntries(GetCurrentObject(dc,OBJ_PAL),0,256,entries);note_gdi_palette(entries,n);
        const WORD *indices=(const WORD*)info->bmiColors;
        for(int i=0;i<256;i++){unsigned k=indices[i];if(k>=256)continue;
            if(k<n){out[i].rgbRed=entries[k].peRed;out[i].rgbGreen=entries[k].peGreen;out[i].rgbBlue=entries[k].peBlue;}
            else{out[i].rgbRed=(BYTE)(fallback[k]>>16);out[i].rgbGreen=(BYTE)(fallback[k]>>8);out[i].rgbBlue=(BYTE)fallback[k];}
        }
    }else memcpy(out,info->bmiColors,256*sizeof *out);
}
/* GNOME_TRACE_BLIT=1: every GDI blit the game makes, with the present it feeds
   (GNOME_PRESENT_LOG numbering), the guest function making it, the render state,
   and for 8-bit DIBs how much of the blitted rectangle is palette-black. */
static int blittrace(void){static int on=-1;if(on<0)on=getenv("GNOME_TRACE_BLIT")&&atoi(getenv("GNOME_TRACE_BLIT"));return on;}
static void blittrace_dib(const char *what,HDC dc,int x,int y,int w,int h,int sx,int sy,const void *bits,const BITMAPINFO *info,UINT usage){
    extern unsigned gnome_present_index(void);
    unsigned black=0,total=0;
    if(bits&&info&&info->bmiHeader.biBitCount==8){
        RGBQUAD pal[256];bitmap_palette(dc,info,usage,pal);int iw=info->bmiHeader.biWidth,ih=abs(info->bmiHeader.biHeight),pitch=(iw+3)&~3,bottom_up=info->bmiHeader.biHeight>0;
        for(int yy=sy;yy<sy+h&&yy<ih;yy+=2)for(int xx=sx;xx<sx+w&&xx<iw;xx+=2){int row=bottom_up?ih-1-yy:yy;if(row<0)continue;RGBQUAD c=pal[((const BYTE*)bits)[row*pitch+xx]];total++;if(c.rgbRed<8&&c.rgbGreen<8&&c.rgbBlue<8)black++;}
    }
    fprintf(stderr,"[blit] tick=%lu present=%u %s thread=%lu fn=%08X state=%u camera_ends=%u dst=%d,%d %dx%d src=%d,%d bits=%p black=%u/%u",GetTickCount(),gnome_present_index(),what,GetCurrentThreadId(),g_cur_func,MEM16(0x1013CF40),camera_ends,x,y,w,h,sx,sy,bits,black,total);
    /* Full-frame blits: the guest return addresses on the stack (dwords that point
       into guest code: the EXE 0x401000-0x404FFF or a DLL 0x10001000-0x108FFFFF). */
    if(w>=640&&h>=480){fprintf(stderr," stack:");unsigned found=0;
        for(uint32_t a=g_esp;a<g_esp+0x400&&found<16;a+=4){uint32_t v=MEM32(a);if((v>=0x00401000&&v<0x00405000)||(v>=0x10001000&&v<0x10900000)){fprintf(stderr," %08X@+%X",v,a-g_esp);found++;}}}
    fputc('\n',stderr);
}
static int dib_calls;
static int WINAPI game_setdib(HDC dc,int x,int y,DWORD w,DWORD h,int sx,int sy,UINT start,UINT lines,const void *bits,const BITMAPINFO *info,UINT usage) {
    HWND hwnd=view_from_dc(dc);
    if(hwnd&&info&&info->bmiHeader.biBitCount==8&&info->bmiHeader.biWidth==640&&abs(info->bmiHeader.biHeight)==480){
        POINT destination={x,y};
        if(LPtoDP(dc,&destination,1)){extern void gnome_gpu_world_blit(int,int,int,int);gnome_gpu_world_blit(destination.x,destination.y,w,h);}
    }
    static DWORD last_source;
    if(evidence&&info&&bits&&w==576&&h==270&&info->bmiHeader.biBitCount==8&&GetTickCount()-last_source>1500){
        last_source=GetTickCount();int iw=info->bmiHeader.biWidth,ih=abs(info->bmiHeader.biHeight),pitch=(iw+3)&~3;RGBQUAD pal[256];bitmap_palette(dc,info,usage,pal);uint32_t *rgb=malloc(iw*ih*4);
        fprintf(stderr,"[source-phase] camera_ends=%u source=%p center=%u state=%u caller=%08X\n",camera_ends,bits,((const BYTE*)bits)[200*pitch+320],MEM16(0x1013CF40),g_cur_func);
        for(int yy=0;yy<ih;yy++)for(int xx=0;xx<iw;xx++){RGBQUAD c=pal[((const BYTE*)bits)[yy*pitch+xx]];rgb[yy*iw+xx]=((uint32_t)c.rgbRed<<16)|((uint32_t)c.rgbGreen<<8)|c.rgbBlue;}
        char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\source-at-blit.bmp",evidence);present_write_bmp(path,rgb,iw,ih,iw*4);free(rgb);
    }
    if(blittrace())blittrace_dib("setdib",dc,x,y,(int)w,(int)h,sx,sy,bits,info,usage);
    if(getenv("GNOME_NATIVE_PROBE")&&(dib_calls++<12||dib_calls%60==0)){POINT vo={0},wo={0};GetViewportOrgEx(dc,&vo);GetWindowOrgEx(dc,&wo);fprintf(stderr,"[setdib] hwnd=%p dc=%p input=%ldx%ld bpp=%u dst=%d,%d region=%lux%lu src=%d,%d start=%u lines=%u usage=%u origins=%ld,%ld/%ld,%ld bits=%p\n",hwnd,dc,info?info->bmiHeader.biWidth:0,info?info->bmiHeader.biHeight:0,info?info->bmiHeader.biBitCount:0,x,y,w,h,sx,sy,start,lines,usage,vo.x,vo.y,wo.x,wo.y,bits);}
    if(hwnd&&w==640&&h==480){POINT vo={0},wo={0};GetViewportOrgEx(dc,&vo);GetWindowOrgEx(dc,&wo);gdi_screen_x=x-wo.x+vo.x;gdi_screen_y=y-wo.y+vo.y;}   /* where the game's whole screen lands (1,1 for menus) */
    if(hwnd&&!in_present&&info&&bits){in_present=1;HDC target=composition(dc);int result=SetDIBitsToDevice(target,x,y,w,h,sx,sy,start,lines,bits,info,usage);
        if(usage==DIB_PAL_COLORS)palette_indices(target,x,y,(int)w,(int)h,sx,sy,0,0,start,lines,bits,info,0);else fixed_colours(target,x,y,(int)w,(int)h);
        show_composition(hwnd);in_present=0;return result;}
    return SetDIBitsToDevice(dc,x,y,w,h,sx,sy,start,lines,bits,info,usage);
}
static BOOL WINAPI game_bitblt(HDC dc,int x,int y,int w,int h,HDC source,int sx,int sy,DWORD rop) {
    HWND hwnd=view_from_dc(dc);
    if(blittrace()){extern unsigned gnome_present_index(void);fprintf(stderr,"[blit] tick=%lu present=%u bitblt fn=%08X state=%u camera_ends=%u dst=%d,%d %dx%d src=%d,%d rop=%08lX\n",GetTickCount(),gnome_present_index(),g_cur_func,MEM16(0x1013CF40),camera_ends,x,y,w,h,sx,sy,rop);}
    static int calls;if(getenv("GNOME_NATIVE_PROBE")&&calls++<12)fprintf(stderr,"[bitblt] hwnd=%p dc=%p region=%dx%d\n",hwnd,dc,w,h);
    if(hwnd&&!in_present){
        /* Compose into the frame (a HUD rectangle is often all that changed). */
        in_present=1;HDC target=composition(dc);BOOL result=BitBlt(target,x,y,w,h,source,sx,sy,rop);fixed_colours(target,x,y,w,h);show_composition(hwnd);in_present=0;return result;
    }
    return BitBlt(dc,x,y,w,h,source,sx,sy,rop);
}
static int WINAPI game_stretchdib(HDC dc,int x,int y,int w,int h,int sx,int sy,int sw,int sh,const void *bits,const BITMAPINFO *info,UINT usage,DWORD rop) {
    HWND hwnd=view_from_dc(dc);
    /* SmackBufferBlit zero-extends signed 16-bit destination coordinates.
     * The VM's centered DC needs the original negative logical positions. */
    if(g_cur_func>=0x00500000&&g_cur_func<0x00520000){if(x>=32768&&x<=65535)x=(short)x;if(y>=32768&&y<=65535)y=(short)y;{extern void gnome_movie_drew(void);gnome_movie_drew();}}
    if(blittrace())blittrace_dib("stretchdib",dc,x,y,w,h,sx,sy,bits,info,usage);
    static int calls;if(getenv("GNOME_NATIVE_PROBE")&&calls++<12)fprintf(stderr,"[stretchdib] fn=%08X hwnd=%p dc=%p input=%ldx%ld dst=%d,%d %dx%d src=%d,%d %dx%d\n",g_cur_func,hwnd,dc,info?info->bmiHeader.biWidth:0,info?info->bmiHeader.biHeight:0,x,y,w,h,sx,sy,sw,sh);
    if(hwnd&&!in_present&&info){in_present=1;
        HDC target=composition(dc);int result=StretchDIBits(target,x,y,w,h,sx,sy,sw,sh,bits,info,usage,rop);
        if(usage==DIB_PAL_COLORS&&rop==SRCCOPY)palette_indices(target,x,y,w,h,sx,sy,sw,sh,0,0,bits,info,1);else fixed_colours(target,x,y,w,h);
        show_composition(hwnd);in_present=0;return result;
    }
    return StretchDIBits(dc,x,y,w,h,sx,sy,sw,sh,bits,info,usage,rop);
}
static BOOL WINAPI game_stretchblt(HDC dc,int x,int y,int w,int h,HDC source,int sx,int sy,int sw,int sh,DWORD rop) {
    HWND hwnd=view_from_dc(dc);static unsigned calls;
    if(evidence&&calls++<16)fprintf(stderr,"[stretchblt] hwnd=%p dst=%d,%d %dx%d src=%d,%d %dx%d rop=%08lX\n",hwnd,x,y,w,h,sx,sy,sw,sh,rop);
    if(hwnd&&!in_present){in_present=1;HDC target=composition(dc);BOOL result=StretchBlt(target,x,y,w,h,source,sx,sy,sw,sh,rop);fixed_colours(target,x,y,w,h);show_composition(hwnd);in_present=0;return result;}
    return StretchBlt(dc,x,y,w,h,source,sx,sy,sw,sh,rop);
}
static uint32_t text_object; /* the type 21 text RTLIB32 0x10020C60 is drawing (gnome_text_render) */
static int WINAPI game_getdibits(HDC dc,HBITMAP bm,UINT start,UINT lines,void *bits,BITMAPINFO *info,UINT usage) {
    static unsigned calls;BITMAP source={0};GetObject(bm,sizeof source,&source);
    if(evidence&&g_cur_func>=0x10500000&&g_cur_func<0x10900000&&calls++<60)fprintf(stderr,"[texture-getdibits] fn=%08X source=%ldx%ldx%u requested=%ldx%ldx%u start=%u lines=%u bits=%p usage=%u\n",g_cur_func,source.bmWidth,source.bmHeight,source.bmBitsPixel,info?info->bmiHeader.biWidth:0,info?info->bmiHeader.biHeight:0,info?info->bmiHeader.biBitCount:0,start,lines,bits,usage);
    int result=GetDIBits(dc,bm,start,lines,bits,info,usage);
    if(text_object&&result>0&&bits&&info&&usage==DIB_PAL_COLORS&&info->bmiHeader.biBitCount==8){   /* the scoreboard's panel (killfeed.c) */
        extern void gnome_board_paint(uint32_t,uint8_t*,int,int,int,int,int,int);
        int w=info->bmiHeader.biWidth,h=info->bmiHeader.biHeight;
        gnome_board_paint(text_object,(uint8_t*)bits,w,h<0?-h:h,(w+3)&~3,h>0,(int)start,result);
    }
    return result;
}
/* Script texts (type 21: the IFF code, kill messages, briefing lines) are drawn with DrawText in
   PALETTEINDEX colours on a bitmap compatible with the screen, then read back as palette indices
   with GetDIBits (RTLIB32 0x10020C60). On the 8-bit displays of 1997 that bitmap held the indices
   themselves, so a text drawn while the screen was faded out came back with its own colours. On a
   true-colour display both steps go through the palette's current RGB, and mid-fade every entry is
   black: the text came back as index 0, transparent, and stayed invisible until it was drawn again.
   Mission start sets the IFF code during the load fade, so the code was blank until dialled.
   RTLIB32 keeps the palette it is fading toward at rt+0x31AF (PALETTEENTRY[256]); the text is drawn
   against that, and the faded entries are put back afterwards. Reached through tools/patch_lift.py. */
void sub_10020C60(void);
void gnome_text_render(void){
    uint32_t rt=MEM32(0x10054788u);HDC dc=rt?(HDC)(uintptr_t)MEM32(rt+0xBC4u):NULL;
    HPALETTE pal=dc?GetCurrentObject(dc,OBJ_PAL):NULL;PALETTEENTRY now[256],full[256];UINT n=pal?GetPaletteEntries(pal,0,256,now):0;
    int swap=0;
    if(n==256){unsigned lit=0,differ=0;
        for(int i=0;i<256;i++){uint32_t v=MEM32(rt+0x31AFu+4u*i);full[i].peRed=(BYTE)v;full[i].peGreen=(BYTE)(v>>8);full[i].peBlue=(BYTE)(v>>16);full[i].peFlags=now[i].peFlags;
            if(v&0xFFFFFF)lit++;if(memcmp(&full[i],&now[i],3))differ++;}
        swap=lit>16&&differ;                                        /* only while faded, and only to a real palette */
    }
    if(swap)SetPaletteEntries(pal,0,256,full);
    text_object=MEM32(g_esp+4);
    sub_10020C60();
    text_object=0;
    if(swap)SetPaletteEntries(pal,0,256,now);
}
/* The game's fonts (RTLIB32 CreateFontIndirectA, for every script text: menus, the score screen,
   the lobby, kill messages) ask for DEFAULT_QUALITY. On the 8-bit displays of 1997 that meant plain
   one-colour glyphs; on a true-colour display Windows smooths them (ClearType or grey), and the
   edge pixels, blends of the text colour and the cell behind it, come back from the GetDIBits
   readback above as whatever palette entry is nearest. Over black that is a darker shade; over the
   score screen's highlighted green row (red on teal-green) it is yellow and brown, so the numbers
   on the player's own row looked drawn twice. Ask for unsmoothed glyphs, as 1997 drew them.
   GNOME_TEXT_SMOOTH=1 keeps Windows' smoothing. */
static HFONT WINAPI game_createfontindirect(const LOGFONTA *lf) {
    static int smooth=-1;if(smooth<0){const char *e=getenv("GNOME_TEXT_SMOOTH");smooth=e&&atoi(e)!=0;}
    if(!lf||smooth)return CreateFontIndirectA(lf);
    LOGFONTA l=*lf;l.lfQuality=NONANTIALIASED_QUALITY;return CreateFontIndirectA(&l);
}
static LONG WINAPI game_getbitmapbits(HBITMAP bm,LONG bytes,void *bits) {
    static unsigned calls;BITMAP source={0};GetObject(bm,sizeof source,&source);
    if(evidence&&calls++<30)fprintf(stderr,"[texture-getbitmapbits] fn=%08X source=%ldx%ldx%u bytes=%ld\n",g_cur_func,source.bmWidth,source.bmHeight,source.bmBitsPixel,bytes);
    return GetBitmapBits(bm,bytes,bits);
}

/* Called before the dispatch search on every uncached indirect call: the COM
   methods live at 0x50001000 + 16*k (hle_com_vtable), so index, don't scan. */
recomp_func_t gnome_graphics_lookup(uint32_t va) {
    uint32_t k=(va-0x50001000u)/16;
    return va>=0x50001000u&&(va&15)==0&&k<(uint32_t)method_count&&methods[k].va==va?methods[k].fn:NULL;
}
void *hle_alloc(uint32_t n) { void *p=calloc(1,n); if (!p) abort(); return p; }
void hle_free(void *p) { free(p); }
uint32_t hle_guest_strdup(const char *s) { char *p=hle_alloc((uint32_t)strlen(s)+1); strcpy(p,s); return hle_va(p); }
uint32_t hle_ticks_ms(void) { return GetTickCount(); }
void hle_fatal(const char *fmt, ...) { va_list a; va_start(a,fmt);vfprintf(stderr,fmt,a);va_end(a);abort(); }
static __declspec(thread) int released;
void hle_block_begin(void) { released=mach_release(); }
void hle_block_end(void) { mach_reacquire(released); }
uint32_t hle_call_guest(uint32_t va,int n,const uint32_t *a) { native32_call_guest(va,n,a);return g_eax; }
static __declspec(thread) uint8_t scratch[65536];
static __declspec(thread) uint32_t scratch_at;
uint32_t hle_scratch_mark(void) { return scratch_at; }
uint32_t hle_scratch(uint32_t n) { n=(n+15)&~15u;if(scratch_at+n>sizeof scratch)abort();uint32_t p=hle_va(scratch+scratch_at);memset(scratch+scratch_at,0,n);scratch_at+=n;return p; }
void hle_scratch_release(uint32_t m) { scratch_at=m; }
void hle_guid_string(const uint8_t *g,char *s) { sprintf(s,"{%08X}",*(const uint32_t*)g); }
int hle_screen_desktop(int *w,int *h) { *w=GetSystemMetrics(SM_CXSCREEN);*h=GetSystemMetrics(SM_CYSCREEN);return 1; }
void hle_set_screen_size(int w,int h) { (void)w;(void)h; }
uint32_t hle_d3d_query(const uint8_t *iid) { (void)iid;return 0; }
uint32_t hle_d3d_surface_query(uint32_t s,const uint8_t *iid) { (void)s;(void)iid;return 0; }

uint32_t hle_com_vtable(const win32hle_shim *m) {
    int n=0;while(m[n].name)n++;
    uint32_t *vt=hle_alloc((n+1)*4);
    for(int i=0;i<n;i++) {
        int k=0;for(;k<method_count;k++)if(!strcmp(methods[k].name,m[i].name))break;
        if(k==method_count){if(k>=256)abort();methods[k].name=m[i].name;methods[k].fn=m[i].fn;methods[k].va=0x50001000+k*16;native32_replace(methods[k].va,methods[k].fn);method_count++;}
        vt[i]=methods[k].va;
    }
    return hle_va(vt);
}
uint32_t hle_com_vtable_ext(const win32hle_shim *a,const win32hle_shim *b) {
    int n=0,m=0;while(a[n].name)n++;while(b[m].name)m++;
    win32hle_shim *all=hle_alloc((n+m+1)*sizeof *all);memcpy(all,a,n*sizeof *all);memcpy(all+n,b,m*sizeof *all);
    uint32_t out=hle_com_vtable(all);free(all);return out;
}
uint32_t hle_com_new(uint32_t vt,uint32_t size) { uint32_t *o=hle_alloc(size<8?8:size);o[0]=vt;o[1]=1;return hle_va(o); }
void hle_com_free(uint32_t obj) { free(hle_ptr(obj)); }
void hle_com_QueryInterface(void) { uint32_t o=A32(0);if(A32(2))MEM32(A32(2))=o;MEM32(o+4)++;RET(0,3); }
void hle_com_AddRef(void) { RET(++MEM32(A32(0)+4),1); }

typedef struct dc_record { struct dc_record *next;HDC dc;HBITMAP bm,old;void *dib;uint8_t *px;int w,h,pitch,bpp,stride; } dc_record;
static dc_record *dcs;
uint32_t hle_gdi_surface_dc(uint8_t *px,int w,int h,int pitch,int bpp) {
    dc_record *d=calloc(1,sizeof *d);d->w=w;d->h=h;d->pitch=pitch;d->bpp=bpp;d->px=px;d->stride=((w*bpp+31)/32)*4;
    struct {BITMAPINFOHEADER h;RGBQUAD pal[256];} info={0};
    info.h.biSize=sizeof info.h;info.h.biWidth=w;info.h.biHeight=-h;info.h.biPlanes=1;info.h.biBitCount=(WORD)bpp;
    uint32_t pal[256];native32_system_palette(pal);
    for(int i=0;i<256;i++){info.pal[i].rgbRed=(BYTE)(pal[i]>>16);info.pal[i].rgbGreen=(BYTE)(pal[i]>>8);info.pal[i].rgbBlue=(BYTE)pal[i];}
    if(bpp==16){info.h.biCompression=BI_BITFIELDS;((DWORD*)info.pal)[0]=0xF800;((DWORD*)info.pal)[1]=0x7E0;((DWORD*)info.pal)[2]=0x1F;}
    d->dc=CreateCompatibleDC(NULL);d->bm=CreateDIBSection(d->dc,(BITMAPINFO*)&info,DIB_RGB_COLORS,&d->dib,NULL,0);d->old=SelectObject(d->dc,d->bm);
    for(int y=0;y<h;y++)memcpy((uint8_t*)d->dib+y*d->stride,px+y*pitch,w*bpp/8);
    d->next=dcs;dcs=d;return (uint32_t)(uintptr_t)d->dc;
}
void hle_gdi_release_dc(uint32_t dc) {
    dc_record **pp=&dcs;while(*pp && (uint32_t)(uintptr_t)(*pp)->dc!=dc)pp=&(*pp)->next;
    if(!*pp)return;dc_record *d=*pp;*pp=d->next;GdiFlush();
    for(int y=0;y<d->h;y++)memcpy(d->px+y*d->pitch,(uint8_t*)d->dib+y*d->stride,d->w*d->bpp/8);
    SelectObject(d->dc,d->old);DeleteObject(d->bm);DeleteDC(d->dc);free(d);
}
static BOOL CALLBACK find_window(HWND w,LPARAM unused) {
    DWORD pid;char cls[64];GetWindowThreadProcessId(w,&pid);GetClassNameA(w,cls,sizeof cls);
    if(pid==GetCurrentProcessId()&&!strcmp(cls,"VIEW_CLASS")){game_window=w;return FALSE;}return TRUE;
}
static void show_primary(void) {
    if(in_present)return;in_present=1;
    const uint8_t *px;const uint32_t *pal;int w,h,pitch,bpp;unsigned seq;
    if(hle_dd_frame(&px,&w,&h,&pitch,&bpp,&pal,&seq)) {
        frame_from_gdi=0;gnome_art_offset(0,0);
        for(int i=0;i<256;i++){uint32_t c=pal?pal[i]:0;frame_palette[i]=((c&255)<<16)|(c&0xFF00)|((c>>16)&255);}
        present_frame f={px,w,h,bpp,pitch,frame_palette,4,3};
        if(!game_window)EnumWindows(find_window,0);
        if(game_window)present_show(game_window,&f);
        frames++;
        if(evidence && (frames==1||frames==30||frames==120||frames==300)) {
            char file[MAX_PATH];_snprintf(file,sizeof file,"%s\\frame-%u.bmp",evidence,frames);
            const uint32_t *x=present_xrgb(&f);if(x)present_write_bmp(file,x,w,h,w*4);
            fprintf(stderr,"[frame] %u %dx%dx%d -> native D3D11 presenter\n",frames,w,h,bpp);
        }
    }
    in_present=0;
}
present_hooks present_title={.name="G-Nome Static Recomp",.section="display",.scale=PRESENT_SHARP,.game_keys=PRESENT_KEY_F9|PRESENT_KEY_F12};
void gnome_graphics_init(const char *out) { evidence=out;hle_dd_primary_hook=show_primary;present_dpi_aware();native32_redirect("BitBlt",game_bitblt);native32_redirect("StretchBlt",game_stretchblt);native32_redirect("StretchDIBits",game_stretchdib);native32_redirect("SetDIBitsToDevice",game_setdib);native32_redirect("GetDIBits",game_getdibits);native32_redirect("GetBitmapBits",game_getbitmapbits);native32_redirect("BeginPaint",game_beginpaint);native32_redirect("GetClientRect",game_client_rect);native32_redirect("GetSystemMetrics",game_metrics);native32_redirect("AnimatePalette",game_animate_palette);native32_redirect("CreateFontIndirectA",game_createfontindirect); }
void gnome_ddraw_create(void) { win32hle_ddraw[0].fn(); }
static void capture_dd(void *surface,int version) {
    static unsigned count;
    if(!evidence)return;
    void **vt=*(void***)surface;
    typedef HRESULT(WINAPI *lock_fn)(void*,RECT*,void*,DWORD,HANDLE);
    typedef HRESULT(WINAPI *unlock_fn)(void*,void*);
    typedef HRESULT(WINAPI *palette_fn)(void*,void**);
    typedef HRESULT(WINAPI *entries_fn)(void*,DWORD,DWORD,DWORD,PALETTEENTRY*);
    uint32_t desc[32]={0};desc[0]=version>=4?124:108;
    if(((lock_fn)vt[25])(surface,NULL,desc,1|0x10,NULL)<0)return;
    int w=desc[3],h=desc[2],pitch=desc[4],bpp=desc[21];const uint8_t *px=(const uint8_t*)(uintptr_t)desc[9];
    if(px&&w>0&&h>0&&w<=4096&&h<=4096&&bpp==8){
        uint32_t pal[256];native32_system_palette(pal);void *p=NULL;
        if(((palette_fn)vt[20])(surface,&p)>=0&&p){PALETTEENTRY e[256]={0};void **pv=*(void***)p;if(((entries_fn)pv[4])(p,0,0,256,e)>=0)for(int i=0;i<256;i++)pal[i]=((uint32_t)e[i].peRed<<16)|((uint32_t)e[i].peGreen<<8)|e[i].peBlue;typedef ULONG(WINAPI *release_fn)(void*);((release_fn)pv[2])(p);}
        uint32_t *rgb=malloc(w*h*4);for(int y=0;y<h;y++)for(int x=0;x<w;x++)rgb[y*w+x]=pal[px[y*pitch+x]];
        count++;if(count<100||count%60==0){char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\diagnostic-dd-%u.bmp",evidence,count);present_write_bmp(path,rgb,w,h,w*4);}free(rgb);
    }
    ((unlock_fn)vt[32])(surface,NULL);
}
void gnome_diagnostic_graphics(const char *out) { evidence=out;native32_on_present(capture_dd);fprintf(stderr,"[diagnostic] system DirectDraw baseline only; not the modern delivery path\n"); }
void gnome_capture_scene(void) {
    static DWORD last;
    if(!evidence||GetTickCount()-last<1000)return;
    last=GetTickCount();
    if(MEM16(0x1013CF40)!=1)return;
    uint32_t camera=MEM32(0x1013CF58);if(!camera)return;
    uint32_t raster=MEM32(camera+0xF4);if(!raster)return;
    int w=MEM32(raster+4),h=MEM32(raster+8),bpp=MEM32(raster+12),pitch=MEM32(raster+16);
    int vw=MEM32(camera+0x5C)-MEM32(camera+0x54),vh=MEM32(camera+0x60)-MEM32(camera+0x58);
    if(vw>0&&vw<=w)w=vw;if(vh>0&&vh<=h)h=vh;
    uint32_t pixels=MEM32(raster);
    uint32_t rwctx=MEM32(0x104525D4);
    fprintf(stderr,"[render-targets] begin=%08X end=%08X raster-param=%08X driver-begin=%08X dplayx=%p\n",MEM32(0x10141274),MEM32(0x10141354),MEM32(0x10141984),rwctx?MEM32(rwctx+0x34):0,GetModuleHandleA("dplayx.dll"));
    fprintf(stderr,"[scene-raster] camera=%08X raster=%08X pixels=%08X %dx%dx%d pitch=%d clump_draws=%u viewport=%d,%d,%d,%d objects=%u\n",camera,raster,pixels,w,h,bpp,pitch,clump_draws,(int)MEM32(camera+0x54),(int)MEM32(camera+0x58),(int)MEM32(camera+0x5C),(int)MEM32(camera+0x60),MEM32(0x10140268));
    if(!pixels||w<=0||h<=0||w>2048||h>2048||bpp!=8||pitch<w)return;
    uint32_t pal[256];native32_system_palette(pal);uint32_t *rgb=malloc(w*h*4);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++)rgb[y*w+x]=pal[MEM8(pixels+y*pitch+x)];
    char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\scene-raster.bmp",evidence);present_write_bmp(path,rgb,w,h,w*4);free(rgb);
    rgb=malloc(w*h*4);unsigned counts[256]={0};
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){unsigned v=MEM8(pixels+y*pitch+x);counts[v]++;rgb[y*w+x]=v*0x010101;}
    _snprintf(path,sizeof path,"%s\\scene-indices.bmp",evidence);present_write_bmp(path,rgb,w,h,w*4);free(rgb);
    fprintf(stderr,"[scene-indices]");for(int i=0;i<256;i++)if(counts[i])fprintf(stderr," %d:%u",i,counts[i]);fprintf(stderr,"\n");
}
void sub_1040ACE0(void);
void gnome_show_camera(void) {
    static unsigned calls;
    uint32_t camera=MEM32(g_esp+4);
    if(evidence&&camera&&++calls%30==1){
        for(int slot=0xF4;slot<=0xF8;slot+=4){uint32_t r=MEM32(camera+slot);if(!r)continue;
            int w=MEM32(r+4),h=MEM32(r+8),bpp=MEM32(r+12),pitch=MEM32(r+16);uint32_t pixels=MEM32(r);
            if(!pixels||w<1||h<1||w>2048||h>2048||bpp!=8||pitch<w)continue;
            uint32_t pal[256];native32_system_palette(pal);uint32_t *rgb=malloc(w*h*4);unsigned nonzero=0;
            for(int y=0;y<h;y++)for(int x=0;x<w;x++){unsigned v=MEM8(pixels+y*pitch+x);rgb[y*w+x]=pal[v];if(v)nonzero++;}
            char path[MAX_PATH];_snprintf(path,sizeof path,"%s\\camera-before-show-%X.bmp",evidence,slot);present_write_bmp(path,rgb,w,h,w*4);free(rgb);
            fprintf(stderr,"[camera-show] %u slot=%X camera=%08X raster=%08X %dx%dx%d nonzero=%u\n",calls,slot,camera,r,w,h,bpp,nonzero);
        }
    }
    if(camtrace())camtrace_line("show",camera);
    sub_1040ACE0();
}

static int portable_nanosleep(const struct timespec *ts,struct timespec *rem) { (void)rem;Sleep((DWORD)(ts->tv_sec*1000+ts->tv_nsec/1000000));return 0; }
#define nanosleep portable_nanosleep
#include "../.tools/pcrecomp/runtime/win32hle/ddraw.c"
