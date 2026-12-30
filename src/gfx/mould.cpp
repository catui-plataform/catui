#include "gfx/mould.hpp"

#include <algorithm>
#include <cmath>

namespace catui {
namespace {

constexpr float kLightX = -0.45f, kLightY = -0.9f;

float threshold(int x, int y) {
    static constexpr int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    return (float(bayer[y & 3][x & 3]) + 0.5f) / 16;
}

// light: -1 is the darkest shade of the color and 1 the brightest.
Color shade(Color c, float light) {
    const float k = std::clamp(light, -1.f, 1.f);
    static constexpr float kDark[3] = {0.288f, 0.275f, 0.336f};  // Shadows are a little blue.
    Color out = 0xff000000u;
    for (int i = 0; i < 3; ++i) {
        const float v = float(c >> (8 * i) & 255) / 255;
        const float to = k >= 0 ? std::min(1.f, v * 0.55f + 0.5f) : v * kDark[i];
        out |= uint32_t(std::lround((v + (to - v) * std::fabs(k)) * 255)) << (8 * i);
    }
    return out;
}

// How much the edge of the shape faces the light at a point, from -1 to 1.
float facing(const Solid& s, float x, float y) {
    return (s.at(x + 0.5f, y) - s.at(x - 0.5f, y)) * kLightX + (s.at(x, y + 0.5f) - s.at(x, y - 0.5f)) * kLightY;
}

}  // namespace

Solid Solid::box(float x, float y, float w, float h, const std::array<float, 4>& radii) {
    Solid s;
    s.boxes_.push_back({x + w / 2, y + h / 2, w, h, radii});
    return s;
}
Solid Solid::box(float x, float y, float w, float h, float radius) { return box(x, y, w, h, {radius, radius, radius, radius}); }
Solid Solid::circle(float cx, float cy, float radius) { return box(cx - radius, cy - radius, 2 * radius, 2 * radius, radius); }
Solid Solid::pill(float cx, float cy, float w, float h, float degrees) { return box(cx - w / 2, cy - h / 2, w, h, std::min(w, h) / 2).turned(degrees); }
Solid Solid::cross(float cx, float cy, float size, float arm, float radius) {
    return box(cx - size / 2, cy - arm / 2, size, arm, radius).add(box(cx - arm / 2, cy - size / 2, arm, size, radius));
}
Solid& Solid::add(const Solid& other) { return boxes_.insert(boxes_.end(), other.boxes_.begin(), other.boxes_.end()), *this; }

Solid Solid::turned(float degrees) const {
    Solid out = *this;
    const float a = degrees * 3.14159265f / 180, cs = std::cos(a), sn = std::sin(a);
    const float ox = boxes_.front().cx, oy = boxes_.front().cy;
    for (Box& b : out.boxes_) {
        const float x = b.cx - ox, y = b.cy - oy, was = b.cos;
        b.cx = ox + x * cs - y * sn, b.cy = oy + x * sn + y * cs;
        b.cos = b.cos * cs - b.sin * sn, b.sin = b.sin * cs + was * sn;
    }
    return out;
}

float Solid::at(float x, float y) const {
    float least = 1e9f;
    for (const Box& b : boxes_) {
        const float dx = x - b.cx, dy = y - b.cy;
        const float px = dx * b.cos + dy * b.sin, py = dy * b.cos - dx * b.sin;
        // a corner can be taller than half of the box if the one on the same side leaves room for it
        const float top = b.radii[px < 0 ? 0 : 1], bottom = b.radii[px < 0 ? 3 : 2];
        const bool upper = py < top - b.h / 2;
        const float r = upper ? top : bottom, qx = std::fabs(px) - b.w / 2 + r, qy = (upper ? -py : py) - b.h / 2 + r;
        const float out = qx > 0 && qy > 0 ? std::sqrt(qx * qx + qy * qy) - r : std::max(std::fabs(px) - b.w / 2, std::fabs(py) - b.h / 2);
        least = std::min(least, out);
    }
    return least;
}

Rect Solid::bounds() const {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Box& b : boxes_) {
        const float w = (std::fabs(b.w * b.cos) + std::fabs(b.h * b.sin)) / 2, h = (std::fabs(b.w * b.sin) + std::fabs(b.h * b.cos)) / 2;
        x0 = std::min(x0, b.cx - w), y0 = std::min(y0, b.cy - h), x1 = std::max(x1, b.cx + w), y1 = std::max(y1, b.cy + h);
    }
    const int x = int(std::floor(x0)), y = int(std::floor(y0));
    return {x, y, int(std::ceil(x1)) - x, int(std::ceil(y1)) - y};
}

Mould::Mould(const Image& from, const Rect& area) : area_(area), image_(area.w, area.h) {
    const Rect in = intersect(area, {0, 0, from.w, from.h});
    for (int y = in.y; y < in.bottom(); ++y)
        for (int x = in.x; x < in.right(); ++x) image_.at(x - area.x, y - area.y) = from.at(x, y);
}

template <class Paint>
void Mould::each(const Rect& where, Paint paint) {
    const Rect in = intersect(where, area_);
    for (int y = in.y; y < in.bottom(); ++y)
        for (int x = in.x; x < in.right(); ++x) paint(x, y, float(x) + 0.5f, float(y) + 0.5f);
}

void Mould::put(int x, int y, Color c, float alpha) {
    Color& p = image_.at(x - area_.x, y - area_.y);
    p = over(see_through(c, std::clamp(alpha, 0.f, 1.f)), p);
}

