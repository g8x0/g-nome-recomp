/* See env.h. This file uses the CRT environment directly (no env.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

enum { SLOTS = 512 };
static struct { char *name; const char *value; } table[SLOTS];
static volatile LONG state; /* 0 not built, 1 building, 2 ready */

static unsigned hash(const char *s, size_t n) {
    unsigned h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)toupper((unsigned char)s[i])) * 16777619u;
    return h;
}
static void build(void) {
    extern char **_environ;
    for (char **e = _environ; e && *e; e++) {
        const char *eq = strchr(*e, '=');
        if (!eq || eq == *e) continue; /* "=C:=C:\..." drive entries */
        size_t n = (size_t)(eq - *e);
        unsigned h = hash(*e, n) & (SLOTS - 1);
        for (unsigned k = 0; k < SLOTS; k++, h = (h + 1) & (SLOTS - 1)) {
            if (!table[h].name) {
                char *name = malloc(n + 1);
                if (!name) return;
                memcpy(name, *e, n); name[n] = 0;
                table[h].name = name; table[h].value = eq + 1;
                break;
            }
            if (!_strnicmp(table[h].name, *e, n) && table[h].name[n] == 0) break; /* first wins, as getenv */
        }
    }
}
const char *gnome_getenv(const char *name) {
    if (state != 2) {
        if (InterlockedCompareExchange(&state, 1, 0) == 0) { build(); InterlockedExchange(&state, 2); }
        else while (state != 2) Sleep(0);
    }
    if (!name || !*name) return NULL;
    size_t n = strlen(name);
    unsigned h = hash(name, n) & (SLOTS - 1);
    for (unsigned k = 0; k < SLOTS; k++, h = (h + 1) & (SLOTS - 1)) {
        if (!table[h].name) return NULL;
        if (!_stricmp(table[h].name, name)) return table[h].value;
    }
    return NULL;
}
