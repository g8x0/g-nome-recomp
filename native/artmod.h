#pragma once
#include <stdint.h>
/* 2D art modding (artmod.c). */
int gnome_art_wanted(void);
/* At a present: clears (to key) the 2D pixels replacement pictures own; returns how many pictures to draw. */
int gnome_art_present(uint32_t *over, const uint32_t *palette, uint32_t key);
void gnome_art_draw(void);   /* draws them (after the 3D, before the 2D is presented) */
