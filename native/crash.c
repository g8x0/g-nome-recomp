/* Crash capture for testers. When the game dies on an exception nothing else handled, this writes
   <user data>\Logs\crash-<time>.dmp (a minidump, about 250 KB: every thread's stack and the loaded
   modules) and crash-<time>.txt (a readable summary with the guest registers), then tells the
   player, unless the run is a hidden test. The Companion's Tools > "Make a bug report" packs these
   with the logs. abort() and CRT invalid-parameter failures take the same path.
   The dump is written from a second thread, so a stack overflow still gets one. */
#include "env.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
const char *gnome_test_env(const char *name);   /* crash.c: test switches, automated test runs only */
#include <stdlib.h>
#include <stdint.h>

extern const char *gnome_user_root(void);
extern uint32_t g_cur_func, g_eax, g_esp;

#define GN_ABORT_CODE 0xE0474E01u   /* "GN" 01: abort() or a CRT failure */

static char crash_dir[MAX_PATH];
static EXCEPTION_POINTERS *crash_info;
static DWORD crash_thread;
static volatile LONG crashing;

static DWORD WINAPI write_crash(void *unused) {
    (void)unused;
    SYSTEMTIME t; GetLocalTime(&t);
    char stem[MAX_PATH], path[MAX_PATH];
    _snprintf(stem, sizeof stem, "%s\\crash-%04u%02u%02u-%02u%02u%02u", crash_dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    stem[MAX_PATH - 1] = 0;
    EXCEPTION_RECORD *er = crash_info ? crash_info->ExceptionRecord : NULL;
    char module[MAX_PATH] = "?"; HMODULE where = NULL;
    if (er && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)er->ExceptionAddress, &where))
        GetModuleFileNameA(where, module, sizeof module);
    _snprintf(path, sizeof path, "%s.dmp", stem); path[MAX_PATH - 1] = 0;
    int dumped = 0;
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei = { crash_thread, crash_info, FALSE };
        dumped = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
            (MINIDUMP_TYPE)(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithHandleData),
            crash_info ? &mei : NULL, NULL, NULL);
        CloseHandle(f);
        if (!dumped) DeleteFileA(path);
    }
    _snprintf(path, sizeof path, "%s.txt", stem); path[MAX_PATH - 1] = 0;
    FILE *o = fopen(path, "w");
    if (o) {
        fprintf(o, "G-Nome crashed %04u-%02u-%02u %02u:%02u:%02u\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        if (er) {
            fprintf(o, "exception %08lX at %p in %s\n", er->ExceptionCode, er->ExceptionAddress, module);
            if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
                fprintf(o, "access violation: %s %p\n", er->ExceptionInformation[0] == 0 ? "read of" : er->ExceptionInformation[0] == 1 ? "write to" : "execute at", (void *)er->ExceptionInformation[1]);
        }
        fprintf(o, "game function %08X, eax %08X, esp %08X\n", g_cur_func, g_eax, g_esp);
        const char *keys[] = {"GNOME_GPU3D", "GNOME_GPU_FILTER", "GNOME_GPU_MSAA", "GNOME_GAMEPAD", "GNOME_SAVE_DIR", "PCRECOMP_DPLAY_HOST", "GNOME_UPNP"};
        for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) { const char *v = getenv(keys[i]); if (v) fprintf(o, "%s=%s\n", keys[i], v); }
        fprintf(o, "minidump: %s\n", dumped ? "written" : "could not be written");
        fclose(o);
    }
    fprintf(stderr, "[crash] %08lX at %p in %s, game function %08X; saved %s.txt%s\n", er ? er->ExceptionCode : 0, er ? er->ExceptionAddress : NULL,
            module, g_cur_func, stem, dumped ? " and .dmp" : "");
    fflush(stderr);
    return 0;
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *p) {
    if (InterlockedExchange(&crashing, 1)) return EXCEPTION_EXECUTE_HANDLER;   /* a crash while reporting one */
    crash_info = p; crash_thread = GetCurrentThreadId();
    HANDLE w = CreateThread(NULL, 0, write_crash, NULL, 0, NULL);
    if (w) { WaitForSingleObject(w, 30000); CloseHandle(w); } else write_crash(NULL);
    if (!getenv("NATIVE32_HEADLESS") && !getenv("GNOME_NATIVE_PROBE"))
        MessageBoxA(NULL, "G-Nome has crashed. Sorry!\n\nA crash report was saved. In the G-Nome launcher, open Tools and choose "
                          "\"Make a bug report\" to pack it with the logs, then send that file to the developer.",
                    "G-Nome", MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    return EXCEPTION_EXECUTE_HANDLER;   /* end the process; its exit code is the exception code */
}

static void on_abort(int sig) { (void)sig; RaiseException(GN_ABORT_CODE, EXCEPTION_NONCONTINUABLE, 0, NULL); }
static void on_invalid_parameter(const wchar_t *e, const wchar_t *f, const wchar_t *fn, unsigned line, uintptr_t r) {
    (void)e; (void)f; (void)fn; (void)line; (void)r; RaiseException(GN_ABORT_CODE, EXCEPTION_NONCONTINUABLE, 0, NULL);
}

void gnome_crash_init(void) {
    const char *root = gnome_user_root();
    if (!root) return;
    _snprintf(crash_dir, sizeof crash_dir, "%s\\Logs", root); crash_dir[MAX_PATH - 1] = 0;
    CreateDirectoryA(root, NULL); CreateDirectoryA(crash_dir, NULL);
    SetUnhandledExceptionFilter(on_crash);
    signal(SIGABRT, on_abort);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(on_invalid_parameter);
    /* GNOME_TEST_CRASH=1 crashes on purpose, a few seconds in, to test this path. */
    const char *t = gnome_test_env("GNOME_TEST_CRASH");
    if (t && *t == '1') { extern void gnome_crash_test_arm(void); gnome_crash_test_arm(); }
}

static DWORD WINAPI crash_later(void *unused) { (void)unused; Sleep(6000); *(volatile int *)(uintptr_t)8 = 1; return 0; }
void gnome_crash_test_arm(void) { HANDLE h = CreateThread(NULL, 0, crash_later, NULL, 0, NULL); if (h) CloseHandle(h); }

/* Test switches (GNOME_TEST_KILL, GNOME_TEST_PILOT_HIT, GNOME_TEST_KOTH, GNOME_TEST_CRASH, ...) force
   situations for the automated tests: kills, damage, the Citadel. They are read only when the game
   runs on a test desktop made by tools/hidden_run.py ("MickeyABC.Tests.<pid>") as an isolated probe,
   never in a normal launch, so nobody can use them to force kills in a real match. */
const char *gnome_test_env(const char *name) {
    static int allowed = -1;
    if (allowed < 0) {
        char desk[128] = {0}; DWORD n = 0;
        HDESK d = GetThreadDesktop(GetCurrentThreadId());
        allowed = getenv("GNOME_NATIVE_PROBE") && d && GetUserObjectInformationA(d, UOI_NAME, desk, sizeof desk - 1, &n)
                  && !strncmp(desk, "MickeyABC.Tests.", 16);
        if (!allowed) for (const char *const *v = (const char *const[]){"GNOME_TEST_KILL", "GNOME_TEST_PILOT_HIT", "GNOME_TEST_KOTH", "GNOME_TEST_CRASH", NULL}; *v; v++)
            if (getenv(*v)) { fprintf(stderr, "[test] %s ignored: test switches work only in automated test runs\n", *v); fflush(stderr); }
    }
    return allowed ? getenv(name) : NULL;
}
