#include "gfx/model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace catui {
namespace {

struct V3 {
    float x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 unit(V3 a) { return a * (1 / std::max(1e-6f, std::sqrt(dot(a, a)))); }

struct Light3 {  // Can go above 1 before being converted.
    float r = 0, g = 0, b = 0;
};
Light3 light_of(Color c) {
    constexpr float k = 1.f / 255;
    return {float(c & 255) * k, float(c >> 8 & 255) * k, float(c >> 16 & 255) * k};
}

float power48(float x) { return x *= x, x *= x, x *= x, x *= x, x * x * x; }

// Fractional part of a positive number. floor and fmod are function calls on baseline x86-64, which
// is too slow for every pixel.
float past_whole(float x) { return x - float(int(x)); }

// t from 0 to 1, violet to red and back.
Light3 rainbow(float t) {
    t = past_whole(t);
    auto wave = [&](float at) { return std::clamp(1.5f - std::fabs(past_whole(t - at + 1.5f) - 0.5f) * 4.2f, 0.f, 1.f); };
    return {wave(0.83f) + 0.25f * wave(0.05f), wave(0.5f), wave(0.17f)};
}

// Environment for reflections: dark, with a large soft light above and a thin one at the side.
float room(V3 r) {
    auto lamp = [](float d, float middle, float wide) { return std::clamp(1.6f - std::fabs(d - middle) / wide * 1.6f, 0.f, 1.f); };
    return lamp(r.y + r.x * 0.35f, -0.62f, 0.13f) * 0.8f + lamp(r.y + r.x * 0.35f, -0.36f, 0.035f) * 0.45f + lamp(r.x, -0.8f, 0.08f) * 0.4f;
}

}  // namespace

void Model::finish() {
    for (Layer& l : layers) {
        l.lean_x.assign(size_t(w) * size_t(h), 0), l.lean_y = l.lean_x;
        auto high = [&](int x, int y) {  // Height including a rounded edge of 2 pixels.
            if (x < 0 || y < 0 || x >= w || y >= h || !(l.color.at(x, y) >> 24)) return -1.6f;
            return l.relief.empty() ? 0.f : l.relief[size_t(y) * size_t(w) + size_t(x)];
        };
        int x0 = w, y0 = h, x1 = 0, y1 = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (!(l.color.at(x, y) >> 24)) continue;
                x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
                const size_t at = size_t(y) * size_t(w) + size_t(x);
                l.lean_x[at] = std::clamp((high(x - 1, y) - high(x + 1, y)) * 0.45f, -1.f, 1.f);
                l.lean_y[at] = std::clamp((high(x, y - 1) - high(x, y + 1)) * 0.45f, -1.f, 1.f);
            }
        l.full = x1 > x0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
    }
}

