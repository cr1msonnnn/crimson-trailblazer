// Crimson Trailblazer: a click-through cursor trail for Windows.
// Built twice: with the app window, and (-DTRAY_ONLY) as the tray-only edition,
// which keeps the original Cursor Trailblazer name.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include "engine.h"
#include "model.h"
#ifndef TRAY_ONLY
#include <commdlg.h>
#include "skin.h"
#include "window.h"
#endif

namespace {

constexpr UINT WM_TRAY = WM_APP + 1, WM_OPEN = WM_APP + 2, WM_IMPORT = WM_APP + 3;
enum { ID_STYLE = 100, ID_COLOR = 200, ID_LENGTH = 300, ID_SIZE = 400,
       ID_PAUSE = 500, ID_STARTUP, ID_EXIT, ID_DOT, ID_OPEN };
const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kAppName = L"CursorTrailblazer";
#ifdef TRAY_ONLY
const wchar_t* kClass = L"CursorTrailblazerTrayOnly";
const wchar_t* kTitle = L"Cursor Trailblazer";
#else
const wchar_t* kClass = L"CursorTrailblazerApp";
const wchar_t* kTitle = L"Crimson Trailblazer";
#endif

Model gModel;
HWND gWnd;  // hidden window that owns the tray icon
float gScale = 1.f;
UINT gTaskbarCreated;
wchar_t gIni[MAX_PATH];

// Reload the user's own cursor scheme from Windows settings.
void restoreCursor() { SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0); }

// A cursor from straight-alpha BGRA pixels, with the hotspot in the middle.
HCURSOR makeCursor(const uint32_t* px, int w, int h) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) return nullptr;
    memcpy(bits, px, (size_t)w * h * 4);
    static const BYTE zeros[256 * 256 / 8] = {};
    HBITMAP mask = CreateBitmap(w, h, 1, 1, zeros);
    ICONINFO ii = {FALSE, (DWORD)(w / 2), (DWORD)(h / 2), mask, color};
    HCURSOR cursor = (HCURSOR)CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return cursor;
}

HCURSOR makeDotCursor() {
    // Windows cursors top out at 256 px.
    const float radius = std::min(trail::radiusOf(gModel.s.size) * gScale * 1.15f, 126.f);
    const int n = 2 * ((int)std::ceil(radius) + 1);
    std::vector<uint32_t> px((size_t)n * n);
    trail::dot(px.data(), n, radius, gModel.s.color);
    return makeCursor(px.data(), n, n);
}

HCURSOR makeSkinCursor(const trail::Sprite& image) {
    float factor = gScale * trail::sizeScale(gModel.s.size) / image.density;
    trail::Sprite s = trail::resize(image, factor, 256);
    for (uint32_t& v : s.px) {  // back to straight alpha
        uint32_t a = v >> 24;
        if (!a) continue;
        uint32_t r = (v >> 16 & 255) * 255 / a, g = (v >> 8 & 255) * 255 / a, b = (v & 255) * 255 / a;
        v = a << 24 | r << 16 | g << 8 | b;
    }
    return makeCursor(s.px.data(), s.w, s.h);
}

// Swap the pointing cursors for the dot, or the skin's cursor. Text, resize and busy cursors are
// left alone so you can still tell what the mouse will do.
void applyCursor() {
    if (!gModel.dot || gModel.paused) {
        restoreCursor();
        return;
    }
    // Arrow, cross, up arrow, hand, help, app starting.
    const DWORD ids[] = {32512, 32515, 32516, 32649, 32651, 32650};
    for (DWORD id : ids) {
        const trail::Sprite* image = gModel.skinCursor();
        // SetSystemCursor takes ownership
        HCURSOR cursor = image ? makeSkinCursor(*image) : makeDotCursor();
        if (cursor && !SetSystemCursor(cursor, id)) DestroyCursor(cursor);
    }
}

LONG WINAPI onCrash(EXCEPTION_POINTERS*) {
    restoreCursor();
    return EXCEPTION_CONTINUE_SEARCH;
}

