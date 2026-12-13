// The app window: layout, animations and input, in a 1280 x 700 design space.
// Portable C++; drawing goes through Gfx, which each platform implements.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "model.h"

namespace ui {

constexpr float kWidth = 1280, kHeight = 700, kRadius = 46;

struct Pt { float x, y; };
struct Color { int r, g, b; float a = 1; };
inline Color fade(Color c, float a) { c.a *= a; return c; }

struct Gfx {
    virtual ~Gfx() = default;
    virtual void save() = 0;
    virtual void restore() = 0;
    virtual void translate(float x, float y) = 0;
    virtual void scale(float s) = 0;
    virtual void clip(float x, float y, float w, float h, float r) = 0;  // until restore()
    virtual void fillPoly(const Pt* p, int n, Color c) = 0;
    virtual void line(const Pt* p, int n, float width, Color c, bool closed) = 0;
    // y is the top of the line box.
    virtual void text(float x, float y, const char* utf8, float size, int weight, Color c) = 0;
    virtual float textWidth(const char* utf8, float size, int weight) = 0;
    // Premultiplied BGRA pixels stretched into the rectangle.
    virtual void image(const uint32_t* px, int pw, int ph, float x, float y, float w, float h,
                       float alpha) = 0;
};

inline std::vector<Pt> roundRect(float x, float y, float w, float h, float r) {
    std::vector<Pt> p;
    r = std::max(0.f, std::min(r, std::min(w, h) / 2));
    const float cx[4] = {x + w - r, x + w - r, x + r, x + r};
    const float cy[4] = {y + r, y + h - r, y + h - r, y + r};
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i <= 10; ++i) {
            float a = (c * 90 - 90 + i * 9) * 3.14159265f / 180;
            p.push_back({cx[c] + r * std::cos(a), cy[c] + r * std::sin(a)});
        }
    return p;
}

enum Ease { EASE_OUT, EASE_BACK };

struct Tween {
    float from = 0, to = 0;
    double start = 0, dur = 0;
    Ease ease = EASE_OUT;
    bool used = false;

    float value(double t) const {
        if (dur <= 0) return to;
        float u = (float)std::clamp((t - start) / dur, 0.0, 1.0);
        float e = 1 - (1 - u) * (1 - u) * (1 - u);
        if (ease == EASE_BACK) {
            float v = u - 1;
            e = 1 + 2.4f * v * v * v + 1.4f * v * v;
        }
        return from + (to - from) * e;
    }
    float go(float target, double t, double d, Ease how = EASE_OUT) {
        if (!used) { from = to = target; used = true; dur = 0; }
        else if (target != to) { from = value(t); to = target; start = t; dur = d; ease = how; }
        return value(t);
    }
    bool moving(double t) const { return dur > 0 && t - start < dur; }
};

enum Kind { NONE, PAUSE, EXIT, LEN, SIZE_, DOT, CARD, MORE, BACKBTN, USE, BIG, SEARCH, GEAR,
            SET_CLOSE, SCRIM, PANEL, STARTUP, TOTRAY, MIN, MAXBTN, CLOSE, IMPORT, SKIN,
            SIZEBOX, SIZEDOWN, SIZEUP, PRESET };
// Cards: index 0-5 are colors, 6-7 are styles.
inline int hid(Kind k, int i = 0) { return k * 100 + i; }

struct Item { const char* name; const char* desc; };
const Item kItems[8] = {
    {"Cyan", "Cool cyan, like a comet with good manners."},
    {"Pink", "Bubblegum speed. Sweet, but fast."},
    {"Gold", "For cursors that only fly first class."},
    {"Purple", "A little bit of magic in every flick."},
    {"Green", "Fresh, zippy and slightly radioactive."},
    {"Rainbow", "Why pick one color when you can have them all?"},
    {"Glow Ribbon", "One smooth streak of light that follows you around."},
    {"Classic Dots", "The rhythm-game classic: a neat line of fading dots."}};

const Color WHITE{255, 255, 255}, BG{24, 14, 17}, BOX{52, 28, 34}, EDGE{112, 40, 52},
    DIM{188, 88, 102}, CRIMSON{164, 40, 60}, ACCENT{255, 82, 96}, DARK{24, 10, 13},
    KNOB{122, 20, 36};

// Opening and closing: the window drops in from the top of the screen with a
// slight tilt, and leaves the same way. u runs from 0 to 1.
struct Pose {
    float drop;   // fraction of the travel still above the resting place
    float angle;  // degrees
};
inline Pose slidePose(float u, bool opening) {
    u = std::clamp(u, 0.f, 1.f);
    float shown;
    if (opening) {
        float v = u - 1;  // ease out, settling with a tiny overshoot
        shown = 1 + 1.9f * v * v * v + 0.9f * v * v;
    } else {
        shown = 1 - u * u * u;
    }
    return {1 - shown, -8.f * (1 - shown)};
}

// Copies a premultiplied image into dst, turned clockwise by deg degrees, with
// its centre at (cx, cy). Everything around it is cleared. Used for the slide,
// because turning a whole window with GDI+ is too slow to animate.
inline void turnBlit(const uint32_t* src, int sw, int sh, uint32_t* dst, int stride,
                     int dw, int dh, float cx, float cy, float deg) {
    if (deg == 0) {  // no tilt: a straight copy, to the nearest pixel
        const int left = (int)std::lround(cx - sw / 2.f), top = (int)std::lround(cy - sh / 2.f);
        const int from = std::max(0, left), to = std::min(dw, left + sw);
        for (int y = 0; y < dh; ++y) {
            uint32_t* out = dst + (size_t)y * stride;
            std::memset(out, 0, (size_t)dw * 4);
            if (y >= top && y < top + sh && to > from)
                std::memcpy(out + from, src + (size_t)(y - top) * sw + (from - left),
                            (size_t)(to - from) * 4);
        }
        return;
    }
    const float rad = deg * 3.14159265f / 180, c = std::cos(rad), s = std::sin(rad);
    const int du = (int)std::lround(c * 65536), dv = (int)std::lround(-s * 65536);
    auto at = [&](int x, int y) -> uint32_t {
        return x >= 0 && y >= 0 && x < sw && y < sh ? src[(size_t)y * sw + x] : 0;
    };
    auto mix = [](uint32_t a, uint32_t b, uint32_t w) {  // w runs from 0 to 256
        uint32_t rb = ((a & 0x00ff00ff) * (256 - w) + (b & 0x00ff00ff) * w) >> 8;
        uint32_t ag = ((a >> 8) & 0x00ff00ff) * (256 - w) + ((b >> 8) & 0x00ff00ff) * w;
        return (rb & 0x00ff00ff) | (ag & 0xff00ff00);
    };
    for (int y = 0; y < dh; ++y) {
        const float dx = 0.5f - cx, dy = y + 0.5f - cy;
        int u = (int)std::lround((c * dx + s * dy + sw / 2.f - 0.5f) * 65536);
        int v = (int)std::lround((-s * dx + c * dy + sh / 2.f - 0.5f) * 65536);
        uint32_t* out = dst + (size_t)y * stride;
        for (int x = 0; x < dw; ++x, u += du, v += dv) {
            const int px = u >> 16, py = v >> 16;
            const uint32_t fx = u >> 8 & 255, fy = v >> 8 & 255;
            if (px >= 0 && py >= 0 && px < sw - 1 && py < sh - 1) {
                const uint32_t* p = src + (size_t)py * sw + px;
                const uint32_t a = p[0], b = p[1], d = p[sw], e = p[sw + 1];
                out[x] = a == b && a == d && a == e ? a  // flat colour, most of the window
                                                    : mix(mix(a, b, fx), mix(d, e, fx), fy);
            } else if (px < -1 || py < -1 || px >= sw || py >= sh) {
                out[x] = 0;
            } else {  // the edge, blended with nothing so it stays smooth
                out[x] = mix(mix(at(px, py), at(px + 1, py), fx),
                             mix(at(px, py + 1), at(px + 1, py + 1), fx), fy);
            }
        }
    }
}

