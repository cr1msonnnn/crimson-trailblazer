// Platform-independent trail simulation and rasterizer.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace trail {

struct Point { float x, y; double t; };

struct Settings {
    int style = 0;   // 0 = glow ribbon, 1 = classic dots
    int color = 0;   // index into kColors, kRainbow = rainbow
    int length = 1;  // 0 short, 1 medium, 2 long
    int size = 1;    // 0 small, 1 medium, 2 large
};

constexpr int kRainbow = 5;
constexpr float kColors[5][3] = {
    {60, 200, 255}, {255, 90, 180}, {255, 190, 40}, {170, 110, 255}, {120, 255, 130}};
constexpr double kLifetimes[3] = {0.12, 0.22, 0.45};
constexpr float kRadii[3] = {9.f, 14.f, 21.f};

struct Canvas {
    uint32_t* px;          // premultiplied BGRA, top-down
    int stride, w, h;
    float originX, originY;
};

// An image from an imported skin.
struct Sprite {
    int w = 0, h = 0;
    float density = 1;         // 2 for @2x images
    std::vector<uint32_t> px;  // premultiplied BGRA, top-down
    bool empty() const { return px.empty(); }
};

struct Skin {
    Sprite cursor, trail;  // either may be empty, then the built-in one is used
    std::string name;      // UTF-8
};

// How much bigger or smaller than medium each size is.
inline float sizeScale(int size) { return kRadii[size] / kRadii[1]; }

// A resized copy, never wider or taller than maxSide.
inline Sprite resize(const Sprite& s, float factor, int maxSide) {
    Sprite out;
    if (s.empty()) return out;
    factor = std::min(factor, (float)maxSide / std::max(s.w, s.h));
    out.w = std::max(1, (int)std::lround(s.w * factor));
    out.h = std::max(1, (int)std::lround(s.h * factor));
    out.px.resize((size_t)out.w * out.h);
    // Average several bilinear samples per pixel so shrinking stays smooth.
    float sx = (float)s.w / out.w, sy = (float)s.h / out.h;
    int n = std::clamp((int)std::ceil(std::max(sx, sy)), 1, 8);
    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            float sum[4] = {};
            for (int j = 0; j < n; ++j) {
                for (int i = 0; i < n; ++i) {
                    float u = std::clamp((x + (i + 0.5f) / n) * sx - 0.5f, 0.f, s.w - 1.f);
                    float v = std::clamp((y + (j + 0.5f) / n) * sy - 0.5f, 0.f, s.h - 1.f);
                    int u0 = (int)u, v0 = (int)v;
                    int u1 = std::min(u0 + 1, s.w - 1), v1 = std::min(v0 + 1, s.h - 1);
                    float fu = u - u0, fv = v - v0;
                    const uint32_t q[4] = {s.px[(size_t)v0 * s.w + u0], s.px[(size_t)v0 * s.w + u1],
                                           s.px[(size_t)v1 * s.w + u0], s.px[(size_t)v1 * s.w + u1]};
                    const float k[4] = {(1 - fu) * (1 - fv), fu * (1 - fv), (1 - fu) * fv, fu * fv};
                    for (int c = 0; c < 4; ++c)
                        for (int m = 0; m < 4; ++m) sum[c] += k[m] * (q[m] >> (8 * c) & 255);
                }
            }
            uint32_t v = 0;
            for (int c = 0; c < 4; ++c) v |= (uint32_t)(sum[c] / (n * n) + 0.5f) << (8 * c);
            out.px[(size_t)y * out.w + x] = v;
        }
    }
    return out;
}

// Draws the sprite centred on (x, y), underneath what is already there.
inline void stamp(Canvas& c, const Sprite& s, float x, float y, float alpha) {
    int left = (int)std::floor(x - c.originX - s.w / 2.f + 0.5f);
    int top = (int)std::floor(y - c.originY - s.h / 2.f + 0.5f);
    uint32_t fadeBy = (uint32_t)(std::clamp(alpha, 0.f, 1.f) * 255.f + 0.5f);
    for (int j = std::max(0, -top); j < std::min(s.h, c.h - top); ++j) {
        uint32_t* row = c.px + (size_t)(top + j) * c.stride;
        for (int i = std::max(0, -left); i < std::min(s.w, c.w - left); ++i) {
            uint32_t src = s.px[(size_t)j * s.w + i], dst = row[left + i];
            uint32_t k = fadeBy * (255 - (dst >> 24));
            if (!(src >> 24) || !k) continue;
            uint32_t out = 0;
            for (int shift = 0; shift < 32; shift += 8)
                out |= ((dst >> shift & 255) + (src >> shift & 255) * k / 65025) << shift;
            row[left + i] = out;
        }
    }
}

