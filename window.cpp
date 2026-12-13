#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <dwmapi.h>
#include <algorithm>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>
#include <memory>
#include <string>
#include "ui.h"
#include "window.h"

namespace window {
namespace {

using namespace Gdiplus;

class GdiGfx : public ui::Gfx {
public:
    Graphics* g = nullptr;

    void loadFonts(HINSTANCE inst) {
        for (int i = 0; i < 3; ++i) {
            HRSRC res = FindResourceW(inst, MAKEINTRESOURCEW(101 + i), MAKEINTRESOURCEW(10));  // RCDATA
            if (!res) continue;
            void* data = LockResource(LoadResource(inst, res));
            fonts_[i].reset(new PrivateFontCollection);
            INT found = 0;
            if (fonts_[i]->AddMemoryFont(data, (INT)SizeofResource(inst, res)) == Ok)
                fonts_[i]->GetFamilies(1, &family_[i], &found);
            loaded_[i] = found == 1;
        }
    }
    void save() override { states_.push_back(g->Save()); }
    void restore() override {
        if (states_.empty()) return;
        g->Restore(states_.back());
        states_.pop_back();
    }
    void translate(float x, float y) override { g->TranslateTransform(x, y); }
    void scale(float s) override { g->ScaleTransform(s, s); }
    void clip(float x, float y, float w, float h, float r) override {
        if (r <= 0) {  // a plain rectangle is much cheaper than a path
            g->SetClip(RectF(x, y, w, h), CombineModeIntersect);
            return;
        }
        std::vector<ui::Pt> p = ui::roundRect(x, y, w, h, r);
        GraphicsPath path;
        path.AddPolygon(points(p.data(), (int)p.size()), (INT)p.size());
        g->SetClip(&path, CombineModeIntersect);
    }
    void fillPoly(const ui::Pt* p, int n, ui::Color c) override {
        SolidBrush brush(color(c));
        g->FillPolygon(&brush, points(p, n), n);
    }
    void line(const ui::Pt* p, int n, float width, ui::Color c, bool closed) override {
        Pen pen(color(c), width);
        pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        if (closed) g->DrawPolygon(&pen, points(p, n), n);
        else g->DrawLines(&pen, points(p, n), n);
    }
    void text(float x, float y, const char* utf8, float size, int weight, ui::Color c) override {
        std::wstring s = wide(utf8);
        std::unique_ptr<Font> font(makeFont(size, weight));
        SolidBrush brush(color(c));
        StringFormat format(StringFormat::GenericTypographic());
        g->DrawString(s.c_str(), -1, font.get(), PointF(x, y), &format, &brush);
    }
    float textWidth(const char* utf8, float size, int weight) override {
        std::wstring s = wide(utf8);
        std::unique_ptr<Font> font(makeFont(size, weight));
        StringFormat format(StringFormat::GenericTypographic());
        format.SetFormatFlags(format.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
        RectF box;
        g->MeasureString(s.c_str(), -1, font.get(), PointF(0, 0), &format, &box);
        return box.Width;
    }
    void image(const uint32_t* px, int pw, int ph, float x, float y, float w, float h,
               float alpha) override {
        Bitmap bitmap(pw, ph, pw * 4, PixelFormat32bppPARGB, (BYTE*)px);
        ColorMatrix m = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0},
                          {0, 0, 0, alpha, 0}, {0, 0, 0, 0, 1}}};
        ImageAttributes attributes;
        if (alpha < 0.999f) attributes.SetColorMatrix(&m);  // only fades need it
        PointF corners[3] = {{x, y}, {x + w, y}, {x, y + h}};
        g->DrawImage(&bitmap, corners, 3, 0, 0, (REAL)pw, (REAL)ph, UnitPixel, &attributes);
    }

private:
    std::unique_ptr<PrivateFontCollection> fonts_[3];
    FontFamily family_[3];
    bool loaded_[3] = {};
    std::vector<GraphicsState> states_;
    std::vector<PointF> scratch_;

    const PointF* points(const ui::Pt* p, int n) {
        scratch_.resize(n);
        for (int i = 0; i < n; ++i) scratch_[i] = PointF(p[i].x, p[i].y);
        return scratch_.data();
    }
    static Color color(ui::Color c) {
        return Color((BYTE)(std::clamp(c.a, 0.f, 1.f) * 255), (BYTE)c.r, (BYTE)c.g, (BYTE)c.b);
    }
    static std::wstring wide(const char* utf8) {
        int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
        std::wstring out(n > 0 ? n : 1, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &out[0], n);
        return out;
    }
    Font* makeFont(float size, int weight) {
        int i = weight >= 800 ? 2 : weight >= 700 ? 1 : 0;
        if (loaded_[i]) {
            INT style = family_[i].IsStyleAvailable(FontStyleRegular) ? FontStyleRegular : FontStyleBold;
            return new Font(&family_[i], size, style, UnitPixel);
        }
        FontFamily fallback(L"Segoe UI");
        return new Font(&fallback, size, i ? FontStyleBold : FontStyleRegular, UnitPixel);
    }
};