// A size in percent as it is shown: 100 is "1.00x".
inline std::string sizeText(int size) {
    char text[16];
    std::snprintf(text, sizeof text, "%d.%02dx", size / 100, size % 100);
    return text;
}

// Reads a typed size such as "1.25", "1,25", ".5" or "2x" into percent, kept
// within the allowed range. False if it isn't a number.
inline bool parseSize(std::string text, int& size) {
    if (!text.empty() && (text.back() == 'x' || text.back() == 'X')) text.pop_back();
    double value = 0, place = 1;
    bool point = false, digits = false;
    for (char c : text) {
        if (c >= '0' && c <= '9') {
            digits = true;
            if (point) value += (c - '0') * (place /= 10);
            else value = value * 10 + (c - '0');
        } else if ((c == '.' || c == ',') && !point) {
            point = true;
        } else {
            return false;
        }
    }
    if (!digits) return false;
    size = (int)std::lround(std::clamp(value * 100, (double)trail::kMinSize, (double)trail::kMaxSize));
    return true;
}

class Ui {
public:
    bool animations = true;  // off when Windows animations are turned off
    bool maximized = false;  // square corners and a "back to window" button
    float width = kWidth, height = kHeight;  // the window's size; larger when maximized

    explicit Ui(Host& host) : host_(host) {}

    // --- input, in design coordinates ---
    int hitAt(float x, float y) const {
        for (int i = (int)hits_.size() - 1; i >= 0; --i) {
            const Hit& h = hits_[i];
            if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return h.id;
        }
        return 0;
    }
    void mouseMove(float x, float y, double t) {
        mx_ = x; my_ = y;
        hover_ = hitAt(x, y);
        if (drag_ == LEN || drag_ == SIZE_) slide(x);
        flush(t);
        if (hover_ == hid(BIG)) {
            float lx = x - 402, ly = y - 107;
            trail_.push_back({lx, ly, t});
            if (trail_.size() > 200) trail_.erase(trail_.begin());
        }
    }
    void mouseLeave() { hover_ = 0; mx_ = my_ = -1; }
    void mouseDown(float x, float y, double t) {
        mouseMove(x, y, t);
        down_ = hover_;
        int k = down_ / 100;
        if (down_ != hid(SEARCH)) focus_ = false;
        if (down_ != hid(SIZEBOX)) commit();  // clicking elsewhere keeps what was typed
        sizeFocus_ = k == SIZE_ || k == SIZEBOX || k == SIZEDOWN || k == SIZEUP || k == PRESET;
        if (down_ == hid(SIZEBOX) && !typing_) typing_ = fresh_ = true;
        if (k == SIZEDOWN || k == SIZEUP) {
            step(k == SIZEUP ? 1 : -1);
            repeatAt_ = t + 0.4;  // holding the button repeats
        }
        if (k == LEN || k == SIZE_) { drag_ = k; slide(x); }
        flush(t);
    }
    void mouseUp(float x, float y, double t) {
        mouseMove(x, y, t);
        repeatAt_ = 0;
        flush(t, true);
        if (drag_) { drag_ = 0; down_ = 0; return; }
        int id = hitAt(x, y);
        if (id && id == down_) click(id, t);
        down_ = 0;
    }
    void wheel(float amount) {  // positive scrolls towards later cards
        if (!details_ && my_ >= 164 && my_ < 320 && mx_ > 394)
            scroll_ = std::clamp(scroll_ + amount, 0.f, maxScroll_);
    }
    // The mouse was taken away while a button was held.
    void release() {
        drag_ = down_ = 0;
        repeatAt_ = 0;
        flush(t_, true);
    }
    void blur() {
        commit();
        sizeFocus_ = false;
    }
    // Arrow keys change the size once its control has been clicked.
    void arrow(int direction, bool big) {
        if (!sizeFocus_) return;
        bool wasTyping = typing_;
        commit();
        step(direction * (big ? 10 : 1));
        if (wasTyping) typing_ = fresh_ = true;
        flush(t_);
    }
    bool textAt(float x, float y) const { return hitAt(x, y) == hid(SIZEBOX); }
    void typed(unsigned ch) {
        if (sizeFocus_) { typeSize(ch); return; }
        if (!focus_) return;
        if (ch == 8) {
            while (!query_.empty() && (query_.back() & 0xC0) == 0x80) query_.pop_back();
            if (!query_.empty()) query_.pop_back();
        } else if (ch >= 32 && ch < 0x250 && ch != 127 && query_.size() < 30) {
            if (ch < 128) query_ += (char)ch;
            else { query_ += (char)(0xC0 | (ch >> 6)); query_ += (char)(0x80 | (ch & 63)); }
        } else {
            return;
        }
        details_ = false;
        searching_ = false;
        scroll_ = 0;
    }
    void escape() {  // throws away a half-typed size
        settings_ = false;
        searching_ = false;
        focus_ = false;
        typing_ = sizeFocus_ = false;
        flush(t_, true);
    }

