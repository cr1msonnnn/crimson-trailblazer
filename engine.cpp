#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "engine.h"
#include <cstring>

namespace engine {
namespace {

HINSTANCE gInst;
float gScale = 1.f;
HANDLE gThread, gQuit;
SRWLOCK gLock = SRWLOCK_INIT;
trail::Settings gShared;  // guarded by gLock
bool gSharedPaused = false;
std::shared_ptr<const trail::Skin> gSharedSkin;

// Everything below belongs to the trail thread.
HWND gWnd;
bool gShown = false;
trail::Trail gTrail;
std::shared_ptr<const trail::Skin> gSkin;  // the skin gStamp was made from
int gStampSize = -1;
trail::Sprite gStamp;  // the skin's trail image at its on-screen size
HDC gMemDC;
HBITMAP gBitmap;
HGDIOBJ gOldBitmap;
uint32_t* gPixels;
int gBufW, gBufH;

double now() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / f.QuadPart;
}

bool ensureBuffer(int w, int h) {
    if (w <= gBufW && h <= gBufH) return true;
    int nw = (std::max(w, gBufW) + 255) & ~255, nh = (std::max(h, gBufH) + 255) & ~255;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = nw;
    bi.bmiHeader.biHeight = -nh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) return false;
    HGDIOBJ prev = SelectObject(gMemDC, bmp);
    if (gBitmap) DeleteObject(gBitmap); else gOldBitmap = prev;
    gBitmap = bmp;
    gPixels = (uint32_t*)bits;
    gBufW = nw;
    gBufH = nh;
    return true;
}

void hideOverlay() {
    if (gShown) ShowWindow(gWnd, SW_HIDE);
    gShown = false;
}

void tick() {
    AcquireSRWLockShared(&gLock);
    trail::Settings s = gShared;
    bool paused = gSharedPaused;
    std::shared_ptr<const trail::Skin> skin = gSharedSkin;
    ReleaseSRWLockShared(&gLock);

    if (skin != gSkin || s.size != gStampSize) {
        gSkin = skin;
        gStampSize = s.size;
        gStamp = skin ? trail::trim(trail::resize(skin->trail, gScale * trail::sizeScale(s.size) / skin->trail.density, 256))
                      : trail::Sprite();
    }
    const trail::Sprite* sprite = gStamp.empty() ? nullptr : &gStamp;

    double t = now();
    if (paused) {
        gTrail.pts.clear();
        hideOverlay();
        return;
    }
    CURSORINFO ci = {};
    ci.cbSize = sizeof(ci);
    if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING))
        gTrail.add((float)ci.ptScreenPos.x, (float)ci.ptScreenPos.y, t);
    gTrail.prune(t, s);
    if (!gTrail.visible(t, s)) { hideOverlay(); return; }

    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float reach = sprite ? std::max(sprite->w, sprite->h) / 2.f : trail::radiusOf(s.size) * gScale;
    gTrail.bounds(reach + 2, x0, y0, x1, y1);
    int left = std::max((int)std::floor(x0), GetSystemMetrics(SM_XVIRTUALSCREEN));
    int top = std::max((int)std::floor(y0), GetSystemMetrics(SM_YVIRTUALSCREEN));
    int right = std::min((int)std::ceil(x1), GetSystemMetrics(SM_XVIRTUALSCREEN) +
                                                 GetSystemMetrics(SM_CXVIRTUALSCREEN));
    int bottom = std::min((int)std::ceil(y1), GetSystemMetrics(SM_YVIRTUALSCREEN) +
                                                  GetSystemMetrics(SM_CYVIRTUALSCREEN));
    int w = right - left, h = bottom - top;
    if (w <= 0 || h <= 0 || !ensureBuffer(w, h)) return;

    for (int y = 0; y < h; ++y) memset(gPixels + (size_t)y * gBufW, 0, (size_t)w * 4);
    trail::Canvas canvas{gPixels, gBufW, w, h, (float)left, (float)top};
    gTrail.draw(canvas, t, s, gScale, sprite);
    GdiFlush();

    POINT dst = {left, top}, src = {0, 0};
    SIZE size = {w, h};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(gWnd, nullptr, &dst, &size, gMemDC, &src, 0, &blend, ULW_ALPHA);
    // The taskbar and many overlays are also "topmost", and whichever was raised
    // last wins, so keep moving the trail back to the front while it's visible.
    static double lastRaise = 0;
    if (!gShown || t - lastRaise > 0.05) {
        SetWindowPos(gWnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        lastRaise = t;
        gShown = true;
    }
}

DWORD WINAPI run(LPVOID) {
    HDC screen = GetDC(nullptr);
    gMemDC = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = gInst;
    wc.lpszClassName = L"CursorTrailblazerOverlay";
    RegisterClassW(&wc);
    gWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST |
                               WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                           wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1,
                           nullptr, nullptr, gInst, nullptr);

    // High-resolution timer (Windows 10 1803+), with a normal one as fallback.
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    if (!gWnd || !timer) return 1;

    HANDLE handles[2] = {gQuit, timer};
    MSG msg;
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        tick();
        LARGE_INTEGER due;
        due.QuadPart = gShown ? -80000 : -160000;  // 8 ms drawing, 16 ms idle
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        if (MsgWaitForMultipleObjects(2, handles, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0)
            break;
    }
    CloseHandle(timer);
    DestroyWindow(gWnd);
    return 0;
}

}  // namespace

bool start(HINSTANCE inst, float scale) {
    gInst = inst;
    gScale = scale;
    gQuit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    gThread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr);
    if (gThread) SetThreadPriority(gThread, THREAD_PRIORITY_ABOVE_NORMAL);
    return gThread != nullptr;
}

void set(const trail::Settings& settings, bool paused,
         std::shared_ptr<const trail::Skin> skin) {
    AcquireSRWLockExclusive(&gLock);
    gShared = settings;
    gSharedPaused = paused;
    gSharedSkin = std::move(skin);
    ReleaseSRWLockExclusive(&gLock);
}

void stop() {
    if (!gThread) return;
    SetEvent(gQuit);
    WaitForSingleObject(gThread, 1000);
    CloseHandle(gThread);
    gThread = nullptr;
}

}  // namespace engine