struct Surface {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    void* bits = nullptr;
    int w = 0, h = 0;

    bool ensure(int nw, int nh) {
        if (nw == w && nh == h && bitmap) return true;
        release();
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = nw;
        bi.bmiHeader.biHeight = -nh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        bitmap = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dc || !bitmap) { release(); return false; }
        old = SelectObject(dc, bitmap);
        w = nw;
        h = nh;
        return true;
    }
    void release() {
        if (old) SelectObject(dc, old);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        dc = nullptr; bitmap = nullptr; old = nullptr; bits = nullptr; w = h = 0;
    }
};

enum State { HIDDEN, OPENING, SHOWN, CLOSING };

Host* gHost;
std::unique_ptr<ui::Ui> gUi;
std::unique_ptr<GdiGfx> gGfx;  // must go before GDI+ shuts down
ULONG_PTR gToken;
HWND gWnd, gOwner;
Surface gPage, gCanvas;  // the window's content, and the taller area it slides through
State gState = HIDDEN;
float gScale = 1, gNormalScale = 1;
int gW, gH;
POINT gRest;       // top-left corner when resting
POINT gRestore;    // where the window goes back to after being maximized
bool gMax = false;    // filling the screen
bool gMoved = false;  // size or place changed; the next frame applies it
int gScreenTop;    // top edge of that monitor
bool gPlaced = false, gQuitAfter = false, gTracking = false;
bool gSnapped = false;  // the page for the current slide has been drawn
double gStart, gLastFrame;
constexpr double kOpenTime = 0.42, kCloseTime = 0.28;
constexpr double kMinFrame = 0.0075;  // screens above 130 Hz skip refreshes to save CPU

double now() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / f.QuadPart;
}

bool animationsOn() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}

// Fills a monitor, leaving the taskbar free.
void fill(HMONITOR monitor) {
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    gW = mi.rcWork.right - mi.rcWork.left;
    gH = mi.rcWork.bottom - mi.rcWork.top;
    gScale = std::min(gW / ui::kWidth, gH / ui::kHeight);
    gUi->width = gW / gScale;
    gUi->height = gH / gScale;
    gUi->maximized = true;
    gRest = {mi.rcWork.left, mi.rcWork.top};
    gScreenTop = mi.rcMonitor.top;
}

void normalSize() {
    gScale = gNormalScale;
    gW = (int)std::lround(ui::kWidth * gScale);
    gH = (int)std::lround(ui::kHeight * gScale);
    gUi->width = ui::kWidth;
    gUi->height = ui::kHeight;
    gUi->maximized = false;
}

// Centre on the monitor the mouse is on, or keep where the user dragged it.
void place() {
    POINT p;
    GetCursorPos(&p);
    if (gMax) {  // stay on the same monitor, unless it has been unplugged
        HMONITOR same = MonitorFromPoint(gRest, MONITOR_DEFAULTTONULL);
        fill(same ? same : MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST));
        return;
    }
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    RECT kept = {gRest.x, gRest.y, gRest.x + gW, gRest.y + gH};
    if (gPlaced && MonitorFromRect(&kept, MONITOR_DEFAULTTONULL)) {
        GetMonitorInfoW(MonitorFromRect(&kept, MONITOR_DEFAULTTONEAREST), &mi);
    } else {
        gRest.x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - gW) / 2;
        gRest.y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - gH) / 2;
        gPlaced = true;
    }
    gScreenTop = mi.rcMonitor.top;
}

// Waits for the screen to refresh, so animation steps land evenly. Ordinary
// Windows timeouts only tick about every 16 ms and made frames arrive unevenly.
void waitForRefresh() {
    for (int i = 0; i < 4; ++i) {
        if (DwmFlush() != S_OK) break;
        if (now() - gLastFrame >= kMinFrame) return;
    }
    if (now() - gLastFrame < kMinFrame) Sleep(8);  // never spin
}

void present(Surface& surface, POINT at, int w, int h) {
    POINT src = {0, 0};
    SIZE size = {w, h};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(gWnd, nullptr, &at, &size, surface.dc, &src, 0, &blend, ULW_ALPHA);
}