    // --- drawing ---
    // pixelScale is device pixels per design unit, used for the preview images.
    void draw(Gfx& g, double t, float pixelScale) {
        t_ = t;
        ps_ = pixelScale;
        hits_.clear();
        Model& m = host_.model();
        if (repeatAt_ > 0 && t >= repeatAt_ && hover_ == down_) {
            step(down_ / 100 == SIZEUP ? 1 : -1);
            repeatAt_ = t + 0.05;
        }
        flush(t);

        g.save();
        rect(g, 0, 0, width, height, maximized ? 0 : kRadius, BG);
        sidebar(g, m);
        rect(g, 362, 20, 7, height - 40, 4, {44, 22, 28});

        float d = tw(dDetails_, details_ ? 1.f : 0.f, .25);
        if (d < 0.999f) layer(g, 1 + 0.08f * d, 1 - d, !details_, false);
        if (d > 0.001f) layer(g, 0.92f + 0.08f * d, d, details_, true);
        searchBar(g);
        if (settings_) hit(0, 0, width, height, hid(SCRIM));
        // Settings and the window buttons stay pinned to the top right corner.
        size_t pinned = hits_.size();
        g.save();
        g.translate(dx(), 0);
        settingsPanel(g, m);
        windowButtons(g);
        g.restore();
        for (size_t i = pinned; i < hits_.size(); ++i) hits_[i].x += dx();
        g.restore();
        hover_ = hitAt(mx_, my_);
    }

private:
    struct Hit { float x, y, w, h; int id; };
    struct Move { float x, y; double t; };

    Host& host_;
    std::vector<Hit> hits_;
    std::vector<Move> trail_;  // the mouse inside the big preview
    std::vector<uint32_t> buf_;
    double t_ = 0;
    float ps_ = 1;
    float mx_ = -1, my_ = -1, scroll_ = 0, maxScroll_ = 0;
    int hover_ = 0, down_ = 0, drag_ = 0;
    bool details_ = false, searching_ = false, focus_ = false, settings_ = false;
    int item_ = 0;
    double played_ = -10;
    bool sizeFocus_ = false;  // arrow keys and digits go to the size
    bool typing_ = false;     // a size is being typed into the box
    bool fresh_ = false;      // the box's old value is selected, to be typed over
    std::string entry_;
    bool pending_ = false;    // a new size hasn't been applied yet
    double applied_ = -10, repeatAt_ = 0;
    std::string query_;
    std::shared_ptr<const trail::Skin> skin_;  // the skin the two images below come from
    int skinSize_ = -1;
    float skinScale_ = 0;
    trail::Sprite skinCursor_, skinTrail_;  // at preview size, in device pixels
    Tween dDetails_, dSolo_, dDot_, dStart_, dTray_, dPanel_, dSearch_, dStretch_, dShift_;
    std::map<int, Tween> dHover_, dMore_, dGrow_;

    float dx() const { return width - kWidth; }  // extra room when maximized
    float dy() const { return height - kHeight; }
    float tw(Tween& x, float target, double dur, Ease e = EASE_OUT) {
        return x.go(target, t_, animations ? dur : 0, e);
    }
    void rect(Gfx& g, float x, float y, float w, float h, float r, Color c) {
        std::vector<Pt> p = roundRect(x, y, w, h, r);
        g.fillPoly(p.data(), (int)p.size(), c);
    }
    void outline(Gfx& g, float x, float y, float w, float h, float r, float width, Color c) {
        std::vector<Pt> p = roundRect(x, y, w, h, r);
        g.line(p.data(), (int)p.size(), width, c, true);
    }
    void stroke(Gfx& g, std::vector<Pt> p, float width, Color c) {
        g.line(p.data(), (int)p.size(), width, c, false);
    }
    void centered(Gfx& g, float cx, float y, const char* s, float size, int weight, Color c) {
        g.text(cx - g.textWidth(s, size, weight) / 2, y, s, size, weight, c);
    }
    void right(Gfx& g, float rx, float y, const char* s, float size, int weight, Color c) {
        g.text(rx - g.textWidth(s, size, weight), y, s, size, weight, c);
    }
    void hit(float x, float y, float w, float h, int id) { hits_.push_back({x, y, w, h, id}); }

    void slide(float x) {
        float at = std::clamp((x - 31.5f) / 286.f, 0.f, 1.f);
        if (drag_ == LEN) {
            int v = (int)std::lround(at * 2);
            if (v != host_.model().s.length) { host_.model().s.length = v; host_.apply(); }
            return;
        }
        int v = trail::kMinSize + (int)std::lround(at * (trail::kMaxSize - trail::kMinSize));
        for (int preset : trail::kSizePresets)
            if (std::abs(v - preset) <= 2) v = preset;  // easy to land on exactly
        setSize(v);
    }

    // Where a size sits along its slider.
    static float sizeX(int size) {
        return 31.5f + 286.f * (size - trail::kMinSize) / (trail::kMaxSize - trail::kMinSize);
    }
    void setSize(int size) {
        size = std::clamp(size, trail::kMinSize, trail::kMaxSize);
        if (size == host_.model().s.size) return;
        host_.model().s.size = size;
        pending_ = true;
    }
    void step(int amount) { setSize(host_.model().s.size + amount); }
    // Applying saves to disk and rebuilds the cursor, so while a size is changing
    // quickly do it at most 30 times a second.
    void flush(double t, bool now = false) {
        if (!pending_ || (!now && t - applied_ < 0.033)) return;
        pending_ = false;
        applied_ = t;
        host_.apply();
    }

    // Takes the typed size, if there is a usable one.
    void commit() {
        if (!typing_) return;
        typing_ = false;
        int size;
        if (!fresh_ && parseSize(entry_, size)) {
            setSize(size);
            flush(t_, true);
        }
    }
    void typeSize(unsigned ch) {
        bool number = (ch >= '0' && ch <= '9') || ch == '.' || ch == ',';
        if (ch == 13) {
            if (typing_) commit();
            else typing_ = fresh_ = true;
            return;
        }
        if (!number && ch != 8) return;
        if (!typing_) typing_ = fresh_ = true;
        if (fresh_) { entry_.clear(); fresh_ = false; }
        if (ch == 8) {
            if (!entry_.empty()) entry_.pop_back();
        } else if (entry_.size() < 4) {
            entry_ += (char)ch;
        }
    }

    bool matches(int i) const {
        std::string a = kItems[i].name, b = query_;
        for (char& c : a) c = (char)std::tolower((unsigned char)c);
        for (char& c : b) c = (char)std::tolower((unsigned char)c);
        while (!b.empty() && b.front() == ' ') b.erase(b.begin());
        while (!b.empty() && b.back() == ' ') b.pop_back();
        return a.find(b) != std::string::npos;
    }

