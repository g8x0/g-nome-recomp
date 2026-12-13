/* Movie mods: a replacement video for one of the game's Smacker movies.
   <user data>\Movies\<NAME>.<mp4|mkv|webm|avi|wmv|mov|m4v> replaces <NAME>.SMK (DREAM, G-NOME, NEWS, WILKINS,
   CREDITS): any resolution and frame rate Windows can decode (Media Foundation; H.264/HEVC/VP9/AV1 with the
   matching Windows codecs). The game still plays its own movie underneath, so its soundtrack, length,
   skipping (Space/Esc closes the file) and what happens next are all unchanged; only the picture is
   swapped. The replacement's clock starts at the game's first drawn movie frame. Frames are decoded ahead
   on a worker thread and shown at their own timestamps; a replacement shorter than the original holds its
   last frame. The picture fits the movie band of the 640x480 screen (y 40..440) at the replacement's own
   resolution: the canvas is sized so the video lands 1:1 and the presenter scales once.
   GNOME_MOVIE_MODS=0 turns it off; GNOME_TRACE_MOVIES=1 logs. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

extern "C" const char *gnome_user_root(void);

namespace {
struct Frame { LONGLONG time; std::vector<uint32_t> px; };
struct Movie {
    HANDLE file = nullptr; std::wstring path; std::thread worker;
    std::mutex m; std::condition_variable cv; std::deque<Frame> queue; bool stop = false, ended = false;
    UINT32 w = 0, h = 0; LARGE_INTEGER start{}; bool started = false;
    Frame current; bool fresh = false;
    std::vector<uint32_t> canvas; int cw = 0, ch = 0;
};
Movie *g_movie;
std::mutex g_lock;
int tracing() { static int t = -1; if (t < 0) t = getenv("GNOME_TRACE_MOVIES") && atoi(getenv("GNOME_TRACE_MOVIES")); return t; }
int enabled() { static int e = -1; if (e < 0) e = !getenv("GNOME_MOVIE_MODS") || atoi(getenv("GNOME_MOVIE_MODS")) != 0; return e; }

void decode(Movie *mv) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    static std::once_flag once; std::call_once(once, [] { MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET); });
    IMFAttributes *attr = nullptr; IMFSourceReader *reader = nullptr; IMFMediaType *type = nullptr;
    HRESULT hr = MFCreateAttributes(&attr, 2);
    /* Advanced processing + hardware decoders: the basic processor's CPU colour conversion can't hold 60 fps at 1080p+. */
    if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(mv->path.c_str(), attr, &reader);
    if (SUCCEEDED(hr)) hr = reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(hr)) hr = reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&type);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
    if (type) { type->Release(); type = nullptr; }
    if (SUCCEEDED(hr)) hr = reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type);
    UINT32 w = 0, h = 0;
    if (SUCCEEDED(hr)) hr = MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
    if (SUCCEEDED(hr) && (w < 16 || h < 16 || w > 7680 || h > 4320)) hr = E_FAIL;
    if (FAILED(hr)) fprintf(stderr, "[movie] %ls: can't be decoded here (0x%08lX); the original plays\n", mv->path.c_str(), (unsigned long)hr);
    else { std::lock_guard<std::mutex> l(mv->m); mv->w = w; mv->h = h; }
    if (tracing() && SUCCEEDED(hr)) fprintf(stderr, "[movie] %ls %ux%u\n", mv->path.c_str(), w, h);
    while (SUCCEEDED(hr)) {
        DWORD flags = 0; LONGLONG time = 0; IMFSample *sample = nullptr;
        hr = reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &time, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) { if (sample) sample->Release(); break; }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {   /* size may change mid-stream */
            IMFMediaType *t = nullptr; if (SUCCEEDED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t))) { MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &w, &h); t->Release(); }
        }
        if (!sample) continue;
        static LONGLONG last_trace; if (tracing() && time - last_trace >= 10000000) { last_trace = time; fprintf(stderr, "[movie] decoded t=%.2fs\n", time / 1e7); }
        Frame f; f.time = time; f.px.resize((size_t)w * h);
        IMFMediaBuffer *buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
            IMF2DBuffer *b2 = nullptr; BYTE *row0 = nullptr; LONG pitch = 0;
            if (SUCCEEDED(buf->QueryInterface(IID_PPV_ARGS(&b2))) && SUCCEEDED(b2->Lock2D(&row0, &pitch))) {
                for (UINT32 y = 0; y < h; y++) memcpy(&f.px[(size_t)y * w], row0 + (LONG_PTR)y * pitch, (size_t)w * 4);
                b2->Unlock2D();
            } else {
                BYTE *data = nullptr; DWORD len = 0;
                if (SUCCEEDED(buf->Lock(&data, nullptr, &len))) { if (len >= (DWORD)w * h * 4) memcpy(f.px.data(), data, (size_t)w * h * 4); buf->Unlock(); }
            }
            if (b2) b2->Release(); buf->Release();
        }
        sample->Release();
        std::unique_lock<std::mutex> l(mv->m);
        mv->cv.wait(l, [&] { return mv->stop || mv->queue.size() < 4; });
        if (mv->stop) break;
        mv->w = w; mv->h = h; mv->queue.push_back(std::move(f));
    }
    { std::lock_guard<std::mutex> l(mv->m); mv->ended = true; }
    if (type) type->Release(); if (reader) reader->Release(); if (attr) attr->Release();
    if (SUCCEEDED(co)) CoUninitialize();
}

