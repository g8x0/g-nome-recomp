#include "env.h"
/* GNOME_PROFILE=<path prefix>: a 1 kHz sampling profiler for the game thread.
 * Every millisecond it suspends the game thread, reads its instruction pointer
 * and the lifted guest function running (g_cur_func, a plain global), and
 * counts both. At exit it writes
 *   <prefix>-host.txt   samples per host instruction address (resolve with the
 *                       linker map: tools/profile_report.py)
 *   <prefix>-guest.txt  samples per guest function VA
 * Only samples taken during gameplay (render state 1 or 3) are counted, plus
 * totals for every state. Nothing is allocated while the thread is suspended:
 * it may hold the heap lock. Diagnostic only; off unless the variable is set. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "native32.h"

enum { SLOTS = 1 << 16 };
typedef struct { uint32_t key, count; } slot;
static slot host[SLOTS], guest[SLOTS];
static unsigned total, gameplay, lost;
static unsigned by_state[8];
static volatile LONG stop;
static HANDLE sampler, target;
static const char *prefix;

static void add(slot *t, uint32_t key) {
    uint32_t h = (key * 2654435761u) >> 16;
    for (unsigned i = 0; i < SLOTS; i++, h = (h + 1) & (SLOTS - 1)) {
        if (t[h].key == key && t[h].count) { t[h].count++; return; }
        if (!t[h].count) { t[h].key = key; t[h].count = 1; return; }
    }
    lost++;
}
static void dump(const slot *t, const char *suffix);
static DWORD WINAPI sample(void *unused) {
    (void)unused;
    timeBeginPeriod(1);
    while (!stop) {
        Sleep(1);
        if (SuspendThread(target) == (DWORD)-1) break;
        CONTEXT c; c.ContextFlags = CONTEXT_CONTROL;
        BOOL ok = GetThreadContext(target, &c);
        uint32_t fn = g_cur_func;
        unsigned state = MEM16(0x1013CF40);
        ResumeThread(target);
        if (!ok) continue;
        total++; by_state[state & 7]++;
        if (state == 1 || state == 3) { gameplay++; add(host, c.Eip); add(guest, fn); }
        /* The test probe ends the process from outside: write as we go. */
        if (total % 5000 == 0) { dump(host, "host"); dump(guest, "guest"); }
    }
    timeEndPeriod(1);
    return 0;
}
static void dump(const slot *t, const char *suffix) {
    char path[MAX_PATH]; _snprintf(path, sizeof path, "%s-%s.txt", prefix, suffix); path[MAX_PATH - 1] = 0;
    FILE *f = fopen(path, "w"); if (!f) return;
    fprintf(f, "# samples total=%u gameplay=%u lost=%u states", total, gameplay, lost);
    for (int i = 0; i < 8; i++) fprintf(f, " %d:%u", i, by_state[i]);
    fprintf(f, "\n");
    for (unsigned i = 0; i < SLOTS; i++) if (t[i].count) fprintf(f, "%08X %u\n", t[i].key, t[i].count);
    fclose(f);
}
void gnome_profiler_start(HANDLE game_thread) {
    prefix = getenv("GNOME_PROFILE");
    if (!prefix || !*prefix) return;
    if (!DuplicateHandle(GetCurrentProcess(), game_thread, GetCurrentProcess(), &target,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) return;
    sampler = CreateThread(NULL, 0, sample, NULL, 0, NULL);
    if (sampler) SetThreadPriority(sampler, THREAD_PRIORITY_TIME_CRITICAL);
}
void gnome_profiler_stop(void) {
    if (!sampler) return;
    InterlockedExchange(&stop, 1); WaitForSingleObject(sampler, 2000);
    dump(host, "host"); dump(guest, "guest");
    fprintf(stderr, "[profile] %u samples, %u in gameplay, written to %s-host.txt / -guest.txt\n", total, gameplay, prefix);
}