HICON makeIcon() {
    const int n = 32;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = n;
    bi.bmiHeader.biHeight = -n;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) return LoadIcon(nullptr, IDI_APPLICATION);
    memset(bits, 0, n * n * 4);
    trail::Canvas c{(uint32_t*)bits, n, n, n, 0, 0};
    const float* rgb = trail::kColors[gModel.s.color == trail::kRainbow ? 1 : gModel.s.color];
    trail::capsule(c, 8, 24, 9, 0.6f, 20, 12, 18, 1.f, rgb);
    HBITMAP mask = CreateBitmap(n, n, 1, 1, nullptr);
    ICONINFO ii = {TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

void updateTray(DWORD action) {
    static HICON current = nullptr;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = gWnd;
    nid.uID = 1;
    HICON icon = nullptr;
    if (action != NIM_DELETE) {
        icon = makeIcon();
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        nid.uCallbackMessage = WM_TRAY;
        nid.hIcon = icon;
        swprintf(nid.szTip, 128, L"%ls%ls", kTitle, gModel.paused ? L" (paused)" : L"");
    }
    Shell_NotifyIconW(action, &nid);
    if (current) DestroyIcon(current);
    current = icon;
}

void loadSettings() {
    wchar_t dir[MAX_PATH] = L".";
    GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH);
    swprintf(gIni, MAX_PATH, L"%ls\\CursorTrailblazer.ini", dir);
    auto read = [](const wchar_t* key, int def, int max) {
        int v = (int)GetPrivateProfileIntW(L"trail", key, def, gIni);
        return (v < 0 || v > max) ? def : v;
    };
    gModel.s.style = read(L"style", 0, 1);
    gModel.s.color = read(L"color", 0, trail::kRainbow);
    gModel.s.length = read(L"length", 1, 2);
    // "size" is the preset number that versions without exact sizes saved.
    int preset = trail::kSizePresets[read(L"size", 1, 2)];
    gModel.s.size = std::max(read(L"sizePercent", preset, trail::kMaxSize), trail::kMinSize);
    gModel.dot = read(L"dot", 1, 1) != 0;
    gModel.toTray = read(L"tray", 1, 1) != 0;
#ifndef TRAY_ONLY
    gModel.skin = skin::load();
    gModel.skinOn = gModel.skin && read(L"skin", 1, 1) != 0;
#endif
}

void saveSettings() {
    auto write = [](const wchar_t* key, int v) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%d", v);
        WritePrivateProfileStringW(L"trail", key, buf, gIni);
    };
    write(L"style", gModel.s.style);
    write(L"color", gModel.s.color);
    write(L"length", gModel.s.length);
    write(L"sizePercent", gModel.s.size);
    write(L"dot", gModel.dot);
    write(L"tray", gModel.toTray);
#ifndef TRAY_ONLY
    write(L"skin", gModel.skinOn);
#endif
}

// Changes the Windows cursor only when something about it changed.
void updateCursor(bool force) {
    static int last = -1;
    static const trail::Sprite* lastImage = nullptr;
    const trail::Sprite* image = gModel.skinCursor();
    int key = gModel.dot && !gModel.paused ? 1 + gModel.s.size * 16 + (image ? 0 : gModel.s.color) : 0;
    if (force || key != last || image != lastImage) applyCursor();
    last = key;
    lastImage = image;
}

void updateEngine() {
    engine::set(gModel.s, gModel.paused, gModel.skinOn ? gModel.skin : nullptr);
}

void applySettings() {
    saveSettings();
    updateEngine();
    updateCursor(false);
    updateTray(NIM_MODIFY);
#ifndef TRAY_ONLY
    window::refresh();
#endif
}

// The command Windows runs at sign-in. The window edition starts in the tray.
void startupCommand(wchar_t* out, size_t n) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
#ifdef TRAY_ONLY
    swprintf(out, n, L"\"%ls\"", path);
#else
    swprintf(out, n, L"\"%ls\" --tray", path);
#endif
}

bool startsWithWindows() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kAppName, RRF_RT_REG_SZ,
                        nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void writeStartup(bool enabled) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (enabled) {
        wchar_t command[MAX_PATH + 16];
        startupCommand(command, MAX_PATH + 16);
        RegSetValueExW(key, kAppName, 0, REG_SZ, (const BYTE*)command,
                       (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kAppName);
    }
    RegCloseKey(key);
}