void drawPage(double t) {
    Bitmap page(gW, gH, gW * 4, PixelFormat32bppPARGB, (BYTE*)gPage.bits);
    Graphics g(&page);
    g.Clear(Color(0, 0, 0, 0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.SetInterpolationMode(InterpolationModeBilinear);
    g.ScaleTransform(gScale, gScale);
    gGfx->g = &g;
    gUi->animations = animationsOn();
    gUi->draw(*gGfx, t, gScale);
    gGfx->g = nullptr;
}

void render() {
    if (!gPage.ensure(gW, gH)) return;
    gLastFrame = now();

    if (gState == SHOWN) {
        drawPage(gLastFrame);
        POINT at = gRest;
        if (!gMoved) {
            RECT r;
            GetWindowRect(gWnd, &r);
            at = {r.left, r.top};
        }
        gMoved = false;
        present(gPage, at, gW, gH);
        return;
    }

    bool opening = gState == OPENING;
    if (!gSnapped) {
        // The page is drawn once, then only moved and tilted: redrawing it at
        // every step was too slow. Opening draws it as it will look on landing,
        // so nothing jumps when it comes alive.
        drawPage(gLastFrame + (opening ? kOpenTime : 0));
        gSnapped = true;
        gStart = gLastFrame = now();
    }

    float u = (float)((now() - gStart) / (opening ? kOpenTime : kCloseTime));
    ui::Pose pose = ui::slidePose(u, opening);
    // A maximized window slides straight: tilted, it would show gaps in the
    // corners, and turning that many pixels is too slow to stay smooth.
    if (gMax) pose = {std::max(pose.drop, 0.f), 0};
    // The canvas holds the window at its steepest tilt, 8 degrees.
    int cw = gMax ? gW : gW + (int)(gH * 0.14f) + 4;
    int ch = gMax ? gH : gH + (int)(gW * 0.14f) + 4;
    if (gCanvas.ensure(cw, ch)) {
        float travel = (float)(gRest.y - gScreenTop + gH) + 100 * gScale;
        float cx = gRest.x + gW / 2.f, cy = gRest.y + gH / 2.f - pose.drop * travel;
        int left = gRest.x - (cw - gW) / 2;
        // Cut off at the top of the screen, so it never shows on a monitor above.
        int top = std::max((int)std::floor(cy - ch / 2.f), gScreenTop);
        int h = std::clamp((int)std::ceil(cy + ch / 2.f) - top, 1, ch);
        GdiFlush();
        ui::turnBlit((const uint32_t*)gPage.bits, gW, gH, (uint32_t*)gCanvas.bits, cw,
                     cw, h, cx - left, cy - top, pose.angle);
        present(gCanvas, {left, top}, cw, h);
    } else {
        u = 1;  // out of memory: skip the slide
    }

    if (u < 1) return;
    gCanvas.release();
    if (opening) {
        gState = SHOWN;
        present(gPage, gRest, gW, gH);
    } else {
        gState = HIDDEN;
        ShowWindow(gWnd, SW_HIDE);
        if (gQuitAfter) DestroyWindow(gOwner);
    }
}

void point(LPARAM lp, float& x, float& y) {
    x = GET_X_LPARAM(lp) / gScale;
    y = GET_Y_LPARAM(lp) / gScale;
}

LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    float x, y;
    bool live = gUi && gState == SHOWN;  // no input while sliding
    switch (msg) {
    case WM_MOUSEMOVE:
        if (!live) return 0;
        if (!gTracking) {
            TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, w, 0};
            gTracking = TrackMouseEvent(&tme) != FALSE;
        }
        point(lp, x, y);
        gUi->mouseMove(x, y, now());
        SetCursor(LoadCursorW(nullptr, gUi->textAt(x, y)  ? (LPCWSTR)IDC_IBEAM
                                       : gUi->hitAt(x, y) ? (LPCWSTR)IDC_HAND
                                                          : (LPCWSTR)IDC_ARROW));
        return 0;
    case WM_DISPLAYCHANGE:
        if (gMax && gUi && gState == SHOWN) {
            fill(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST));
            gMoved = true;
        }
        break;
    case WM_MOUSELEAVE:
        gTracking = false;
        if (gUi) gUi->mouseLeave();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) return TRUE;  // set in WM_MOUSEMOVE
        break;
    case WM_LBUTTONDOWN:
        if (!live) return 0;
        point(lp, x, y);
        if (!gMax && !gUi->hitAt(x, y)) {  // empty space drags the window
            ReleaseCapture();
            SendMessageW(w, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            RECT r;
            GetWindowRect(w, &r);
            gRest = {r.left, r.top};
            place();
            return 0;
        }
        SetCapture(w);
        gUi->mouseDown(x, y, now());
        return 0;
    case WM_LBUTTONUP:
        if (live) {
            point(lp, x, y);
            gUi->mouseUp(x, y, now());
        }
        if (GetCapture() == w) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        if (gUi) gUi->release();
        return 0;
    case WM_KILLFOCUS:
        if (live) gUi->blur();
        break;
    case WM_MOUSEWHEEL:
        if (live) gUi->wheel(-GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 139);
        return 0;
    case WM_MOUSEHWHEEL:
        if (live) gUi->wheel(GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 139);
        return 0;
    case WM_CHAR:
        if (live) gUi->typed((unsigned)wp);
        return 0;
    case WM_KEYDOWN:
        if (!live) return 0;
        if (wp == VK_ESCAPE) gUi->escape();
        if (wp == VK_LEFT || wp == VK_DOWN) gUi->arrow(-1, GetKeyState(VK_SHIFT) < 0);
        if (wp == VK_RIGHT || wp == VK_UP) gUi->arrow(1, GetKeyState(VK_SHIFT) < 0);
        return 0;
    case WM_CLOSE:  // Alt+F4 and the taskbar behave like the X button
        if (gHost) gHost->closeWindow();
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

}  // namespace