void Mould::plastic(const Solid& s, Color c, const Plastic& p) {
    const Rect all = s.bounds();
    each(all, [&](int x, int y, float fx, float fy) {
        const float d = s.at(fx, fy);
        if (d >= 0) return;
        float light = p.top + (p.bottom - p.top) * (fy - float(all.y)) / float(std::max(1, all.h));
        const bool rim = d > -1.05f && p.rim > 0;
        const float face = rim || d > -p.bevel ? facing(s, fx, fy) : 0;
        if (d > -p.bevel) light += p.edge * (1 + d / p.bevel) * face;
        const float steps = float(p.steps);
        put(x, y, shade(c, std::floor(light * steps + (p.dithered ? threshold(x, y) : 0.5f)) / steps), 1);
        if (rim && face > 0.25f) put(x, y, rgb(0xffffff), p.rim);
        else if (rim && face < -0.25f) put(x, y, rgb(0), p.rim * 0.7f);
    });
}

void Mould::recess(const Solid& s, Color c, float depth, float rim) {
    each(s.bounds().grown(2), [&](int x, int y, float fx, float fy) {
        const float d = s.at(fx, fy);
        if (d >= 1.05f) return;
        const float face = d > -4 ? facing(s, fx, fy) : 0;
        if (d < 0) put(x, y, shade(c, std::floor((-depth - 0.3f * std::clamp(1 + d / 4, 0.f, 1.f) * face) * 14 + threshold(x, y)) / 14), 1);
        else if (face < -0.2f) put(x, y, rgb(0xffffff), rim);
        else if (face > 0.2f) put(x, y, rgb(0), rim * 0.8f);
    });
}

void Mould::fill(const Solid& s, Color c, float alpha) {
    each(s.bounds(), [&](int x, int y, float fx, float fy) {
        if (s.at(fx, fy) < 0) put(x, y, c, alpha);
    });
}

void Mould::button(const Solid& s, Color c, int tall, bool pressed, bool dome) {
    constexpr float kGap = 2;
    const Rect all = s.bounds();
    const float side = float(tall), down = pressed ? side - 1 : 0;
    const Color dark = shade(c, -0.72f);
    each({all.x - 4, all.y - 4, all.w + 8, all.h + 8 + tall}, [&](int x, int y, float fx, float fy) {
        const float gap = std::min(s.at(fx, fy), s.at(fx, fy - side)) - kGap;
        if (gap < 0) put(x, y, rgb(0x05050d), 0.62f);
        else if (gap < 1.05f && fy > float(all.cy()) + side) put(x, y, rgb(0xffffff), 0.18f);
        for (float k = down; k <= side; ++k)
            if (s.at(fx, fy - k) < 0) {
                put(x, y, dark, 1);
                break;
            }
    });
    const Plastic look{pressed ? -0.24f : 0.18f, pressed ? -0.36f : -0.12f, dome ? 9.f : 3.f, dome ? 0.5f : 0.35f, pressed ? 0.2f : 0.5f, 9, dome};
    each(all.moved(0, int(down)), [&](int x, int y, float fx, float fy) {
        const float d = s.at(fx, fy - down);
        if (d >= 0) return;
        float light = look.top + (look.bottom - look.top) * (fy - down - float(all.y)) / float(std::max(1, all.h));
        const float face = d > -look.bevel ? facing(s, fx, fy - down) : 0;
        if (d > -look.bevel) light += look.edge * (1 + d / look.bevel) * face;
        put(x, y, shade(c, std::floor(light * 9 + (dome ? threshold(x, y) : 0.5f)) / 9), 1);
        if (d > -1.05f && face > 0.25f) put(x, y, rgb(0xffffff), look.rim);
        else if (d > -1.05f && face < -0.25f) put(x, y, rgb(0), look.rim * 0.7f);
        if (!dome || pressed) return;
        const float r = float(all.w) / 2, gx = fx - float(all.x) - r * 0.72f, gy = (fy - float(all.y) - r * 0.5f) * 1.9f;
        if (gx * gx + gy * gy < r * r * 0.176f) put(x, y, rgb(0xffffff), 0.16f);
    });
}

void Mould::glass(const Solid& s, float opacity, bool pressed, Color light) {
    constexpr float kGlow = 9;
    each(s.bounds().grown(int(kGlow)), [&](int x, int y, float fx, float fy) {
        const float d = s.at(fx, fy);
        if (d >= kGlow) return;
        if (d >= 0) {
            if (pressed && threshold(x, y) < (1 - d / kGlow) * 0.8f) put(x, y, light, 0.5f);
            else if (!pressed && d < 1.05f) put(x, y, rgb(0), 0.6f * opacity);
            return;
        }
        if (pressed) put(x, y, light, 0.6f);
        else put(x, y, rgb(0x12141b), 0.73f * opacity);
        if (d > -1.05f) put(x, y, rgb(0xffffff), (facing(s, fx, fy) > 0.3f ? 1.05f : 0.63f) * (0.3f + 0.7f * opacity));
    });
}

void Mould::triangle(float cx, float cy, float size, int dx, int dy, Color c, float alpha) {
    const float half = size / 2;
    each({int(cx - half) - 1, int(cy - half) - 1, int(size) + 3, int(size) + 3}, [&](int x, int y, float fx, float fy) {
        const float along = (fx - cx) * float(dx) + (fy - cy) * float(dy), across = std::fabs(dx ? fy - cy : fx - cx);
        if (along > -half && along < half && across < half - along) put(x, y, c, alpha);
    });
}

void Mould::keep_button(const Solid& s, int tall) {
    each(area_, [&](int x, int y, float fx, float fy) {
        if (std::min(s.at(fx, fy), s.at(fx, fy - float(tall))) >= 3) image_.at(x - area_.x, y - area_.y) = 0;
    });
}

}  // namespace catui
