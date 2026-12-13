#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>
#include <cstring>
#include "osk.h"
#include "skin.h"

namespace skin {
namespace {

const wchar_t* kFiles[] = {L"cursor.png", L"cursor@2x.png", L"cursortrail.png",
                           L"cursortrail@2x.png", L"name.txt"};

std::wstring folder() {
    wchar_t dir[MAX_PATH] = L".";
    GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH);
    return std::wstring(dir) + L"\\CursorTrailblazer\\skin";
}

std::wstring pathOf(const std::wstring& file) { return folder() + L"\\" + file; }

std::vector<uint8_t> readFile(const std::wstring& path) {
    std::vector<uint8_t> data;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return data;
    uint8_t chunk[4096];
    size_t n;
    while (data.size() <= osk::kMaxImage && (n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        data.insert(data.end(), chunk, chunk + n);
    std::fclose(f);
    return data;
}

bool writeFile(const std::wstring& path, const void* data, size_t n) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(data, 1, n, f) == n;
    return std::fclose(f) == 0 && ok;
}

// PNG bytes to premultiplied BGRA. GDI+ must be running.
bool decode(const std::vector<uint8_t>& png, trail::Sprite& out) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, png.size());
    if (!memory) return false;
    std::memcpy(GlobalLock(memory), png.data(), png.size());
    GlobalUnlock(memory);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(memory, TRUE, &stream) != S_OK) { GlobalFree(memory); return false; }
    bool ok = false;
    {
        Gdiplus::Bitmap bitmap(stream);
        int w = (int)bitmap.GetWidth(), h = (int)bitmap.GetHeight();
        Gdiplus::Rect all(0, 0, w, h);
        Gdiplus::BitmapData data;
        if (bitmap.GetLastStatus() == Gdiplus::Ok && w > 0 && h > 0 &&
            w <= (int)osk::kMaxSide && h <= (int)osk::kMaxSide &&
            bitmap.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
            out.w = w;
            out.h = h;
            out.px.resize((size_t)w * h);
            for (int y = 0; y < h; ++y) {
                const uint32_t* row = (const uint32_t*)((const uint8_t*)data.Scan0 + (ptrdiff_t)y * data.Stride);
                for (int x = 0; x < w; ++x) {
                    uint32_t v = row[x], a = v >> 24, r = (v >> 16 & 255) * a / 255,
                             g = (v >> 8 & 255) * a / 255, b = (v & 255) * a / 255;
                    out.px[(size_t)y * w + x] = a << 24 | r << 16 | g << 8 | b;
                }
            }
            bitmap.UnlockBits(&data);
            ok = true;
        }
    }
    stream->Release();
    return ok;
}

// Starts GDI+ for the lifetime of the object. Starting it twice is allowed.
struct GdiPlus {
    ULONG_PTR token = 0;
    bool ok;
    GdiPlus() {
        Gdiplus::GdiplusStartupInput input;
        ok = Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
    }
    ~GdiPlus() { if (ok) Gdiplus::GdiplusShutdown(token); }
};

std::string toUtf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

}  // namespace

bool import(const wchar_t* oskPath, std::string& error) {
    FILE* f = _wfopen(oskPath, L"rb");
    if (!f) { error = "the file could not be opened"; return false; }
    osk::Result found = osk::read(f);
    std::fclose(f);
    if (!found.error.empty()) { error = found.error; return false; }

    // Make sure Windows can decode them before replacing the earlier import.
    GdiPlus gdi;
    for (const osk::Image* image : {&found.cursor, &found.trail}) {
        trail::Sprite check;
        if (!image->file.empty() && (!gdi.ok || !decode(image->data, check))) {
            error = "an image could not be decoded";
            return false;
        }
    }

    std::wstring dir = folder();
    CreateDirectoryW(dir.substr(0, dir.rfind(L'\\')).c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    for (const wchar_t* file : kFiles) DeleteFileW(pathOf(file).c_str());
    for (const osk::Image* image : {&found.cursor, &found.trail}) {
        if (image->file.empty()) continue;
        std::wstring file(image->file.begin(), image->file.end());  // plain ASCII
        if (!writeFile(pathOf(file), image->data.data(), image->data.size())) {
            error = "the images could not be saved";
            return false;
        }
    }
    std::wstring name = oskPath;
    name = name.substr(name.find_last_of(L"\\/") + 1);
    name = name.substr(0, name.rfind(L'.'));
    std::string utf8 = toUtf8(name);
    writeFile(pathOf(L"name.txt"), utf8.data(), utf8.size());
    return true;
}

std::shared_ptr<const trail::Skin> load() {
    GdiPlus gdi;
    if (!gdi.ok) return nullptr;
    auto result = std::make_shared<trail::Skin>();
    auto take = [&](const wchar_t* base, trail::Sprite& sprite) {
        for (int density : {2, 1}) {
            std::vector<uint8_t> png = readFile(pathOf(std::wstring(base) + (density == 2 ? L"@2x.png" : L".png")));
            if (!png.empty() && decode(png, sprite)) {
                sprite.density = (float)density;
                return;
            }
        }
    };
    take(L"cursor", result->cursor);
    take(L"cursortrail", result->trail);
    if (result->cursor.empty() && result->trail.empty()) return nullptr;
    std::vector<uint8_t> name = readFile(pathOf(L"name.txt"));
    result->name.assign(name.begin(), name.begin() + std::min<size_t>(name.size(), 200));
    return result;
}

}  // namespace skin