bool init(HINSTANCE inst, Host& host, float dpiScale) {
    gHost = &host;
    GdiplusStartupInput input;
    if (GdiplusStartup(&gToken, &input, nullptr) != Ok) return false;
    gGfx.reset(new GdiGfx);
    gGfx->loadFonts(inst);
    gUi.reset(new ui::Ui(host));

    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    gScale = std::min({dpiScale * 0.9f, (work.right - work.left) * 0.95f / ui::kWidth,
                       (work.bottom - work.top) * 0.95f / ui::kHeight});
    gNormalScale = gScale;
    normalSize();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"CursorTrailblazerWindow";
    RegisterClassExW(&wc);
    gWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, wc.lpszClassName, L"Crimson Trailblazer",
                           WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, 0, 0, gW, gH,
                           nullptr, nullptr, inst, nullptr);
    return gWnd != nullptr;
}

void open() {
    if (!gWnd) return;
    if (IsIconic(gWnd)) ShowWindow(gWnd, SW_RESTORE);
    if (gState == HIDDEN || gState == CLOSING) {
        if (gState == HIDDEN) place();
        gQuitAfter = false;
        gState = animationsOn() ? OPENING : SHOWN;
        gSnapped = false;
        if (gState == SHOWN) SetWindowPos(gWnd, nullptr, gRest.x, gRest.y, gW, gH, SWP_NOZORDER);
        render();  // draw before showing, so nothing flashes
        ShowWindow(gWnd, SW_SHOW);
    }
    SetForegroundWindow(gWnd);
}

void close(bool thenQuit, HWND owner) {
    gOwner = owner;
    gQuitAfter = gQuitAfter || thenQuit;
    if (gState == CLOSING) return;
    if (gState == HIDDEN || IsIconic(gWnd) || !animationsOn()) {
        gState = HIDDEN;
        ShowWindow(gWnd, SW_HIDE);
        if (gQuitAfter) DestroyWindow(owner);
        return;
    }
    RECT r;
    GetWindowRect(gWnd, &r);
    if (gState == SHOWN && !gMoved) { gRest = {r.left, r.top}; place(); }
    gMoved = false;
    gUi->mouseLeave();
    gUi->escape();
    gState = CLOSING;
    gSnapped = false;
}

HWND handle() { return gWnd; }

void minimize() { ShowWindow(gWnd, SW_MINIMIZE); }

void toggleMaximize() {
    if (!gUi || gState != SHOWN) return;
    gMax = !gMax;
    if (gMax) {
        RECT r;
        GetWindowRect(gWnd, &r);
        gRestore = {r.left, r.top};
        fill(MonitorFromWindow(gWnd, MONITOR_DEFAULTTONEAREST));
    } else {
        normalSize();
        gRest = gRestore;
        place();  // back where it was, or centred if that screen is gone
    }
    gMoved = true;
    gUi->mouseLeave();
}

void refresh() { gLastFrame = 0; }

int frame() {
    if (!gWnd || gState == HIDDEN || IsIconic(gWnd)) return -1;
    // In use or sliding: one frame per screen refresh.
    if (gState != SHOWN || GetForegroundWindow() == gWnd) {
        render();
        if (gState == HIDDEN) return -1;
        waitForRefresh();
        return 0;
    }
    // Slower in the background.
    double due = gLastFrame + 0.066 - now();
    if (due > 0.001) return (int)(due * 1000) + 1;
    render();
    return 66;
}

void shutdown() {
    if (gWnd) DestroyWindow(gWnd);
    gWnd = nullptr;
    gState = HIDDEN;
    gPage.release();
    gCanvas.release();
    gUi.reset();
    gGfx.reset();
    if (gToken) GdiplusShutdown(gToken);
    gToken = 0;
}

}  // namespace window
