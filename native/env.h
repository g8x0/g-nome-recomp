/* Cached environment lookups for G-Nome's own native code.
 *
 * Measured 2026-12-12 (GNOME_PROFILE, tools/profile_report.py): the CRT's
 * getenv was 19% of all gameplay samples on the game thread, because switches
 * were read per blit, per present and per polygon, and getenv walks the
 * whole environment with a case-insensitive compare. Nothing in this program
 * changes its environment after startup (the Companion launcher and the test
 * harness set it before launch), so the first lookup snapshots it into a
 * hash table and every later lookup costs a hash and a compare.
 *
 * Include this after <stdlib.h>; it routes getenv() in that file here. The
 * pinned toolkit (.tools/pcrecomp) keeps the CRT getenv. */
#ifndef GNOME_ENV_H
#define GNOME_ENV_H
#include <stdlib.h>
#ifdef __cplusplus
extern "C"
#endif
const char *gnome_getenv(const char *name);
#define getenv(name) ((char *)gnome_getenv(name))
#endif