    bool selected(int i) const {
        const Model& m = host_.model();
        if (m.skinTrail()) return false;  // the skin's trail is showing instead
        return i < 6 ? m.s.color == i : m.s.style == i - 6;
    }
    void choose(int i) {
        Model& m = host_.model();
        if (i < 6) m.s.color = i; else m.s.style = i - 6;
        if (m.skinTrail()) m.skinOn = false;
        host_.apply();
    }

    void click(int id, double t) {
        Model& m = host_.model();
        int i = id % 100;
        switch (id / 100) {
        case PAUSE: m.paused = !m.paused; host_.apply(); break;
        case EXIT: host_.quit(); break;
        case DOT: m.dot = !m.dot; host_.apply(); break;
        case CARD: choose(i); break;
        case MORE: item_ = i; details_ = true; searching_ = false; settings_ = false;
                   played_ = -10; trail_.clear(); break;
        case BACKBTN: details_ = false; searching_ = false; played_ = -10; break;
        case USE: if (!selected(item_)) { choose(item_); played_ = t; } break;
        case SEARCH: focus_ = true; if (details_) searching_ = true; break;
        case GEAR: settings_ = !settings_; break;
        case SET_CLOSE: case SCRIM: settings_ = false; break;
        case STARTUP: host_.toggleStartup(); break;
        case TOTRAY: m.toTray = !m.toTray; host_.apply(); break;
        case MIN: settings_ = false; host_.minimizeWindow(); break;
        case MAXBTN: settings_ = false; host_.toggleMaximize(); break;
        case CLOSE: settings_ = false; host_.closeWindow(); break;
        case IMPORT: host_.importSkin(); break;
        case SKIN: m.skinOn = !m.skinOn; if (m.skinOn) m.dot = true; host_.apply(); break;
        case PRESET: setSize(trail::kSizePresets[i]); flush(t, true); break;
        }
    }

    // Renders a trail through the same rasterizer as the desktop overlay.
    template <class F>
    void preview(Gfx& g, float x, float y, float w, float h, const trail::Settings& s,
                 F path, double now, double life, float alpha,
                 const trail::Sprite* sprite = nullptr) {
        std::vector<trail::Point> pts;
        for (int i = 0; i <= 48; ++i) {
            double pt = now - life * (1 - i / 48.0);
            Pt p = path(pt);
            pts.push_back({p.x * ps_, p.y * ps_, pt});
        }
        trailImage(g, x, y, w, h, s, pts, now, alpha, sprite);
    }
    void trailImage(Gfx& g, float x, float y, float w, float h, const trail::Settings& s,
                    const std::vector<trail::Point>& pts, double now, float alpha,
                    const trail::Sprite* sprite = nullptr) {
        int pw = (int)std::ceil(w * ps_), ph = (int)std::ceil(h * ps_);
        trail::Trail tr;
        for (const trail::Point& p : pts) tr.add(p.x, p.y, p.t);
        if (!tr.visible(now, s)) return;
        buf_.assign((size_t)pw * ph, 0);
        trail::Canvas c{buf_.data(), pw, pw, ph, 0, 0};
        tr.draw(c, now, s, ps_ * 0.65f, sprite);
        g.image(buf_.data(), pw, ph, x, y, pw / ps_, ph / ps_, alpha);
    }

    // Resizes the skin's images for the preview when the skin or size changes.
    void prepareSkin(const Model& m) {
        if (skin_ == m.skin && skinSize_ == m.s.size && skinScale_ == ps_) return;
        skin_ = m.skin;
        skinSize_ = m.s.size;
        skinScale_ = ps_;
        skinCursor_ = skinTrail_ = trail::Sprite();
        if (!skin_) return;
        float k = ps_ * 0.65f * trail::sizeScale(m.s.size);
        int most = (int)(120 * ps_);
        skinCursor_ = trail::resize(skin_->cursor, k / skin_->cursor.density, most);
        skinTrail_ = trail::trim(trail::resize(skin_->trail, k / skin_->trail.density, most));
    }

    // Shortens text with "..." until it fits.
    std::string fit(Gfx& g, std::string s, float width, float size, int weight) {
        if (g.textWidth(s.c_str(), size, weight) <= width) return s;
        while (!s.empty()) {
            while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();  // whole UTF-8 characters
            if (!s.empty()) s.pop_back();
            if (g.textWidth((s + "...").c_str(), size, weight) <= width) break;
        }
        return s + "...";
    }

    // The cursor at the head of a preview trail: the dot, or a normal arrow.
    void head(Gfx& g, float x, float y, bool dot, int color, int size, float alpha) {
        if (dot) {
            float radius = trail::radiusOf(size) * 0.65f * 1.7f;
            int n = 2 * ((int)std::ceil(radius * ps_) + 1);
            std::vector<uint32_t> px((size_t)n * n);
            trail::dot(px.data(), n, radius * ps_, color);
            for (uint32_t& v : px) {  // the rasterizer's dot has straight alpha
                uint32_t a = v >> 24, r = (v >> 16 & 255) * a / 255,
                         gr = (v >> 8 & 255) * a / 255, b = (v & 255) * a / 255;
                v = a << 24 | r << 16 | gr << 8 | b;
            }
            g.image(px.data(), n, n, x - n / ps_ / 2, y - n / ps_ / 2, n / ps_, n / ps_, alpha);
        } else {
            const float v[7][2] = {{0, 0}, {0, 19}, {4.5f, 15}, {8, 22}, {11, 20.5f}, {8, 14}, {14, 14}};
            Pt p[7];
            for (int i = 0; i < 7; ++i) p[i] = {x + v[i][0], y + v[i][1]};
            g.fillPoly(p, 7, fade(WHITE, alpha));
            g.line(p, 7, 1.2f, fade({0, 0, 0}, alpha), true);
        }
    }

    void toggle(Gfx& g, Tween& knob, float x, float y, bool on, Color off, float alpha) {
        float v = tw(knob, on ? 1.f : 0.f, .2, EASE_BACK);
        float c = std::clamp(v, 0.f, 1.f);
        auto mix = [&](Color a, Color b) {
            return Color{(int)(a.r + (b.r - a.r) * c), (int)(a.g + (b.g - a.g) * c),
                         (int)(a.b + (b.b - a.b) * c), alpha};
        };
        rect(g, x, y, 64, 26, 13, mix(off, ACCENT));
        rect(g, x + 4 + 36 * v, y + 3, 20, 20, 10, mix(WHITE, KNOB));
    }

