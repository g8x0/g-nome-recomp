#include "env.h"
/* RenderWare 2 driver boundary. Capture is opt-in and never changes guest state. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "native32.h"

static FILE *trace;
static unsigned scene, polygons;
static int active;
static uint32_t textures[256];static unsigned texture_count;
static uint32_t captured_camera;
void gnome_gpu_live_begin(uint32_t);void gnome_gpu_live_end(void);int gnome_gpu_live_polygon(uint32_t);
static int readable(uint32_t address,size_t bytes) {
    MEMORY_BASIC_INFORMATION m;
    return address && VirtualQuery((void*)(uintptr_t)address,&m,sizeof m)==sizeof m &&
        m.State==MEM_COMMIT && !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)) &&
        (uintptr_t)address+bytes<=(uintptr_t)m.BaseAddress+m.RegionSize;
}
static void words(uint32_t p,unsigned count) {
    if(!readable(p,count*4)){fputs("null",trace);return;}
    fputc('[',trace);for(unsigned i=0;i<count;i++)fprintf(trace,"%s%u",i?",":"",MEM32(p+i*4));fputc(']',trace);
}
static void camera_pixels(const char *suffix) {
    uint32_t r=MEM32(captured_camera+0xF4);if(!readable(r,20))return;
    unsigned w=MEM32(captured_camera+0x5C)-MEM32(captured_camera+0x54),h=MEM32(captured_camera+0x60)-MEM32(captured_camera+0x58),pitch=MEM32(r+16),p=MEM32(r);
    if(!w||w>2048||!h||h>2048||pitch<w||!readable(p,pitch*h))return;
    char path[MAX_PATH];snprintf(path,sizeof path,"%s.%s.bin",getenv("GNOME_RW_CAPTURE"),suffix);
    FILE *f=fopen(path,"wb");if(f){for(unsigned y=0;y<h;y++)fwrite((void*)(uintptr_t)(p+y*pitch),1,w,f);fclose(f);}
}
static void capture_table(uint32_t address,const char *suffix) {
    if(!readable(address,8192))return;
    char path[MAX_PATH];snprintf(path,sizeof path,"%s.%s.bin",getenv("GNOME_RW_CAPTURE"),suffix);
    FILE *f=fopen(path,"wb");if(f){fwrite((void*)(uintptr_t)address,1,8192,f);fclose(f);}
}
void gnome_rw_gpu_begin(uint32_t camera) {
    gnome_gpu_live_begin(camera);
    if(!getenv("GNOME_RW_CAPTURE")||camera!=MEM32(0x1013CF58)||MEM16(0x1013CF40)!=3)return;
    if(++scene!=5)return;
    trace=fopen(getenv("GNOME_RW_CAPTURE"),"w");if(!trace)return;
    active=1;captured_camera=camera;fprintf(trace,"{\"kind\":\"camera\",\"address\":%u,\"words\":",camera);words(camera,192);fputs("}\n",trace);
    uint32_t pal[256];native32_system_palette(pal);fputs("{\"kind\":\"palette\",\"colors\":[",trace);
    for(int i=0;i<256;i++)fprintf(trace,"%s%u",i?",":"",pal[i]);fputs("]}\n",trace);
    uint32_t ctx=MEM32(0x104525D4);
    fprintf(trace,"{\"kind\":\"driver\",\"address\":%u,\"words\":",ctx);words(ctx,192);fputs("}\n",trace);
}
void gnome_rw_gpu_end(void) {
    gnome_gpu_live_end();
    if(!active)return;
    camera_pixels("baseline");fprintf(trace,"{\"kind\":\"end\",\"polygons\":%u}\n",polygons);fclose(trace);trace=NULL;active=0;
    fprintf(stderr,"[rw-gpu] captured frame %u, %u driver polygons\n",scene,polygons);
}
static void polygon(uint32_t function) {
    if(!active)return;
    if(!polygons){camera_pixels("under");capture_table(MEM32(0x10849290),"texture-light");capture_table(MEM32(0x1084928C),"solid-light");}
    if(polygons++>=10000)return;
    uint32_t p=MEM32(g_esp+4);if(!readable(p,0x40))return;
    unsigned n=MEM8(p+0x3A);if(n<3||n>64||!readable(p,0x3C+n*4))return;
    uint32_t material=MEM32(p);
    if(readable(material,40)){
        uint32_t t=MEM32(material+0x1C);unsigned j;
        for(j=0;j<texture_count;j++)if(textures[j]==t)break;
        if(t&&j==texture_count&&texture_count<256&&readable(t,48)){
            textures[texture_count++]=t;uint32_t r=MEM32(t+0x14);
            fprintf(trace,"{\"kind\":\"texture\",\"address\":%u,\"words\":",t);words(t,12);
            fprintf(trace,",\"raster\":%u,\"rasterWords\":",r);words(r,12);fputs("}\n",trace);
            if(readable(r,48)){unsigned h=MEM32(r+8),pitch=MEM32(r+16);
                if(h&&h<=1024&&pitch&&pitch<=4096&&readable(MEM32(r),h*pitch)){
                    char path[MAX_PATH];snprintf(path,sizeof path,"%s.texture-%08X.bin",getenv("GNOME_RW_CAPTURE"),t);
                    FILE *f=fopen(path,"wb");if(f){fwrite((void*)(uintptr_t)MEM32(r),pitch,h,f);fclose(f);}
                }
            }
        }
    }
    fprintf(trace,"{\"kind\":\"polygon\",\"function\":%u,\"address\":%u,\"arg2\":%u,\"words\":",function,p,MEM32(g_esp+8));words(p,15);
    fprintf(trace,",\"material\":%u,\"materialWords\":",material);words(material,48);
    fputs(",\"vertices\":[",trace);
    for(unsigned i=0;i<n;i++){if(i)fputc(',',trace);words(MEM32(p+0x3C+i*4),24);}
    fputs("]}\n",trace);
}
#define WRAP(va) void sub_##va(void);static void capture_##va(void){polygon(0x##va);if(gnome_gpu_live_polygon(0x##va)){g_eax=0;g_esp+=12;}else sub_##va();}
WRAP(108088D0) WRAP(1080AA60) WRAP(10809740) WRAP(1080BFA0)
WRAP(108104F0) WRAP(10817DD0) WRAP(108139E0) WRAP(10817F10)
WRAP(10808F00) WRAP(1080B3D0) WRAP(10809E60) WRAP(1080CA20)
WRAP(10810590) WRAP(10817E70) WRAP(10813A80) WRAP(10817FB0)
/* The driver's z-buffer clear, device slot +0x2C: 0x10806F30, which the 8-bit driver G-Nome uses replaces with
   0x10803810 (RWDL8D20 0x10802274). The argument is {x, y, w, h} in view pixels. RenderWare clears the rectangle a
   z-buffered clump will cover just before drawing it; the hardware renderer clears its depth there too. */
void sub_10806F30(void);void sub_10803810(void);void gnome_gpu_live_zclear(uint32_t rect);
static void zclear_10806F30(void){gnome_gpu_live_zclear(MEM32(g_esp+4));sub_10806F30();}
static void zclear_10803810(void){gnome_gpu_live_zclear(MEM32(g_esp+4));sub_10803810();}
void gnome_rw_gpu_init(void) {
    if(!getenv("GNOME_RW_CAPTURE")&&!getenv("GNOME_GPU3D"))return;
#define INSTALL(va) native32_replace(0x##va,capture_##va)
    INSTALL(108088D0);INSTALL(1080AA60);INSTALL(10809740);INSTALL(1080BFA0);
    INSTALL(108104F0);INSTALL(10817DD0);INSTALL(108139E0);INSTALL(10817F10);
    INSTALL(10808F00);INSTALL(1080B3D0);INSTALL(10809E60);INSTALL(1080CA20);
    INSTALL(10810590);INSTALL(10817E70);INSTALL(10813A80);INSTALL(10817FB0);
    native32_replace(0x10806F30,zclear_10806F30);native32_replace(0x10803810,zclear_10803810);
}
