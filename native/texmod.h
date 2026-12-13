#pragma once
#include <stdint.h>
#include "gpu3d/gpu3d.h"
/* Texture modding (texmod.c): stable texture names, export, replacement packs. */
int gnome_texmod_wanted(void); /* export on, or packs on with any replacement */
uint64_t gnome_texmod_hash(const uint8_t *px, unsigned w, unsigned h, unsigned pitch);
void gnome_texmod_dump(uint64_t hash, const uint8_t *px, unsigned w, unsigned h, unsigned pitch, const uint32_t *pal);
gpu3d_tex *gnome_texmod_replacement(uint64_t hash);
void gnome_texmod_dump_raw(const char *name, const void *data, size_t n); /* GNOME_TEXTURE_DUMP=2 only */
#include <wchar.h>
gpu3d_tex *gnome_texmod_load(const wchar_t *path, unsigned *w, unsigned *h); /* any image -> keyed texture (alpha < 128 a hole) */
int gnome_texmod_png(const wchar_t *path, const uint8_t *rgba, unsigned w, unsigned h);
unsigned gnome_texmod_generation(void); /* changes when replacements are reloaded */
void gnome_texmod_reload(void);
const wchar_t *gnome_texmod_replace_dir(void);