    void sidebar(Gfx& g, Model& m) {
        // The comet icon.
        {
            int n = (int)std::ceil(72 * ps_);
            std::vector<uint32_t> px((size_t)n * n);
            trail::Canvas c{px.data(), n, n, n, 0, 0};
            float k = n / 176.f;
            const float crimson[3] = {240, 36, 70};
            trail::capsule(c, 56 * k, 120 * k, 36 * k, 0.6f, 104 * k, 72 * k, 72 * k, 1.f,
                           crimson);
            g.image(px.data(), n, n, 14, 14, 72, 72, 1);
        }
        g.text(93, 24, "Crimson Trailblazer", 23, 700, ACCENT);
        g.text(93, 54, "meow meow meow", 17, 400, ACCENT);

        // Pause and Exit. Exit is redundant when closing already quits.
        float solo = tw(dSolo_, m.toTray ? 0.f : 1.f, .22, EASE_BACK);
        rect(g, 22, 94, 305, 65, 33, BOX);
        float pw = 152 + 153 * solo;
        float a = std::clamp(1 - solo * 1.5f, 0.f, 1.f);
        if (a > 0) {
            centered(g, 251 + 30 * solo, 114, "Exit", 21, 700, fade(WHITE, a));
            rect(g, 172, 103, 5, 47, 3, fade(BG, a));
        }
        centered(g, 22 + pw / 2, 114, m.paused ? "Resume" : "Pause", 21, 700, WHITE);
        if (m.toTray) { hit(22, 94, 152, 65, hid(PAUSE)); hit(175, 94, 152, 65, hid(EXIT)); }
        else hit(22, 94, 305, 65, hid(PAUSE));

        // Live preview.
        const float down = dy(), tall = 263 + down;
        rect(g, 22, 179, 305, tall, 14, BOX);
        auto circle = [tall](double pt) {
            return Pt{152 + 82 * (float)std::cos(pt * 5.2),
                      tall / 2 - 0.5f + 72 * (float)std::sin(pt * 5.2)};
        };
        double pt = m.paused ? 0 : t_;
        prepareSkin(m);
        g.save();
        g.clip(22, 179, 305, tall, 14);
        if (!m.paused)
            preview(g, 22, 179, 305, tall, m.s, circle, pt, trail::kLifetimes[m.s.length], 1,
                    m.skinTrail() ? &skinTrail_ : nullptr);
        Pt h = circle(pt);
        if (m.dot && !m.paused && m.skinCursor()) {
            float w = skinCursor_.w / ps_, ht = skinCursor_.h / ps_;
            g.image(skinCursor_.px.data(), skinCursor_.w, skinCursor_.h, 22 + h.x - w / 2,
                    179 + h.y - ht / 2, w, ht, 1);
        } else {
            head(g, 22 + h.x, 179 + h.y, m.dot && !m.paused, m.s.color, m.s.size, 1);
        }
        g.restore();

        centered(g, 174, 450 + down, "Cursor preview", 20, 400, WHITE);
        static const char* lengths[] = {"Short", "Medium", "Long"};
        const std::string size = sizeText(m.s.size);
        std::string caption = std::string(kItems[m.s.color].name) + ", " + lengths[m.s.length] +
                              ", " + size + ", " + kItems[6 + m.s.style].name;
        if (m.skinTrail()) {
            std::string rest = std::string(", ") + lengths[m.s.length] + ", " + size;
            caption = fit(g, m.skin->name, 305 - g.textWidth(rest.c_str(), 14, 400), 14, 400) + rest;
        }
        centered(g, 174, 477 + down, caption.c_str(), 14, 400, WHITE);

        slider(g, 507 + down, "Length", lengths[m.s.length], m.s.length, "Short", "Long", LEN);
        sizeControl(g, m, 579 + down);

        toggle(g, dDot_, 22, 651 + down, m.dot, BOX, 1);
        g.text(96, 656 + down, m.skinCursor() ? "Skin Cursor" : "Dot Cursor", 13, 400, WHITE);
        hit(22, 647 + down, 150, 34, hid(DOT));
    }

    void slider(Gfx& g, float y, const char* label, const char* value, int v, const char* lo,
                const char* hi, Kind k) {
        g.text(22, y, label, 15, 700, WHITE);
        right(g, 327, y, value, 15, 400, WHITE);
        rect(g, 22, y + 28, 305, 10, 5, BOX);
        float r = drag_ == k ? 12.f : 9.5f;
        float x = 31.5f + 143.f * v;
        rect(g, x - r, y + 33 - r, r * 2, r * 2, r, WHITE);
        g.text(22, y + 46, lo, 12, 400, WHITE);
        right(g, 327, y + 46, hi, 12, 400, WHITE);
        hit(22, y + 20, 305, 26, hid(k));
    }

    // A slider with a box to type an exact size in, or step it with arrows. The
    // old presets label their places on the slider and can be clicked.
    void sizeControl(Gfx& g, const Model& m, float y) {
        const int size = m.s.size;
        g.text(22, y, "Size", 15, 700, WHITE);

        const float bx = 207, by = y - 6, bw = 120, bh = 26;
        rect(g, bx, by, bw, bh, 8, BOX);
        outline(g, bx + 0.75f, by + 0.75f, bw - 1.5f, bh - 1.5f, 7.25f, 1.5f,
                sizeFocus_ ? ACCENT : EDGE);
        const float cy = by + bh / 2;
        auto chevron = [&](float cx, int way, int id, bool atLimit) {
            Color c = atLimit ? EDGE : hover_ == id ? WHITE : ACCENT;
            stroke(g, {{cx - 2.5f * way, cy - 5}, {cx + 2.5f * way, cy}, {cx - 2.5f * way, cy + 5}},
                   2.2f, c);
        };
        chevron(bx + 13, -1, hid(SIZEDOWN), size <= trail::kMinSize);
        chevron(bx + bw - 13, 1, hid(SIZEUP), size >= trail::kMaxSize);
        const std::string shown = typing_ && !fresh_ ? entry_ : sizeText(size);
        const float middle = bx + bw / 2, w = g.textWidth(shown.c_str(), 15, 700);
        if (typing_ && fresh_) rect(g, middle - w / 2 - 3, by + 4, w + 6, bh - 8, 4, ACCENT);
        centered(g, middle, y - 2, shown.c_str(), 15, 700, typing_ && fresh_ ? DARK : WHITE);
        if (typing_ && !fresh_ && std::fmod(t_, 1.0) < 0.55)
            rect(g, middle + w / 2 + 1, by + 5, 1.5f, bh - 10, 0.75f, ACCENT);
        hit(bx, by, 26, bh, hid(SIZEDOWN));
        hit(bx + 26, by, bw - 52, bh, hid(SIZEBOX));
        hit(bx + bw - 26, by, 26, bh, hid(SIZEUP));

        rect(g, 22, y + 28, 305, 10, 5, BOX);
        for (int preset : trail::kSizePresets) rect(g, sizeX(preset) - 1, y + 29, 2, 8, 1, DIM);
        float r = drag_ == SIZE_ ? 12.f : 9.5f;
        rect(g, sizeX(size) - r, y + 33 - r, r * 2, r * 2, r, WHITE);
        hit(22, y + 20, 305, 26, hid(SIZE_));
        static const char* names[] = {"Small", "Medium", "Large"};
        for (int i = 0; i < 3; ++i) {
            const int preset = trail::kSizePresets[i], id = hid(PRESET, i);
            const bool on = size == preset;
            centered(g, sizeX(preset), y + 46, names[i], 12, on ? 700 : 400,
                     on || hover_ == id ? ACCENT : WHITE);
            hit(sizeX(preset) - 24, y + 45, 48, 18, id);
        }
    }