// v0.1 registered this file without --tray; add it so sign-in stays quiet.
void upgradeStartup() {
    wchar_t value[MAX_PATH + 16], path[MAX_PATH], old[MAX_PATH + 16];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kAppName, RRF_RT_REG_SZ, nullptr, value,
                     &bytes) != ERROR_SUCCESS) return;
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    swprintf(old, MAX_PATH + 16, L"\"%ls\"", path);
    if (_wcsicmp(value, old) == 0) writeStartup(true);
}

class App : public Host {
public:
    Model& model() override { return gModel; }
    void apply() override { applySettings(); }
    void toggleStartup() override {
        writeStartup(!startsWithWindows());
        gModel.startup = startsWithWindows();
    }
    void quit() override {
#ifdef TRAY_ONLY
        DestroyWindow(gWnd);
#else
        window::close(true, gWnd);
#endif
    }
    void closeWindow() override {
#ifndef TRAY_ONLY
        window::close(!gModel.toTray, gWnd);
#endif
    }
    void minimizeWindow() override {
#ifndef TRAY_ONLY
        window::minimize();
#endif
    }
    // Opened from the message loop, not from inside the click that asked for it.
    void importSkin() override { PostMessageW(gWnd, WM_IMPORT, 0, 0); }
    void toggleMaximize() override {
#ifndef TRAY_ONLY
        window::toggleMaximize();
#endif
    }
} gApp;

#ifndef TRAY_ONLY
void chooseSkin() {
    static bool busy = false;
    if (busy) return;
    busy = true;
    wchar_t path[1024] = L"";
    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window::handle();
    dialog.lpstrFilter = L"osu! skins (*.osk)\0*.osk\0All files\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = 1024;
    dialog.lpstrTitle = L"Import an osu! skin";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) {
        std::string error;
        if (skin::import(path, error)) {
            gModel.skin = skin::load();
            gModel.skinOn = gModel.skin != nullptr;
            gModel.dot = true;  // so the skin's cursor is shown
            applySettings();
        } else {
            std::wstring text = L"That skin couldn't be imported: " +
                                std::wstring(error.begin(), error.end()) + L".";
            MessageBoxW(window::handle(), text.c_str(), kTitle, MB_OK | MB_ICONWARNING);
        }
    }
    busy = false;
}
#endif

void openWindow() {
#ifndef TRAY_ONLY
    gModel.startup = startsWithWindows();
    window::open();
#endif
}

HMENU choiceMenu(int base, const wchar_t* const* names, int count, int selected) {
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < count; ++i)
        AppendMenuW(m, MF_STRING, base + i, names[i]);
    CheckMenuRadioItem(m, base, base + count - 1, base + selected, MF_BYCOMMAND);
    return m;
}