Image draw_model(const Model& m, int size, float scale, float yaw, float pitch, float roll) {
    Image out(size, size);
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
    // Rotates to screen space (x right, y down, z towards the viewer).
    auto turn = [&](V3 v) {
        v = {v.x * cr - v.y * sr, v.x * sr + v.y * cr, v.z};
        v = {v.x * cy + v.z * sy, v.y, -v.x * sy + v.z * cy};
        return V3{v.x, v.y * cp - v.z * sp, v.y * sp + v.z * cp};
    };
    const V3 ax = turn({1, 0, 0}), ay = turn({0, 1, 0}), az = turn({0, 0, 1});
    auto own = [&](V3 v) { return V3{dot(v, ax), dot(v, ay), dot(v, az)}; };
    const V3 lamp = unit({-0.45f, -0.75f, 0.65f});
    const float far = float(m.h) * 4.2f;
    const V3 eye = own({0, 0, far});
    struct Hit {
        float t;
        const Model::Layer* layer;
        V3 normal, at;
        bool leaving;
    };
    std::vector<Hit> hits;
    // Front to back, so we can stop at the first solid layer.
    std::vector<const Model::Layer*> nearest;
    for (const Model::Layer& l : m.layers) nearest.push_back(&l);
    std::sort(nearest.begin(), nearest.end(), [&](auto* a, auto* b) { return az.z > 0 ? a->front > b->front : a->back < b->back; });
    // Bounding box on screen, from the 8 corners.
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, thick = 1;
    for (const Model::Layer& l : m.layers) thick = std::max({thick, std::fabs(l.back), std::fabs(l.front)});
    for (int k = 0; k < 8; ++k) {
        const V3 p = ax * ((k & 1 ? 0.5f : -0.5f) * float(m.w)) + ay * ((k & 2 ? 0.5f : -0.5f) * float(m.h)) + az * (k & 4 ? thick : -thick);
        const float near = far / std::max(1.f, far - p.z) * scale;
        x0 = std::min(x0, p.x * near), x1 = std::max(x1, p.x * near), y0 = std::min(y0, p.y * near), y1 = std::max(y1, p.y * near);
    }
    const int middle = size / 2, left_x = std::max(0, middle + int(x0) - 2), right_x = std::min(size, middle + int(x1) + 3);
    for (int py = std::max(0, middle + int(y0) - 2); py < std::min(size, middle + int(y1) + 3); ++py)
        for (int px = left_x; px < right_x; ++px) {
            const V3 way = unit(V3{(float(px) + 0.5f - float(size) / 2) / scale, (float(py) + 0.5f - float(size) / 2) / scale, 0} + V3{0, 0, -far});
            const V3 d = own(way);
            const float once[3] = {1 / d.x, 1 / d.y, 1 / d.z};
            hits.clear();
            float stop = 1e9f;
            for (const Model::Layer* of : nearest) {
                const Model::Layer& l = *of;
                // Intersect the ray with both faces and the image bounds.
                const float half_w = float(m.w) / 2, half_h = float(m.h) / 2;
                float from = 0, to = 1e9f;
                int through = 2;
                const std::array<std::array<float, 4>, 3> slabs{{{eye.x, d.x, float(l.full.x) - half_w, float(l.full.right()) - half_w}, {eye.y, d.y, float(l.full.y) - half_h, float(l.full.bottom()) - half_h}, {eye.z, d.z, l.back, l.front}}};
                for (int k = 0; k < 3; ++k) {
                    const auto [o, v, a, b] = slabs[size_t(k)];
                    if (std::fabs(v) < 1e-6f) {
                        if (o < a || o > b) to = -1;
                        continue;
                    }
                    const float ta = (a - o) * once[k], tb = (b - o) * once[k], t0 = std::min(ta, tb), t1 = std::max(ta, tb);
                    if (t0 > from) from = t0, through = k;
                    to = std::min(to, t1);
                }
                if (from >= to || from > stop) continue;
                auto solid = [&](V3 p) {
                    const float x = p.x + half_w, y = p.y + half_h;
                    return x >= 0 && y >= 0 && x < float(m.w) && y < float(m.h) && l.color.at(int(x), int(y)) >> 24;
                };
                const float flat = std::sqrt(d.x * d.x + d.y * d.y), step = flat > 1e-4f ? 0.5f / flat : to - from;
                bool in = false;
                for (float t = from + 1e-3f; t < to; t += step) {
                    const V3 p = eye + d * t;
                    if (solid(p) == in) continue;
                    in = !in;
                    V3 n{0, 0, d.z < 0 ? 1.f : -1.f};
                    if (t > from + 2e-3f || through != 2) {
                        float nx = 0, ny = 0;
                        for (int dy = -2; dy <= 2; ++dy)
                            for (int dx = -2; dx <= 2; ++dx)
                                if (!solid(p + V3{float(dx), float(dy), 0})) nx += float(dx), ny += float(dy);
                        n = std::fabs(nx) + std::fabs(ny) > 0 ? unit({nx, ny, 0}) : V3{-d.x, -d.y, 0};
                        if (!in) n = n * -1.f;
                    }
                    hits.push_back({t, &l, n, p, !in});
                    if (l.kind != Model::Layer::Clear) stop = std::min(stop, t);
                    if (l.kind != Model::Layer::Clear || !in) break;
                }
                if (in && l.kind == Model::Layer::Clear) hits.push_back({to, &l, {0, 0, d.z < 0 ? 1.f : -1.f}, eye + d * to, true});
            }
            if (hits.empty()) continue;
            if (hits.size() > 1) std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.t < b.t; });
            Light3 sum;
            float left = 1;
            for (const Hit& hit : hits) {
                const Model::Layer& l = *hit.layer;
                const int x = std::clamp(int(hit.at.x + float(m.w) / 2), 0, m.w - 1), y = std::clamp(int(hit.at.y + float(m.h) / 2), 0, m.h - 1);
                const size_t at = size_t(y) * size_t(m.w) + size_t(x);
                V3 n = hit.normal;
                const bool face = std::fabs(n.z) > 0.5f;
                if (face) n = {l.lean_x[at], l.lean_y[at], n.z};
                n = unit(ax * n.x + ay * n.y + az * n.z);
                if (dot(n, way) > 0) n = n * -1.f;
                const V3 back = way * -1.f, half = unit(lamp + back);
                const float lit = std::max(0.f, dot(n, lamp)), spot = power48(std::max(0.f, dot(n, half))), away = 1 - std::clamp(dot(n, back), 0.f, 1.f), edge = away * away * away;
                const V3 mirror = way + n * (-2 * dot(way, n));
                const float gloss = l.shine * (spot * 0.9f + room(mirror) * 0.45f) * (face ? 1.f : 0.35f);
                const Color ink = l.color.at(x, y);
                Light3 c = light_of(ink);
                if (l.kind == Model::Layer::Clear) {
                    // Translucent layers are darker at the edges, where the material is thicker.
                    const float body = std::clamp((l.body + edge * 0.5f + (face ? 0.f : 0.32f)) * (hit.leaving ? 0.55f : 1.f), 0.f, 1.f), k = 0.62f + 0.5f * lit + (face ? 0.f : 0.3f);
                    const float add = hit.leaving ? 0.f : gloss * 0.9f + edge * 0.2f;
                    sum.r += left * (c.r * k * body + add), sum.g += left * (c.g * k * body + add), sum.b += left * (c.b * k * body + add);
                    left *= 1 - body;
                    continue;
                }
                float k = 0.4f + 0.62f * lit;
                float add = gloss + (face ? edge * 0.08f : 0.f);
                if (l.kind == Model::Layer::Mirror && face) {
                    // The tracks of a disc diffract light into rainbow colors, in the two
                    // directions perpendicular to them.
                    const float rx = hit.at.x, ry = hit.at.y, r = std::max(1.f, std::sqrt(rx * rx + ry * ry));
                    const V3 out_way = unit(ax * (rx / r) + ay * (ry / r)), along = unit(ax * (-ry / r) + ay * (rx / r));
                    const float across = dot(half, along), order = dot(half, out_way);
                    const float fan = std::exp(-across * across * 26), wide = std::exp(-across * across * 5);
                    const Light3 hue = rainbow(std::fabs(order) * 2.6f + r / float(m.h) * 0.9f + 0.1f);
                    const float strong = fan * 0.62f + wide * 0.16f;
                    k = 0.35f + 0.4f * lit;
                    c = {c.r * k + hue.r * strong, c.g * k + hue.g * strong, c.b * k + hue.b * strong};
                    add = gloss * 0.45f + fan * 0.1f, k = 1;
                }
                sum.r += left * (c.r * k + add), sum.g += left * (c.g * k + add), sum.b += left * (c.b * k + add);
                left = 0;
                break;
            }
            if (left > 0.995f) continue;
            const float alpha = 1 - left;
            auto byte = [&](float v) { return uint32_t(std::clamp(v / alpha, 0.f, 1.f) * 255 + 0.5f); };
            out.at(px, py) = byte(sum.r) | byte(sum.g) << 8 | byte(sum.b) << 16 | uint32_t(alpha * 255 + 0.5f) << 24;
        }
    return out;
}