    // One of the two right-hand pages, zoomed and faded for transitions.
    void layer(Gfx& g, float zoom, float alpha, bool active, bool isDetails) {
        g.save();
        g.clip(369, 0, width - 369, height, 0);
        const float cx = 823 + dx() / 2, cy = height / 2;
        g.translate(cx, cy);
        g.scale(zoom);
        g.translate(-cx, -cy);
        size_t before = hits_.size();
        if (isDetails) detailsPage(g, alpha);
        else homePage(g, alpha);
        if (!active) hits_.resize(before);
        g.restore();
    }

    void homePage(Gfx& g, float alpha) {
        int colors = 0, styles = 0;
        for (int i = 0; i < 8; ++i)
            if (matches(i)) (i < 6 ? colors : styles)++;
        char count[32];
        if (colors) {
            g.text(402, 112, "Colors", 21, 700, fade(WHITE, alpha));
            snprintf(count, sizeof count, "%d color%s", colors, colors == 1 ? "" : "s");
            g.text(402, 140, count, 15, 400, fade(WHITE, alpha));
        }
        maxScroll_ = std::max(0.f, colors * 278.f - 21 - (width - 402 - 12));
        scroll_ = std::min(scroll_, maxScroll_);
        float x = 402 - scroll_;
        g.save();
        g.clip(394, 160, width - 394, 170, 0);
        size_t before = hits_.size();
        for (int i = 0; i < 6; ++i)
            if (matches(i)) { card(g, i, x, 172, alpha); x += 278; }
        for (size_t h = before; h < hits_.size(); ++h) {  // keep hits inside the row
            float left = std::max(hits_[h].x, 394.f);
            hits_[h].w = std::max(0.f, std::min(hits_[h].x + hits_[h].w, width) - left);
            hits_[h].x = left;
        }
        g.restore();

        float shift = tw(dShift_, colors ? 0.f : -216.f, .2);
        if (styles) {
            g.text(402, 328 + shift, "Styles", 21, 700, fade(WHITE, alpha));
            snprintf(count, sizeof count, "%d style%s", styles, styles == 1 ? "" : "s");
            g.text(402, 356 + shift, count, 15, 400, fade(WHITE, alpha));
            x = 402;
            for (int i = 6; i < 8; ++i)
                if (matches(i)) { card(g, i, x, 388 + shift, alpha); x += 278; }
        }
        bool skins = skinMatches();
        if (skins) skinSection(g, alpha);
        if (!colors && !styles && !skins) {
            std::string none = "No matches for \"" + query_ + "\"";
            g.text(402, 112, none.c_str(), 21, 400, fade({208, 160, 166}, alpha));
        }
    }

    bool skinMatches() const {
        const Model& m = host_.model();
        std::string hay = "osu! skin import .osk " + (m.skin ? m.skin->name : std::string()), b = query_;
        for (char& c : hay) c = (char)std::tolower((unsigned char)c);
        for (char& c : b) c = (char)std::tolower((unsigned char)c);
        while (!b.empty() && b.front() == ' ') b.erase(b.begin());
        while (!b.empty() && b.back() == ' ') b.pop_back();
        return hay.find(b) != std::string::npos;
    }

    void pill(Gfx& g, float x, float y, float w, const char* label, int id, Color fill, Color ink,
              float alpha) {
        float lift = 2 * tw(dHover_[id], hover_ == id ? 1.f : 0.f, .15);
        rect(g, x, y - lift, w, 46, 23, fade(fill, alpha));
        centered(g, x + w / 2, y + 12 - lift, label, 18, 700, fade(ink, alpha));
        hit(x, y, w, 46, id);
    }

    void skinSection(Gfx& g, float alpha) {
        const Model& m = host_.model();
        g.text(402, 544, "osu! skin", 21, 700, fade(WHITE, alpha));
        std::string note = "Use the cursor and trail from an .osk file";
        if (m.skin) {
            const char* parts = m.skin->cursor.empty()  ? "trail only"
                                : m.skin->trail.empty() ? "cursor only"
                                                        : "cursor and trail";
            note = fit(g, m.skin->name, 600, 15, 400) + " (" + parts + ")";
        }
        g.text(402, 572, note.c_str(), 15, 400, fade(WHITE, alpha));
        pill(g, 402, 604, 180, "Import .osk", hid(IMPORT), BOX, WHITE, alpha);
        if (m.skin)
            pill(g, 596, 604, 150, m.skinOn ? "In use" : "Use skin", hid(SKIN), m.skinOn ? ACCENT : BOX,
                 m.skinOn ? DARK : WHITE, alpha);
    }