void showMenu() {
    static const wchar_t* styles[] = {L"Glow ribbon", L"Classic dots"};
    static const wchar_t* colors[] = {L"Cyan", L"Pink", L"Gold", L"Purple", L"Green", L"Rainbow"};
    static const wchar_t* lengths[] = {L"Short", L"Medium", L"Long"};
    static const wchar_t* sizes[] = {L"Small", L"Medium", L"Large"};
    HMENU menu = CreatePopupMenu();
    auto sub = [&](const wchar_t* title, HMENU m) { AppendMenuW(menu, MF_POPUP, (UINT_PTR)m, title); };
#ifndef TRAY_ONLY
    AppendMenuW(menu, MF_STRING, ID_OPEN, L"Open");
    SetMenuDefaultItem(menu, ID_OPEN, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
#endif
    sub(L"Style", choiceMenu(ID_STYLE, styles, 2, gModel.s.style));
    sub(L"Color", choiceMenu(ID_COLOR, colors, 6, gModel.s.color));
    sub(L"Length", choiceMenu(ID_LENGTH, lengths, 3, gModel.s.length));
    int preset = -1;  // nothing ticked for a size in between
    for (int i = 0; i < 3; ++i)
        if (gModel.s.size == trail::kSizePresets[i]) preset = i;
    sub(L"Size", choiceMenu(ID_SIZE, sizes, 3, preset));
    AppendMenuW(menu, MF_STRING | (gModel.dot ? MF_CHECKED : 0), ID_DOT, L"Dot cursor");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (gModel.paused ? MF_CHECKED : 0), ID_PAUSE, L"Pause");
    AppendMenuW(menu, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), ID_STARTUP,
                L"Start with Windows");
    AppendMenuW(menu, MF_STRING, ID_EXIT, L"Exit");

    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(gWnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, p.x, p.y, 0, gWnd, nullptr);
    PostMessageW(gWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

LRESULT CALLBACK wndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (gTaskbarCreated && msg == gTaskbarCreated) { updateTray(NIM_ADD); return 0; }
    switch (msg) {
    case WM_TRAY:
#ifdef TRAY_ONLY
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP) showMenu();
#else
        if (lp == WM_LBUTTONUP) openWindow();
        else if (lp == WM_RBUTTONUP) showMenu();
#endif
        return 0;
    case WM_OPEN: openWindow(); return 0;
#ifndef TRAY_ONLY
    case WM_IMPORT: chooseSkin(); return 0;
#endif
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == ID_EXIT) { gApp.quit(); return 0; }
        if (id == ID_OPEN) { openWindow(); return 0; }
        if (id == ID_STARTUP) { gApp.toggleStartup(); return 0; }
        // Picking a built-in color or style replaces a skin's trail.
        if (id >= ID_STYLE && id < ID_LENGTH && gModel.skinTrail()) gModel.skinOn = false;
        if (id == ID_PAUSE) gModel.paused = !gModel.paused;
        else if (id == ID_DOT) gModel.dot = !gModel.dot;
        else if (id >= ID_SIZE) gModel.s.size = trail::kSizePresets[(id - ID_SIZE) % 3];
        else if (id >= ID_LENGTH) gModel.s.length = id - ID_LENGTH;
        else if (id >= ID_COLOR) gModel.s.color = id - ID_COLOR;
        else if (id >= ID_STYLE) gModel.s.style = id - ID_STYLE;
        applySettings();
        return 0;
    }
    case WM_DISPLAYCHANGE: updateCursor(true); break;
    case WM_ENDSESSION:
        if (wp) restoreCursor();
        return 0;
    case WM_DESTROY:
        restoreCursor();
        updateTray(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    bool quiet = wcsstr(args, L"--tray") != nullptr;
    CreateMutexW(nullptr, FALSE, L"Local\\CursorTrailblazerSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
#ifndef TRAY_ONLY
        if (HWND other = FindWindowW(kClass, nullptr)) {
            DWORD process = 0;
            GetWindowThreadProcessId(other, &process);
            AllowSetForegroundWindow(process);
            PostMessageW(other, WM_OPEN, 0, 0);
            return 0;
        }
#endif
        if (!quiet)
            MessageBoxW(nullptr,
                        L"A Trailblazer app is already running.\n\n"
                        L"To switch versions, exit it from its tray icon first.",
                        kTitle, MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    // Use real pixel coordinates on scaled and mixed-DPI displays.
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    using SetCtx = BOOL(WINAPI*)(HANDLE);
    auto setCtx = (SetCtx)(void*)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (!setCtx || !setCtx((HANDLE)-4)) SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    gScale = GetDeviceCaps(screen, LOGPIXELSX) / 96.f;
    ReleaseDC(nullptr, screen);

    loadSettings();
    upgradeStartup();
    gModel.startup = startsWithWindows();

    WNDCLASSW wc = {};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    gWnd = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, kAppName, WS_POPUP, 0, 0, 0, 0,
                           nullptr, nullptr, inst, nullptr);
    if (!gWnd) return 1;
    updateEngine();
    if (!engine::start(inst, gScale)) return 1;
    gTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    updateTray(NIM_ADD);
    SetUnhandledExceptionFilter(onCrash);
    updateCursor(true);  // also repairs a cursor left behind by a forced close

#ifndef TRAY_ONLY
    if (!window::init(inst, gApp, gScale)) {
        MessageBoxW(nullptr, L"The app window could not be created. The tray menu still works.",
                    kTitle, MB_OK | MB_ICONWARNING);
    } else if (!quiet) {
        openWindow();
    }
#endif

    MSG msg;
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
#ifndef TRAY_ONLY
                window::shutdown();
#endif
                engine::stop();
                return 0;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        int wait = -1;
#ifndef TRAY_ONLY
        wait = window::frame();
#endif
        // Sleeps until there is input or the next frame is due.
        MsgWaitForMultipleObjects(0, nullptr, FALSE, wait < 0 ? INFINITE : (DWORD)wait, QS_ALLINPUT);
    }
}