Color tint_of(const Image& picture) {
    // Histogram of 24 hues, weighted by saturation. Uses the average color of the strongest one.
    struct Hue {
        double weight = 0, r = 0, g = 0, b = 0;
    } hues[24];
    double grey = 0;
    for (size_t i = 0; i < picture.px.size(); i += 1 + picture.px.size() / 6000) {
        const Color p = picture.px[i];
        if ((p >> 24) < 128) continue;
        const float r = float(p & 255) / 255, g = float(p >> 8 & 255) / 255, b = float(p >> 16 & 255) / 255, high = std::max({r, g, b}), low = std::min({r, g, b}), span = high - low;
        grey += 0.02;
        if (span < 0.12f || high < 0.2f) continue;
        float h = high == r ? (g - b) / span : high == g ? 2 + (b - r) / span : 4 + (r - g) / span;
        if (h < 0) h += 6;
        Hue& of = hues[std::min(23, int(h * 4))];
        const double w = double(span) * span * high;
        of.weight += w, of.r += r * w, of.g += g * w, of.b += b * w;
    }
    const Hue* best = &hues[0];
    for (const Hue& h : hues)
        if (h.weight > best->weight) best = &h;
    if (best->weight <= grey * 0.4) return rgb(0x8fa3c4);
    float r = float(best->r / best->weight), g = float(best->g / best->weight), b = float(best->b / best->weight);
    const float up = 0.95f / std::max({r, g, b});
    auto byte = [&](float v) { return uint32_t(std::clamp(v * up, 0.f, 1.f) * 255); };
    return 0xff000000u | byte(b) << 16 | byte(g) << 8 | byte(r);
}