    void card(Gfx& g, int i, float x, float y, float alpha) {
        const Model& m = host_.model();
        bool over = hover_ == hid(CARD, i) || hover_ == hid(MORE, i);
        y -= 4 * tw(dHover_[i], over ? 1.f : 0.f, .15);
        float more = tw(dMore_[i], over ? 1.f : 0.f, .15);
        rect(g, x, y, 257, 72, 12, fade(BOX, alpha));

        trail::Settings s = m.s;
        if (i < 6) s.color = i; else s.style = i - 6;
        s.size = 100;
        if (over) {
            // Glides to the right, waits for the tail to catch up, repeats.
            double phase = std::fmod(t_, 1.2);
            auto glide = [&](double pt) {
                double moved = std::clamp((phase - (t_ - pt)) / 0.8, 0.0, 1.0);
                return Pt{28 + 195 * (float)moved, 36};
            };
            preview(g, x, y, 257, 72, s, glide, t_, trail::kLifetimes[s.length], alpha);
            Pt h = glide(t_);
            head(g, x + h.x, y + h.y, m.dot, s.color, 100, alpha);
        } else {
            auto straight = [](double pt) { return Pt{218 + (float)pt * 420, 36}; };
            s.length = 2;
            preview(g, x, y, 257, 72, s, straight, 0, 0.42, alpha);
            Pt h = straight(0);
            head(g, x + h.x, y + h.y, m.dot, s.color, 100, alpha);
        }
        if (selected(i)) outline(g, x - 1.5f, y - 1.5f, 260, 75, 13.5f, 3, fade(ACCENT, alpha));
        g.text(x, y + 82, kItems[i].name, 20, 700, fade(WHITE, alpha));
        g.text(x, y + 106, "Built-in", 13, 400, fade(WHITE, alpha));
        hit(x, y, 257, 124, hid(CARD, i));
        if (more > 0.01f) {
            float w = 44 * (0.6f + 0.4f * more), h = 30 * (0.6f + 0.4f * more);
            float cx = x + 228, cy = y + 22;
            rect(g, cx - w / 2, cy - h / 2, w, h, h / 2, fade(DARK, more * alpha));
            for (int k = -1; k <= 1; ++k)
                rect(g, cx + k * 8 - 2.6f, cy - 2.6f, 5.2f, 5.2f, 2.6f, fade(WHITE, more * alpha));
        }
        hit(x + 206, y + 7, 44, 30, hid(MORE, i));
    }

    void detailsPage(Gfx& g, float alpha) {
        const Model& m = host_.model();
        rect(g, 402, 30, 54, 54, 27, fade(BOX, alpha));
        outline(g, 403.5f, 31.5f, 51, 51, 25.5f, 3, fade(EDGE, alpha));
        stroke(g, {{433, 48}, {423, 57}, {433, 66}}, 4.5f, fade(DIM, alpha));
        hit(402, 30, 54, 54, hid(BACKBTN));
        g.text(470, 45, kItems[item_].name, 20, 700, fade(WHITE, alpha));

        // The big preview grows with the window, and the text below moves down.
        const float pw = width - 440, ph = 184 + dy(), down = dy();
        rect(g, 402, 107, pw, ph, 14, fade(BOX, alpha));
        trail::Settings s = m.s;
        if (item_ < 6) s.color = item_; else s.style = item_ - 6;
        double life = trail::kLifetimes[s.length];
        if (hover_ == hid(BIG) && !trail_.empty()) {
            std::vector<trail::Point> pts;
            for (const Move& v : trail_)
                if (t_ - v.t < life) pts.push_back({v.x * ps_, v.y * ps_, v.t});
            trailImage(g, 402, 107, pw, ph, s, pts, t_, alpha);
            head(g, 402 + trail_.back().x, 107 + trail_.back().y, m.dot, s.color, s.size, alpha);
        } else {
            trail_.clear();
            auto eight = [pw, ph](double pt) {
                return Pt{pw / 2 + pw * 0.381f * (float)std::sin(pt * 2.4),
                          ph / 2 + ph * 0.315f * (float)std::sin(pt * 4.8)};
            };
            preview(g, 402, 107, pw, ph, s, eight, t_, life, alpha);
            Pt h = eight(t_);
            head(g, 402 + h.x, 107 + h.y, m.dot, s.color, s.size, alpha);
        }
        hit(402, 107, pw, ph, hid(BIG));

        g.text(402, 308 + down, kItems[item_].name, 37, 800, fade(WHITE, alpha));
        g.text(402, 357 + down, "Built-in", 17, 400, fade(WHITE, alpha));
        useButton(g, alpha);
        g.text(402, 411 + down, "Description", 23, 700, fade(WHITE, alpha));
        g.text(402, 448 + down, kItems[item_].desc, 17, 400, fade(WHITE, alpha));
    }

    void useButton(Gfx& g, float alpha) {
        const float x = 1019 + dx(), y = 314 + dy(), w = 223, h = 62;
        bool used = selected(item_);
        float grow = tw(dGrow_[0], hover_ == hid(USE) && !used ? 1.f : 0.f, .15);
        g.save();
        g.translate(x + w / 2, y + h / 2);
        g.scale(1 + 0.04f * grow);
        g.translate(-x - w / 2, -y - h / 2);
        rect(g, x, y, w, h, h / 2, fade(BOX, alpha));

        double since = used && animations ? t_ - played_ : 100;
        if (since < 0 || since > 90) since = 100;
        if (!used) {
            centered(g, x + w / 2, y + 14, "Use", 27, 700, fade(WHITE, alpha));
        } else {
            if (since < 0.12)
                centered(g, x + w / 2, y + 14, "Use", 27, 700,
                         fade(WHITE, alpha * (1 - (float)since / 0.12f)));
            g.save();
            g.clip(x, y, w, h, h / 2);
            auto wave = [&](double dur, float lead, Color c) {
                float u = (float)std::clamp(since / dur, 0.0, 1.0);
                u = u * u * (3 - 2 * u);
                float front = x - 40 + (w + 60) * u + lead;
                std::vector<Pt> p{{x - 40, y}};
                for (int i = 0; i <= 24; ++i) {
                    float yy = y + h * i / 24.f;
                    p.push_back({front + 9 * std::sin((yy - y) / 62.f * 6.2832f + (float)since * 12),
                                 yy});
                }
                p.push_back({x - 40, y + h});
                g.fillPoly(p.data(), (int)p.size(), fade(c, alpha));
            };
            if (since >= 0.5) {
                rect(g, x, y, w, h, h / 2, fade(ACCENT, alpha));
            } else {
                wave(0.45, 18, {214, 40, 62});
                wave(0.5, 0, ACCENT);
            }
            g.restore();

            float pop = (float)std::clamp((since - 0.45) / 0.3, 0.0, 1.0);
            if (pop > 0) {
                float v = pop - 1;
                float sc = 0.6f + 0.4f * (1 + 2.7f * v * v * v + 1.7f * v * v);
                float word = (float)std::clamp((since - 0.62) / 0.2, 0.0, 1.0);
                float tickX = x + 62;
                g.save();
                g.translate(x + w / 2, y + h / 2);
                g.scale(sc);
                g.translate(-x - w / 2, -y - h / 2);
                float draw = (float)std::clamp((since - 0.48) / 0.22, 0.0, 1.0);
                Pt a{tickX + 4, y + 32}, b{tickX + 11, y + 39}, c{tickX + 24, y + 24};
                float first = std::min(1.f, draw / 0.35f), second = std::max(0.f, (draw - 0.35f) / 0.65f);
                std::vector<Pt> tick{a, {a.x + (b.x - a.x) * first, a.y + (b.y - a.y) * first}};
                if (second > 0)
                    tick.push_back({b.x + (c.x - b.x) * second, b.y + (c.y - b.y) * second});
                if (draw > 0) stroke(g, tick, 5, fade(DARK, alpha));
                g.text(tickX + 38 - 12 * (1 - word), y + 14, "In use", 27, 700,
                       fade(DARK, alpha * word));
                g.restore();
            }
        }
        g.restore();
        hit(x, y, w, h, hid(USE));
    }

