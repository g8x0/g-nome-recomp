#include "env.h"
/* GNOME_TRACE_FILES=1: log every file the game opens or probes, with the time
   since start, the result and the Windows error. Diagnostic only; when off it
   installs nothing. Paths are passed through unchanged (the game is English;
   native32's codepage shim is off here, so this matches the default binding). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "native32.h"
static DWORD t0;static int tracing;
void gnome_movie_opened(const char *path, HANDLE file);void gnome_movie_closed(HANDLE file);
static BOOL WINAPI game_closehandle(HANDLE h) { gnome_movie_closed(h); return CloseHandle(h); }
static HANDLE WINAPI trace_createfile(LPCSTR p, DWORD acc, DWORD sh, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl, HANDLE tmpl) {
    HANDLE h = CreateFileA(p, acc, sh, sa, disp, fl, tmpl); DWORD e = GetLastError();
    gnome_movie_opened(p, h);
    if (tracing) fprintf(stderr, "[file] t=%lu CreateFile \"%s\" access=%lX share=%lX disp=%lu -> %s err=%lu\n", GetTickCount() - t0, p ? p : "(null)", acc, sh, disp,
            h == INVALID_HANDLE_VALUE ? "FAILED" : "ok", h == INVALID_HANDLE_VALUE ? e : 0);
    SetLastError(e); return h;
}
static DWORD WINAPI trace_attributes(LPCSTR p) {
    DWORD a = GetFileAttributesA(p), e = GetLastError();
    fprintf(stderr, "[file] t=%lu GetFileAttributes \"%s\" -> %s err=%lu\n", GetTickCount() - t0, p ? p : "(null)", a == INVALID_FILE_ATTRIBUTES ? "MISSING" : "ok",
            a == INVALID_FILE_ATTRIBUTES ? e : 0);
    SetLastError(e); return a;
}
static HANDLE WINAPI trace_findfirst(LPCSTR p, LPWIN32_FIND_DATAA d) {
    HANDLE h = FindFirstFileA(p, d); DWORD e = GetLastError();
    fprintf(stderr, "[file] t=%lu FindFirstFile \"%s\" -> %s err=%lu\n", GetTickCount() - t0, p ? p : "(null)", h == INVALID_HANDLE_VALUE ? "none" : d->cFileName,
            h == INVALID_HANDLE_VALUE ? e : 0);
    SetLastError(e); return h;
}
static HFILE WINAPI trace_openfile(LPCSTR p, LPOFSTRUCT of, UINT style) {
    HFILE h = OpenFile(p, of, style); DWORD e = GetLastError();
    fprintf(stderr, "[file] t=%lu OpenFile \"%s\" style=%X -> %s err=%lu\n", GetTickCount() - t0, p ? p : "(null)", style, h == HFILE_ERROR ? "FAILED" : "ok", h == HFILE_ERROR ? e : 0);
    SetLastError(e); return h;
}
static HFILE WINAPI trace_lopen(LPCSTR p, int mode) {
    HFILE h = _lopen(p, mode); DWORD e = GetLastError();
    fprintf(stderr, "[file] t=%lu _lopen \"%s\" mode=%X -> %s err=%lu\n", GetTickCount() - t0, p ? p : "(null)", mode, h == HFILE_ERROR ? "FAILED" : "ok", h == HFILE_ERROR ? e : 0);
    SetLastError(e); return h;
}
void gnome_filetrace_init(void) {
    /* Always: CreateFileA/CloseHandle feed movie mods (moviemod.cpp). The rest only when tracing. */
    native32_redirect("CreateFileA", trace_createfile); native32_redirect("CloseHandle", game_closehandle);
    const char *e = getenv("GNOME_TRACE_FILES"); if (!e || !atoi(e)) return;
    t0 = GetTickCount(); tracing = 1;
    native32_redirect("GetFileAttributesA", trace_attributes);
    native32_redirect("FindFirstFileA", trace_findfirst); native32_redirect("OpenFile", trace_openfile); native32_redirect("_lopen", trace_lopen);
    fprintf(stderr, "[file] tracing file opens\n");
}
