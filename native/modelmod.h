#pragma once
#include <stdint.h>
#include "gpu3d/gpu3d.h"
/* Model modding (modelmod.c): export, replacement packs, scene snapshots. */
typedef void (*gnome_model_emit)(const gpu3d_vertex *v, int nv, const uint16_t *idx, int ni, const gpu3d_state *st);
typedef struct { uint32_t camera; float vx, vy, vw, vh, wide, wide_y; gnome_model_emit emit; } gnome_model_view;
int gnome_model_wanted(void);
void gnome_model_scene_begin(const uint32_t *palette, int palette_steady);
int gnome_model_polygon(uint32_t polygon, int level); /* 1: its model is replaced, do not draw it */
void gnome_model_scene_draw(const gnome_model_view *view);
gpu3d_tex *gnome_gpu_live_texture(uint32_t texture, uint64_t *name); /* rw_gpu_live.c */
