/* True widescreen (Hor+) for Hardware 3D: more of the world at the sides, the game's 4:3 cockpit and HUD in
   the middle.

   RenderWare 2 keeps a camera's view window as reciprocals (camera+0x84 = c/width, +0x88 = c/height, c at
   0x1044A0A0; RwSetCameraViewwindow 0x1040A330 then bumps +0x214 and sets the dirty byte +0xF1 so the
   frustum is rebuilt at the next RwBeginCameraUpdate). Before the main camera begins a mission frame the
   width is made k times wider: RenderWare then culls and clips against the wider frustum and projects it
   into the same raster, squeezed by k. Hardware 3D un-squeezes x around the view's centre (rw_gpu_live.c)
   and draws into a 3D target k times wider than the 4:3 picture (gpu3d_view's Hor+). The software raster
   never leaves its bounds, so anything still drawn in software stays safe.

   The game itself keeps seeing its 4:3 view window: RwGetCameraViewwindow reports the original, so its
   own projections (target brackets, HUD) stay in the 4:3 picture they are drawn on.

   k = min(window aspect / (4:3), GNOME_WIDESCREEN), so a 4:3 window shows the original view and a 16:9
   one shows 16:9. GNOME_WIDESCREEN=0 (default) is off; e.g. 1.78 allows up to 32:18 = 16:9 * 4/3. */
#include "env.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native32.h"

float gpu3d_wide_max(void);
int gnome_gpu_live_on(void);
void sub_1040A3A0(void);

static float limit = -1;
static uint32_t wide_camera;        /* the main camera while it is widened */
static uint32_t original, widened;  /* its +0x84 as the game set it, and as widened */
static uint32_t original_y, widened_y;  /* the same for +0x88, the height */
static float scene_k = 1, scene_ky = 1;

static float allowed(void) {
    if (limit < 0) { const char *e = getenv("GNOME_WIDESCREEN"); limit = e ? (float)atof(e) : 0; if (limit < 1) limit = 0; if (limit > 3) limit = 3; }
    if (!limit || !gnome_gpu_live_on()) return 1;
    float k = gpu3d_wide_max(); if (k > limit) k = limit;
    return k > 1.01f ? k : 1;
}

static void put(uint32_t camera, uint32_t w, uint32_t h) {
    if (MEM32(camera + 0x84) == w && MEM32(camera + 0x88) == h) return;
    MEM32(camera + 0x84) = w; MEM32(camera + 0x88) = h; MEM32(camera + 0x214)++; MEM8(camera + 0xF1) = 1;
}
static uint32_t scaled(uint32_t inverse, float k) { float f; memcpy(&f, &inverse, 4); f /= k; memcpy(&inverse, &f, 4); return inverse; }

/* Called just before RwBeginCameraUpdate. */
void gnome_widescreen_begin(uint32_t camera) {
    if (!camera || camera != MEM32(0x1013CF58)) return;
    scene_k = scene_ky = 1;
    uint32_t now = MEM32(camera + 0x84), now_y = MEM32(camera + 0x88);
    if (camera != wide_camera || (now != widened && now != original) || (now_y != widened_y && now_y != original_y))
        { wide_camera = camera; original = now; original_y = now_y; widened = widened_y = 0; }
    {static int tr=-1,n;if(tr<0)tr=getenv("GNOME_TRACE_WIDE")&&atoi(getenv("GNOME_TRACE_WIDE"));
     if(tr&&MEM16(0x1013CF40)==3&&n++%60==0){uint32_t b=MEM32(camera+0x94),r=MEM32(camera+0xF4);
      fprintf(stderr,"[wide-trace] vw=%08X vh=%08X backdrop=%08X [%d %d %d %d %d] off=%d,%d rect=%d,%d,%d,%d viewport=%d,%d,%d,%d raster=[%d %d %d %d] bg=%08X ctx=%08X\n",
        MEM32(camera+0x84),MEM32(camera+0x88),b,b?MEM32(b+4):0,b?MEM32(b+8):0,b?MEM32(b+12):0,b?MEM32(b+16):0,b?MEM32(b+20):0,MEM32(camera+0xA8),MEM32(camera+0xAC),
        MEM32(camera+0x98),MEM32(camera+0x9C),MEM32(camera+0xA0),MEM32(camera+0xA4),MEM32(camera+0x54),MEM32(camera+0x58),MEM32(camera+0x5C),MEM32(camera+0x60),
        r?MEM32(r+4):0,r?MEM32(r+8):0,r?MEM32(r+12):0,r?MEM32(r+16):0,MEM32(0x10060428),MEM32(0x1013D3D4));}}
    float k = MEM16(0x1013CF40) == 3 ? allowed() : 1;
    if (k == 1) { put(camera, original, original_y); return; }
    /* Taller too, so the sides are a full-height window onto the world: the view band (271 of 480 rows)
       is un-squeezed around its centre until it reaches both the top and the bottom of the screen. */
    float ky = 1; uint32_t r = MEM32(camera + 0xF4), bm = MEM32(0x1013D3D8);
    int vh = (int)MEM32(camera + 0x60) - (int)MEM32(camera + 0x58);
    if (r && bm && vh > 16 && MEM32(r) >= MEM32(bm + 32)) {
        float top = (float)((MEM32(r) - MEM32(bm + 32)) / 640), mid = top + vh * 0.5f;
        ky = (mid > 480 - mid ? mid : 480 - mid) / (vh * 0.5f); if (ky < 1) ky = 1; if (ky > 4) ky = 4;
    }
    widened = scaled(original, k); widened_y = scaled(original_y, ky);
    put(camera, widened, widened_y); scene_k = k; scene_ky = ky;
    static float said; if (k != said) { said = k; fprintf(stderr, "[widescreen] Hor+ x%.3f, height x%.3f\n", k, ky); }
}

/* The view window the game itself set (freecam.c sizes its whole-screen view from it). */
void gnome_widescreen_game_window(uint32_t camera, uint32_t *w, uint32_t *h) {
    *w = MEM32(camera + 0x84); *h = MEM32(camera + 0x88);
    if (camera == wide_camera && widened && *w == widened && *h == widened_y) { *w = original; *h = original_y; }
}
float gnome_widescreen_k(void) { return scene_k; }
/* Menus: as wide as a mission would be now (1 when True widescreen is off or the window is 4:3). */
float gnome_widescreen_menu_k(void) { return allowed(); }
float gnome_widescreen_ky(void) { return scene_ky; }

/* RwGetCameraViewwindow: the game is always told the view window it set. */
static void get_viewwindow(void) {
    uint32_t camera = MEM32(g_esp + 4);
    int swap = camera && camera == wide_camera && widened && MEM32(camera + 0x84) == widened;
    if (swap) { MEM32(camera + 0x84) = original; MEM32(camera + 0x88) = original_y; }
    sub_1040A3A0();
    if (swap) { MEM32(camera + 0x84) = widened; MEM32(camera + 0x88) = widened_y; }
}

void gnome_widescreen_init(void) { native32_replace(0x1040A3A0, get_viewwindow); }