inline void hueToRgb(float hue, float out[3]) {
    for (int i = 0; i < 3; ++i) {
        float k = std::fmod(hue + (i == 0 ? 0.f : i == 1 ? 4.f : 2.f), 6.f);
        float v = std::clamp(std::fabs(k - 3.f) - 1.f, 0.f, 1.f);
        out[i] = 60.f + 195.f * v;
    }
}

// A tapered capsule. Overlaps keep the strongest alpha, so joints never band.
inline void capsule(Canvas& c, float ax, float ay, float ra, float aa, float bx,
                    float by, float rb, float ab, const float rgb[3]) {
    ax -= c.originX; bx -= c.originX; ay -= c.originY; by -= c.originY;
    float R = std::max(ra, rb);
    int x0 = std::max(0, (int)std::floor(std::min(ax, bx) - R));
    int y0 = std::max(0, (int)std::floor(std::min(ay, by) - R));
    int x1 = std::min(c.w - 1, (int)std::ceil(std::max(ax, bx) + R));
    int y1 = std::min(c.h - 1, (int)std::ceil(std::max(ay, by) + R));
    float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    float inv = len2 > 0.0001f ? 1.f / len2 : 0.f;
    for (int y = y0; y <= y1; ++y) {
        uint32_t* row = c.px + (size_t)y * c.stride;
        for (int x = x0; x <= x1; ++x) {
            float px = x + 0.5f - ax, py = y + 0.5f - ay;
            float t = std::clamp((px * dx + py * dy) * inv, 0.f, 1.f);
            float ex = px - dx * t, ey = py - dy * t, d2 = ex * ex + ey * ey;
            float r = ra + (rb - ra) * t;
            if (d2 >= r * r) continue;
            float d = std::sqrt(d2);
            float fall = 1.f - d / r;
            float core = std::clamp(r * 0.42f - d + 0.5f, 0.f, 1.f);
            float alpha = (aa + (ab - aa) * t) * std::max(core, std::min(1.f, fall * (0.45f + 0.65f * fall)));
            uint32_t a = (uint32_t)(alpha * 255.f + 0.5f);
            if (a <= (row[x] >> 24)) continue;
            float age = aa + (ab - aa) * t;
            float white = core * 0.6f * age * age;
            uint32_t R8 = (uint32_t)((rgb[0] + (255 - rgb[0]) * white) * alpha);
            uint32_t G8 = (uint32_t)((rgb[1] + (255 - rgb[1]) * white) * alpha);
            uint32_t B8 = (uint32_t)((rgb[2] + (255 - rgb[2]) * white) * alpha);
            row[x] = (a << 24) | (R8 << 16) | (G8 << 8) | B8;
        }
    }
}

// The dot cursor, centred in an n x n image. Straight (not premultiplied)
// alpha, which is what Windows cursors and icons expect.
inline void dot(uint32_t* px, int n, float radius, int color) {
    const float core = radius * 0.5f, mid = n / 2.f;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            float dx = x + 0.5f - mid, dy = y + 0.5f - mid;
            float d = std::sqrt(dx * dx + dy * dy);
            float solid = std::clamp(core - d + 0.5f, 0.f, 1.f);
            float fall = std::clamp(1.f - (d - core) / (radius - core), 0.f, 1.f);
            float alpha = std::max(solid, 0.85f * fall * fall);
            float white = solid * std::clamp(1.2f - (d * d) / (core * core), 0.f, 1.f);
            float rgb[3];
            if (color == kRainbow)
                hueToRgb((std::atan2(dy, dx) + 3.14159265f) * 0.95492966f, rgb);
            else
                for (int j = 0; j < 3; ++j) rgb[j] = kColors[color][j];
            uint32_t out = (uint32_t)(alpha * 255.f + 0.5f) << 24;
            for (int j = 0; j < 3; ++j)
                out |= (uint32_t)(rgb[j] + (255 - rgb[j]) * white) << (16 - 8 * j);
            px[y * n + x] = out;
        }
    }
}