    void searchBar(Gfx& g) {
        bool wide = !details_ || searching_;
        float w = tw(dSearch_, !wide ? 54.f : details_ ? 420.f : 588.f, .25, EASE_BACK);
        // On the home page the bar also takes up the extra width of a larger window.
        w += dx() * std::clamp(tw(dStretch_, wide && !details_ ? 1.f : 0.f, .25), 0.f, 1.f);
        float x = 990 + dx() - w, y = 30;
        rect(g, x, y, w, 54, 27, BOX);
        outline(g, x + 1.5f, y + 1.5f, w - 3, 51, 25.5f, 3, EDGE);
        std::vector<Pt> ring;
        for (int i = 0; i < 24; ++i)
            ring.push_back({x + 24.5f + 8.5f * std::cos(i * 0.2618f),
                            y + 25.5f + 8.5f * std::sin(i * 0.2618f)});
        g.line(ring.data(), 24, 2.6f, DIM, true);
        stroke(g, {{x + 31, y + 32}, {x + 36.5f, y + 37.5f}}, 2.6f, DIM);
        if (w > 120) {
            g.save();
            g.clip(x + 50, y, w - 66, 54, 0);
            if (query_.empty()) g.text(x + 54, y + 15, "Search...", 20, 400, DIM);
            else g.text(x + 54, y + 15, query_.c_str(), 20, 400, WHITE);
            if (focus_ && std::fmod(t_, 1.0) < 0.55) {
                float cx = x + 55 + (query_.empty() ? 0 : g.textWidth(query_.c_str(), 20, 400));
                rect(g, cx, y + 15, 2, 24, 1, ACCENT);
            }
            g.restore();
        }
        hit(x, y, w, 54, hid(SEARCH));
    }

    void gearIcon(Gfx& g, float cx, float cy, float turn, Color fill, Color hole) {
        std::vector<Pt> p;
        for (int i = 0; i < 8; ++i) {
            const float da[4] = {-0.27f, -0.17f, 0.17f, 0.27f}, r[4] = {10, 14.5f, 14.5f, 10};
            for (int k = 0; k < 4; ++k) {
                float a = i * 0.7854f + da[k] + turn;
                p.push_back({cx + r[k] * std::cos(a), cy + r[k] * std::sin(a)});
            }
        }
        g.fillPoly(p.data(), (int)p.size(), fill);
        rect(g, cx - 4.5f, cy - 4.5f, 9, 9, 4.5f, hole);
    }

    void settingsPanel(Gfx& g, Model& m) {
        float u = tw(dPanel_, settings_ ? 1.f : 0.f, .22, EASE_BACK);
        float c = std::clamp(u, 0.f, 1.f);
        float x = 1002 - 216 * u, y = 30, w = 54 + 216 * u, h = 54 + 96 * u;
        float r = 27 - c;
        rect(g, x, y, w, h, r, BOX);
        outline(g, x + 1.5f, y + 1.5f, w - 3, h - 3, r - 1.5f, 3, EDGE);
        gearIcon(g, x + 27 + 5 * c, y + 27 + 5 * c, 1.5708f * c, CRIMSON, BOX);
        if (settings_) {
            hit(x, y, w, h, hid(PANEL));
            hit(x + 8, y + 8, 48, 48, hid(GEAR));
        } else {
            hit(1002, 30, 54, 54, hid(GEAR));
        }
        float a = std::clamp((c - 0.35f) / 0.65f, 0.f, 1.f);
        if (a <= 0) return;
        g.save();
        g.clip(x, y, w, h, r);
        g.text(848, 50, "Settings", 20, 400, fade(DIM, a));
        stroke(g, {{1012, 50}, {1032, 70}}, 4.5f, fade(WHITE, a));
        stroke(g, {{1032, 50}, {1012, 70}}, 4.5f, fade(WHITE, a));
        g.text(798, 105, "Start with Windows", 13, 400, fade(WHITE, a));
        toggle(g, dStart_, 976, 100, m.startup, DARK, a);
        g.text(798, 141, "Close to tray", 13, 400, fade(WHITE, a));
        toggle(g, dTray_, 976, 136, m.toTray, DARK, a);
        g.restore();
        if (settings_) {
            hit(1000, 40, 44, 44, hid(SET_CLOSE));
            hit(798, 96, 242, 34, hid(STARTUP));
            hit(798, 132, 242, 34, hid(TOTRAY));
        }
    }

    void windowButtons(Gfx& g) {
        auto grow = [&](int key, int id, float cx, float cy) {
            float s = 1 + 0.15f * tw(dGrow_[key], hover_ == id ? 1.f : 0.f, .15);
            g.save();
            g.translate(cx, cy);
            g.scale(s);
            g.translate(-cx, -cy);
        };
        grow(1, hid(MIN), 1098, 76);
        rect(g, 1075, 72, 46, 7, 3.5f, EDGE);
        g.restore();
        hit(1070, 58, 56, 36, hid(MIN));

        grow(2, hid(MAXBTN), 1160, 57);
        if (maximized) {  // two stacked squares: back to a window
            rect(g, 1150, 37, 30, 30, 6, EDGE);
            rect(g, 1137, 44, 36, 36, 9, BG);
            rect(g, 1140, 47, 30, 30, 6, EDGE);
        } else {
            rect(g, 1140, 37, 40, 40, 7, EDGE);
        }
        g.restore();
        hit(1140, 37, 40, 40, hid(MAXBTN));

        grow(3, hid(CLOSE), 1225, 57);
        stroke(g, {{1208, 40}, {1242, 74}}, 8, ACCENT);
        stroke(g, {{1242, 40}, {1208, 74}}, 8, ACCENT);
        g.restore();
        hit(1201, 33, 48, 48, hid(CLOSE));
    }
};

}  // namespace ui