namespace {

using Inside = std::function<bool(float, float)>;  // Coordinates from 0 to 1.
Model::Layer layer(int w, int h, float back, float front, Color color, const Inside& in) {
    Model::Layer l;
    l.back = back, l.front = front, l.color = Image(w, h), l.relief.assign(size_t(w) * size_t(h), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (in((float(x) + 0.5f) / float(w), (float(y) + 0.5f) / float(h))) l.color.at(x, y) = color;
    return l;
}
void carve(Model::Layer& l, int w, float by, Color shade, const Inside& in) {
    const int h = l.color.h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (l.color.at(x, y) >> 24 && in((float(x) + 0.5f) / float(w), (float(y) + 0.5f) / float(h))) {
                l.relief[size_t(y) * size_t(w) + size_t(x)] += by;
                if (shade >> 24) l.color.at(x, y) = mix(l.color.at(x, y), shade | 0xff000000u, float(shade >> 24) / 255);
            }
}
bool box(float x, float y, float x0, float y0, float x1, float y1) { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
// Rounded rectangle for an area `wide` times as wide as tall.
Inside rounded(float x0, float y0, float x1, float y1, float r, float w) {
    return [=](float x, float y) {
        if (!box(x, y, x0, y0, x1, y1)) return false;
        const float dx = std::max({(x0 - x) * w + r, (x - x1) * w + r, 0.f}), dy = std::max({y0 - y + r, y - y1 + r, 0.f});
        return dx * dx + dy * dy <= r * r;
    };
}
void print(Model::Layer& l, const Image& picture, const Rect& to, const Inside& in) {
    const Image fit = picture.empty() ? Image() : cover_fit(picture, to.w, to.h);
    for (int y = std::max(0, to.y); y < std::min(l.color.h, to.bottom()); ++y)
        for (int x = std::max(0, to.x); x < std::min(l.color.w, to.right()); ++x) {
            if (!in((float(x) + 0.5f) / float(l.color.w), (float(y) + 0.5f) / float(l.color.h))) continue;
            if (!fit.empty()) {
                const Color p = fit.at(x - to.x, y - to.y);
                l.color.at(x, y) = mix(l.color.at(x, y) >> 24 ? l.color.at(x, y) : rgb(0xf0f0f4), p | 0xff000000u, float(p >> 24) / 255) | 0xff000000u;
            }
        }
}

}  // namespace

Model media_model(MediaShape shape, const Image& picture, Color tint, int h) {
    Model m;
    m.h = h;
    auto at = [&](float w_h) { m.w = int(std::lround(float(h) * w_h)); };
    auto place = [&](float x0, float y0, float x1, float y1) {
        const int x = int(std::lround(x0 * float(m.w))), y = int(std::lround(y0 * float(h)));
        return Rect{x, y, int(std::lround(x1 * float(m.w))) - x, int(std::lround(y1 * float(h))) - y};
    };
    const float u = float(h) / 100;  // 1% of the height, used for the thickness.
    using L = Model::Layer;
    // SD card with a translucent shell, circuit board, label and contacts.
    if (shape == MediaShape::Card) {
        at(0.78f);
        const Inside body = [](float x, float y) { return rounded(0, 0, 1, 1, 0.045f, 0.78f)(x, y) && (1 - x) * 0.78f + y > 0.17f && !(x < 0.035f && y > 0.25f && y < 0.4f); };
        const Inside inner = [=](float x, float y) { return box(x, y, 0.07f, 0.055f, 0.93f, 0.95f) && (1 - x) * 0.78f + y > 0.27f; };
        L shell = layer(m.w, h, -5.5f * u, 5.5f * u, tint, body);
        shell.kind = L::Clear, shell.body = 0.3f, shell.shine = 1;
        for (int k = 0; k < 4; ++k) carve(shell, m.w, -0.9f, 0, [=](float x, float y) { return box(x, y, 0.12f, 0.05f + 0.035f * float(k), 0.62f, 0.064f + 0.035f * float(k)); });
        carve(shell, m.w, -0.8f, 0, rounded(0.1f, 0.25f, 0.9f, 0.9f, 0.03f, 0.78f));
        L board = layer(m.w, h, -1.6f * u, -0.4f * u, mix(tint, rgb(0x0d3b2e), 0.62f), inner);
        for (int k = 0; k < 7; ++k)
            carve(board, m.w, 0.4f, see_through(rgb(0xe8c464), 0.6f), [=](float x, float y) { return box(x, y, 0.14f + 0.1f * float(k), 0.08f, 0.155f + 0.1f * float(k), 0.2f + 0.02f * float(k % 3)); });
        L chip = layer(m.w, h, -3.4f * u, 0.6f * u, rgb(0x15171d), [](float x, float y) { return box(x, y, 0.2f, 0.34f, 0.8f, 0.62f) || box(x, y, 0.3f, 0.7f, 0.62f, 0.86f); });
        L label = layer(m.w, h, 5.2f * u, 6.0f * u, rgb(0xf2f2f6), rounded(0.13f, 0.28f, 0.87f, 0.87f, 0.03f, 0.78f));
        print(label, picture, place(0.15f, 0.296f, 0.85f, 0.854f), rounded(0.15f, 0.296f, 0.85f, 0.854f, 0.022f, 0.78f));
        label.shine = 0.15f;
        L pins = layer(m.w, h, -5.9f * u, -5.2f * u, rgb(0xe9bd55), [](float x, float y) {
            const float k = (x - 0.1f) / 0.1f;
            return y > 0.06f && y < 0.24f && x > 0.1f && x < 0.8f && k - std::floor(k) < 0.68f;
        });
        pins.shine = 0.9f;
        L lock = layer(m.w, h, -1.5f * u, 1.5f * u, rgb(0xe8eaf0), [](float x, float y) { return box(x, y, 0, 0.255f, 0.05f, 0.32f); });
        m.layers = {std::move(shell), std::move(label), std::move(board), std::move(chip), std::move(pins), std::move(lock)};
    } else if (shape == MediaShape::Disc || shape == MediaShape::BlueDisc) {
        at(1);
        auto ring = [](float in, float out) { return [=](float x, float y) { const float r = std::hypot(x - 0.5f, y - 0.5f); return r >= in && r <= out; }; };
        const bool blue = shape == MediaShape::BlueDisc;
        L print_side = layer(m.w, h, 0.15f * u, 0.9f * u, rgb(0xd7dae2), ring(0.135f, 0.5f));
        print(print_side, picture, {0, 0, m.w, h}, ring(0.15f, 0.485f));
        print_side.shine = 0.42f;
        L silver = layer(m.w, h, -0.7f * u, 0.1f * u, blue ? rgb(0x39476e) : rgb(0x8f97a6), ring(0.135f, 0.5f));
        silver.kind = L::Mirror, silver.shine = 0.9f;
        carve(silver, m.w, 0, see_through(rgb(0xffffff), 0.35f), ring(0.17f, 0.18f));
        L hub = layer(m.w, h, -0.8f * u, 0.8f * u, blue ? rgb(0x9fb6e8) : rgb(0xdfe6f2), [=](float x, float y) { return ring(0.066f, 0.14f)(x, y); });
        hub.kind = L::Clear, hub.body = 0.4f, hub.shine = 1;
        carve(hub, m.w, 0.9f, 0, ring(0.1f, 0.112f));
        m.layers = {std::move(print_side), std::move(silver), std::move(hub)};
    } else if (shape == MediaShape::Snes) {
        // North American version: gray, with grooves on both sides and a label that wraps over the
        // top.
        at(1.52f);
        const Inside body = [](float x, float y) { return rounded(0, 0.06f, 1, 1, 0.05f, 1.52f)(x, y) || rounded(0.17f, 0, 0.83f, 0.5f, 0.06f, 1.52f)(x, y); };
        L shell = layer(m.w, h, -9 * u, 9 * u, rgb(0xb4b3bd), body);
        for (int side = 0; side < 2; ++side) {
            const float x0 = side ? 0.86f : 0.035f;
            for (int k = 0; k < 7; ++k) carve(shell, m.w, -1.2f, see_through(rgb(0x4a4a58), 0.35f), [=](float x, float y) { return box(x, y, x0, 0.2f + 0.105f * float(k), x0 + 0.105f, 0.235f + 0.105f * float(k)); });
        }
        carve(shell, m.w, -1.1f, see_through(rgb(0x5a5a68), 0.3f), rounded(0.185f, 0.05f, 0.815f, 0.84f, 0.05f, 1.52f));
        carve(shell, m.w, -0.8f, see_through(rgb(0x5a5a68), 0.25f), [](float x, float y) { return box(x, y, 0.36f, 0.9f, 0.64f, 0.93f); });
        L label = layer(m.w, h, 8.6f * u, 9.4f * u, rgb(0x2b2b34), rounded(0.2f, 0.075f, 0.8f, 0.815f, 0.04f, 1.52f));
        print(label, picture, place(0.212f, 0.095f, 0.788f, 0.795f), rounded(0.212f, 0.095f, 0.788f, 0.795f, 0.032f, 1.52f));
        label.shine = 0.35f, shell.shine = 0.22f;
        m.layers = {std::move(shell), std::move(label)};
    } else if (shape == MediaShape::Nes) {
        // Tall, with the label on the right and five grooves on the left.
        at(0.9f);
        L shell = layer(m.w, h, -6.5f * u, 6.5f * u, rgb(0x8b8a90), rounded(0, 0, 1, 1, 0.02f, 0.9f));
        for (int k = 0; k < 5; ++k) carve(shell, m.w, -1.3f, see_through(rgb(0x2f2f36), 0.4f), [=](float x, float y) { return box(x, y, 0.07f + 0.048f * float(k), 0.05f, 0.092f + 0.048f * float(k), 0.74f); });
        carve(shell, m.w, -1.1f, see_through(rgb(0x2f2f36), 0.3f), [](float x, float y) { return box(x, y, 0.345f, 0.03f, 0.955f, 0.745f) || (y > 0.8f && y < 0.94f && std::fabs(x - 0.5f) < (0.94f - y) * 0.8f); });
        L label = layer(m.w, h, 6.1f * u, 6.9f * u, rgb(0x18181d), [](float x, float y) { return box(x, y, 0.36f, 0.045f, 0.94f, 0.73f); });
        print(label, picture, place(0.375f, 0.06f, 0.925f, 0.715f), [](float, float) { return true; });
        label.shine = 0.35f, shell.shine = 0.2f;
        m.layers = {std::move(shell), std::move(label)};
    } else if (shape == MediaShape::GameBoy) {
        at(0.87f);
        const Inside body = [](float x, float y) { return rounded(0, 0, 1, 1, 0.045f, 0.87f)(x, y) && !(x > 0.92f && y < 0.1f); };
        L shell = layer(m.w, h, -5.5f * u, 5.5f * u, rgb(0x9a9aa2), body);
        carve(shell, m.w, -1.0f, see_through(rgb(0x3d3d48), 0.28f), rounded(0.1f, 0.03f, 0.9f, 0.185f, 0.07f, 0.87f));
        for (int k = 0; k < 4; ++k) carve(shell, m.w, -1.0f, see_through(rgb(0x3d3d48), 0.35f), [=](float x, float y) { return (x < 0.07f || x > 0.93f) && box(x, y, 0, 0.12f + 0.05f * float(k), 1, 0.14f + 0.05f * float(k)); });
        carve(shell, m.w, -1.0f, see_through(rgb(0x3d3d48), 0.3f), [](float x, float y) { return rounded(0.1f, 0.235f, 0.9f, 0.87f, 0.04f, 0.87f)(x, y) || (y > 0.9f && y < 0.97f && std::fabs(x - 0.5f) < (0.97f - y) * 1.1f); });
        L label = layer(m.w, h, 5.1f * u, 5.9f * u, rgb(0xeeeef2), rounded(0.12f, 0.252f, 0.88f, 0.853f, 0.03f, 0.87f));
        print(label, picture, place(0.135f, 0.265f, 0.865f, 0.84f), rounded(0.135f, 0.265f, 0.865f, 0.84f, 0.024f, 0.87f));
        label.shine = 0.35f, shell.shine = 0.25f;
        m.layers = {std::move(shell), std::move(label)};
    } else if (shape == MediaShape::Advance) {  // Small and translucent, with the board visible.
        at(1.62f);
        const Inside body = [](float x, float y) { return rounded(0, 0, 1, 0.94f, 0.07f, 1.62f)(x, y) || rounded(0.04f, 0.5f, 0.96f, 1, 0.05f, 1.62f)(x, y); };
        L shell = layer(m.w, h, -8 * u, 8 * u, tint, body);
        shell.kind = L::Clear, shell.body = 0.36f, shell.shine = 1;
        carve(shell, m.w, -1.0f, 0, rounded(0.07f, 0.24f, 0.93f, 0.84f, 0.05f, 1.62f));
        carve(shell, m.w, 0.9f, 0, rounded(0.2f, 0.06f, 0.8f, 0.17f, 0.05f, 1.62f));
        L board = layer(m.w, h, -2.6f * u, -1.2f * u, mix(tint, rgb(0x14553f), 0.6f), [](float x, float y) { return box(x, y, 0.08f, 0.16f, 0.92f, 0.98f); });
        L chip = layer(m.w, h, -4.6f * u, 0, rgb(0x15171d), [](float x, float y) { return box(x, y, 0.16f, 0.3f, 0.5f, 0.66f) || box(x, y, 0.62f, 0.34f, 0.84f, 0.6f); });
        L pins = layer(m.w, h, -3.0f * u, -0.8f * u, rgb(0xe9bd55), [](float x, float y) { const float k = (x - 0.1f) / 0.05f; return y > 0.85f && y < 0.985f && x > 0.1f && x < 0.9f && k - std::floor(k) < 0.6f; });
        pins.shine = 0.9f;
        L label = layer(m.w, h, 7.6f * u, 8.4f * u, rgb(0xf2f2f6), rounded(0.09f, 0.265f, 0.91f, 0.815f, 0.04f, 1.62f));
        print(label, picture, place(0.102f, 0.285f, 0.898f, 0.795f), rounded(0.102f, 0.285f, 0.898f, 0.795f, 0.032f, 1.62f));
        label.shine = 0.15f;
        m.layers = {std::move(shell), std::move(label), std::move(board), std::move(chip), std::move(pins)};
    } else {  // Mega Drive: black with a round top. Nintendo 64: similar, but gray.
        at(1.36f);
        const Inside body = [](float x, float y) {
            const float top = 0.1f * std::pow(std::fabs(x - 0.5f) * 2, 3.f);
            return y >= top && rounded(0, -0.2f, 1, 1, 0.05f, 1.36f)(x, y);
        };
        L shell = layer(m.w, h, -8.5f * u, 8.5f * u, shape == MediaShape::Nintendo64 ? rgb(0x8d8f98) : rgb(0x25262c), body);
        for (int k = 0; k < 3; ++k) carve(shell, m.w, -1.2f, see_through(rgb(0x000000), 0.35f), [=](float x, float y) { return (x < 0.075f || x > 0.925f) && box(x, y, 0, 0.3f + 0.1f * float(k), 1, 0.335f + 0.1f * float(k)); });
        carve(shell, m.w, -1.0f, see_through(rgb(0x000000), 0.3f), rounded(0.1f, 0.12f, 0.9f, 0.82f, 0.05f, 1.36f));
        carve(shell, m.w, 0.8f, see_through(rgb(0xffffff), 0.06f), [](float x, float y) { return box(x, y, 0.3f, 0.88f, 0.7f, 0.93f); });
        L label = layer(m.w, h, 8.1f * u, 8.9f * u, rgb(0xc9ccd4), rounded(0.12f, 0.145f, 0.88f, 0.795f, 0.04f, 1.36f));
        print(label, picture, place(0.133f, 0.163f, 0.867f, 0.777f), rounded(0.133f, 0.163f, 0.867f, 0.777f, 0.032f, 1.36f));
        label.shine = 0.4f, shell.shine = shape == MediaShape::Nintendo64 ? 0.25f : 0.55f;
        m.layers = {std::move(shell), std::move(label)};
    }
    m.finish();
    return m;
}

}  // namespace catui
