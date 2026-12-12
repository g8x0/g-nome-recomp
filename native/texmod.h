#pragma once
#include <stdint.h>
#include "gpu3d/gpu3d.h"
/* Texture modding (texmod.c): stable texture names, export, replacement packs. */
int gnome_texmod_wanted(void); /* export on, or packs on with any replacement */
uint64_t gnome_texmod_hash(const uint8_t *px, unsigned w, unsigned h, unsigned pitch);
void gnome_texmod_dump(uint64_t hash, const uint8_t *px, unsigned w, unsigned h, unsigned pitch, const uint32_t *pal);
gpu3d_tex *gnome_texmod_replacement(uint64_t hash);
void gnome_texmod_dump_raw(const char *name, const void *data, size_t n); /* GNOME_TEXTURE_DUMP=2 only */
