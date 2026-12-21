#include "env.h"
/* Draw distance (GNOME_VIEW_DISTANCE = percent of the game's own, 100-400; launcher: Graphics > Draw distance).
 *
 * The game sets how far the camera sees with RENDER's SetCameraClipping(near, far) at the start of a mission
 * (script 2529: far 3,000 / 5,000 / 7,000 for its own Low / Medium / High detail setting, G2117), and the
 * world's haze with SetFogDepthColor(depth, r, g, b) (script 2514, the depth from table 2512 per world).
 * Both are script commands, so they are answered here: the far plane and the haze move out together by the
 * same factor, which keeps each world's look (the haze still closes in at the edge, just further away). Near
 * stays, and the game's own setting still picks the base. Both renderers draw what RenderWare's camera
 * sees, so both follow. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "native32.h"

void sub_10109E99(void);   /* RENDER SetCameraClipping(ctx, near, far) */
void sub_1010A108(void);   /* RENDER SetFogDepthColor(ctx, depth, r, g, b) */

static int factor = -1;      /* percent */
int gnome_view_distance(void) {
    if (factor < 0) {
        const char *e = getenv("GNOME_VIEW_DISTANCE"); int f = e && *e ? atoi(e) : 100;
        factor = f < 100 ? 100 : f > 400 ? 400 : f;
        if (factor != 100) fprintf(stderr, "[view] draw distance %d%% of the game's\n", factor);
    }
    return factor;
}
static int32_t scaled(int32_t v) { return (int32_t)((int64_t)v * gnome_view_distance() / 100); }

void gn_set_camera_clipping(void) {
    int32_t far_ = (int32_t)MEM32(g_esp + 12);
    if (far_ > 0) MEM32(g_esp + 12) = (uint32_t)scaled(far_);
    sub_10109E99();
    MEM32(g_esp + 12) = (uint32_t)far_;
    static int said; if (said++ < 4) fprintf(stderr, "[view] camera far %d -> %d\n", far_, scaled(far_));
}
void gn_set_fog_depth(void) {
    int32_t depth = (int32_t)MEM32(g_esp + 8);
    if (depth > 0) MEM32(g_esp + 8) = (uint32_t)scaled(depth);
    sub_1010A108();
    MEM32(g_esp + 8) = (uint32_t)depth;
}
