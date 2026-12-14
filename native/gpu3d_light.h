/* Hardware 3D lighting (native/gpu3d_light.c, compiled inside build/gpu3d.c): what rw_gpu_live.c tells it. */
#pragma once
#include <stdint.h>

/* What the draws that follow are (gpu3d_light_class), for the lighting passes: */
enum { LIGHT_NONE, LIGHT_GROUND, LIGHT_OBJECT, LIGHT_GLOW };
#define LIGHT_NOFOG 4      /* or-ed in: the game didn't fog these (unlit, sprites, backdrops); no per-pixel fog either */

typedef struct {
    float cm[16];                 /* the camera's world -> view matrix, rows of 4 (camera+0xB0) */
    float vx, vy, vw, vh;         /* the 3D view in the game's 640x480 coordinates */
    float wide, wide_y;           /* Hor+ widening (rw_gpu_live.c) */
    float sun[3];                 /* towards the sun, world space (y up), unit */
    uint32_t fog_rgb;             /* the map's fog colour (the level LUT's row 0), 0x00RRGGBB */
    float fog_z0, fog_z1;         /* the game's depth cue: none at view z0, all fog at z1 */
    int fog_pixel;                /* fog per pixel (the polygons were drawn unfogged) */
    const float *casters;         /* world-space triangles (9 floats each) that cast shadows */
    int ncasters;
} gpu3d_light_scene;

int  gpu3d_light_wanted(void);                     /* any lighting option on */
int  gpu3d_light_fog_pixel(void);                  /* GNOME_FOG: per-pixel fog */
int  gpu3d_light_shadows(void);                    /* GNOME_SHADOWS */
void gpu3d_light_class(int cls);                   /* the class of the draws that follow */
void gpu3d_light_set(const gpu3d_light_scene *s);  /* this scene's camera, sun, fog and casters; NULL: no lighting */