void finish(Movie *mv) {
    { std::lock_guard<std::mutex> l(mv->m); mv->stop = true; }
    mv->cv.notify_all(); if (mv->worker.joinable()) mv->worker.join();
    if (tracing()) fprintf(stderr, "[movie] closed %ls\n", mv->path.c_str());
    delete mv;
}
}  // namespace

/* After the game opened a file: start a replacement if it is a movie with one. */
extern "C" void gnome_movie_opened(const char *path, HANDLE file) {
    if (!enabled() || !path || file == INVALID_HANDLE_VALUE) return;
    size_t n = strlen(path); if (n < 5 || _stricmp(path + n - 4, ".smk")) return;
    const char *base = strrchr(path, '\\'); const char *slash = strrchr(path, '/'); if (slash > base) base = slash; base = base ? base + 1 : path;
    std::string name(base, strlen(base) - 4);
    const char *root = gnome_user_root(); if (!root) return;
    static const char *const exts[] = {"mp4", "mkv", "webm", "m4v", "mov", "avi", "wmv"};
    for (const char *ext : exts) {
        char p[MAX_PATH]; _snprintf(p, sizeof p, "%s\\Movies\\%s.%s", root, name.c_str(), ext); p[MAX_PATH - 1] = 0;
        if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) continue;
        wchar_t wp[MAX_PATH]; if (!MultiByteToWideChar(CP_ACP, 0, p, -1, wp, MAX_PATH)) return;
        Movie *mv = new Movie; mv->file = file; mv->path = wp;
        std::lock_guard<std::mutex> l(g_lock);
        if (g_movie) finish(g_movie);
        g_movie = mv; mv->worker = std::thread(decode, mv);
        fprintf(stderr, "[movie] %s replaced by %s\n", base, p);
        return;
    }
}

/* The game closed a handle: the movie ended or was skipped. */
extern "C" void gnome_movie_closed(HANDLE file) {
    if (!g_movie || g_movie->file != file) return;
    std::lock_guard<std::mutex> l(g_lock);
    if (g_movie && g_movie->file == file) { finish(g_movie); g_movie = nullptr; }
}

/* The game drew a Smacker frame: the replacement's clock starts with the first one. */
extern "C" void gnome_movie_drew(void) {
    Movie *mv = g_movie; if (!mv || mv->started) return;
    QueryPerformanceCounter(&mv->start); mv->started = true;
}

extern "C" int gnome_movie_active(void) { return g_movie != nullptr; }

/* The picture to show now, or null when the original should be shown. Sets *changed when it differs from the
   last call. The canvas is 4:3 (like the screen), with the movie band at y 40..440 of 480. */
extern "C" const uint32_t *gnome_movie_picture(int *w, int *h, int *changed) {
    *changed = 0;
    Movie *mv = g_movie; if (!mv) return nullptr;
    LARGE_INTEGER now, freq; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&freq);
    if (!mv->started) return nullptr;   /* until the game draws the movie's first frame */
    LONGLONG elapsed = (now.QuadPart - mv->start.QuadPart) * 10000000 / freq.QuadPart;
    UINT32 vw, vh;
    {
        std::lock_guard<std::mutex> l(mv->m);
        while (!mv->queue.empty() && (mv->queue.front().time <= elapsed || mv->current.px.empty())) {
            mv->current = std::move(mv->queue.front()); mv->queue.pop_front(); mv->fresh = true;
        }
        vw = mv->w; vh = mv->h;
    }
    mv->cv.notify_all();
    if (mv->current.px.empty() || !vw || mv->current.px.size() != (size_t)vw * vh) return nullptr;
    if (mv->fresh) {
        mv->fresh = false; *changed = 1;
        /* Band = width x width*400/640. Pick the canvas width so the video fits the band at 1:1. */
        int cw = (int)vw; if ((int)vh * 640 > cw * 400) cw = ((int)vh * 640 + 399) / 400; cw = (cw + 3) & ~3;
        int ch = cw * 3 / 4, band_y = cw * 40 / 640, band_h = cw * 400 / 640;
        if (cw != mv->cw || ch != mv->ch) { mv->cw = cw; mv->ch = ch; mv->canvas.assign((size_t)cw * ch, 0); }
        int x0 = (cw - (int)vw) / 2, y0 = band_y + (band_h - (int)vh) / 2;
        for (UINT32 y = 0; y < vh; y++) memcpy(&mv->canvas[(size_t)(y0 + y) * cw + x0], &mv->current.px[(size_t)y * vw], (size_t)vw * 4);
    }
    *w = mv->cw; *h = mv->ch;
    return mv->canvas.data();
}