class Trail {
public:
    std::deque<Point> pts;

    void add(float x, float y, double now) {
        if (!pts.empty()) {
            float dx = x - pts.back().x, dy = y - pts.back().y;
            if (dx * dx + dy * dy < 1.f) return;
        }
        pts.push_back({x, y, now});
        if (pts.size() > 256) pts.pop_front();
    }

    // Drop expired points, keeping one so the tail shrinks smoothly.
    void prune(double now, const Settings& s) {
        double life = kLifetimes[s.length];
        while (pts.size() > 1 && now - pts[1].t >= life) pts.pop_front();
    }

    bool visible(double now, const Settings& s) const {
        return pts.size() > 1 && now - pts.back().t < kLifetimes[s.length];
    }

    bool bounds(float pad, float& x0, float& y0, float& x1, float& y1) const {
        if (pts.empty()) return false;
        x0 = x1 = pts[0].x; y0 = y1 = pts[0].y;
        for (const Point& p : pts) {
            x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
            y0 = std::min(y0, p.y); y1 = std::max(y1, p.y);
        }
        // Splines can bulge slightly past their control points.
        float bx = pad + (x1 - x0) * 0.08f, by = pad + (y1 - y0) * 0.08f;
        x0 -= bx; y0 -= by; x1 += bx; y1 += by;
        return true;
    }

    // With a sprite (already at its final size) it is stamped along the path
    // in place of the built-in ribbon or dots.
    void draw(Canvas& c, double now, const Settings& s, float scale,
              const Sprite* sprite = nullptr) const {
        if (!visible(now, s)) return;
        const double life = kLifetimes[s.length];
        const float radius = kRadii[s.size] * scale;
        const int n = (int)pts.size();
        float carry = 0;  // distance since the last dot
        const float gap = sprite ? std::max(2.f, std::min(sprite->w, sprite->h) * 0.2f) : 0;

        // Walk from the head backwards so dots stay anchored to the cursor.
        for (int i = n - 2; i >= 0; --i) {
            const Point& p0 = pts[std::min(i + 2, n - 1)];
            const Point& p1 = pts[i + 1];
            const Point& p2 = pts[i];
            const Point& p3 = pts[std::max(i - 1, 0)];
            float len = std::hypot(p2.x - p1.x, p2.y - p1.y);
            int steps = std::max(1, (int)(len / (s.style == 0 ? 6.f : 3.f)));
            float px = p1.x, py = p1.y;
            double pt = p1.t;
            for (int k = 1; k <= steps; ++k) {
                float u = (float)k / steps, u2 = u * u, u3 = u2 * u;
                auto spline = [&](float a, float b, float cc, float d) {
                    return 0.5f * (2 * b + (cc - a) * u + (2 * a - 5 * b + 4 * cc - d) * u2 +
                                   (3 * b - a - 3 * cc + d) * u3);
                };
                float qx = spline(p0.x, p1.x, p2.x, p3.x);
                float qy = spline(p0.y, p1.y, p2.y, p3.y);
                double qt = p1.t + (p2.t - p1.t) * u;

                float f0 = std::clamp(1.f - (float)((now - pt) / life), 0.f, 1.f);
                float f1 = std::clamp(1.f - (float)((now - qt) / life), 0.f, 1.f);
                float rgb[3];
                if (s.color == kRainbow)
                    hueToRgb((float)std::fmod(qt * 14.0, 6.0), rgb);
                else
                    for (int j = 0; j < 3; ++j) rgb[j] = kColors[s.color][j];

                if (f0 > 0.f || f1 > 0.f) {
                    if (sprite) {
                        carry += std::hypot(qx - px, qy - py);
                        if (carry >= gap) {
                            carry = 0;
                            stamp(c, *sprite, qx, qy, f1);
                        }
                    } else if (s.style == 0) {
                        capsule(c, px, py, radius * (0.35f + 0.65f * f0), f0,
                                qx, qy, radius * (0.35f + 0.65f * f1), f1, rgb);
                    } else {
                        carry += std::hypot(qx - px, qy - py);
                        if (carry >= radius * 0.9f) {
                            carry = 0;
                            float r = radius * (0.45f + 0.45f * f1);
                            capsule(c, qx, qy, r, f1, qx, qy, r, f1, rgb);
                        }
                    }
                }
                px = qx; py = qy; pt = qt;
            }
        }
    }
};

}  // namespace trail
