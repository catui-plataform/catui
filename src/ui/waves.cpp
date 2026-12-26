#include "ui/waves.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "ui/app.hpp"

namespace catui {
namespace {

constexpr int kCell = 2;  // Size of a dither dot in canvas pixels.
constexpr int kTones = 4, kLights = 6;
constexpr int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
// The waves advance in steps, like frames of pixel art. This also saves work.
constexpr double kStepsPerSecond = 12;
constexpr double kNormalDrift = 12;  // Look::drift at which the waves run at their normal speed.

using Palette = std::array<Color, kTones * kLights>;

Palette palette_of(const Theme& th, Color light) {
    const bool dark = (th.back >> 8 & 255) < 128;
    const Color low = mix(th.back, dark ? rgb(0x000000) : th.shadow, dark ? 0.22f : 0.06f);
    const Color high = mix(th.pattern, dark ? th.edge : rgb(0xffffff), dark ? 0.12f : 0.45f);
    const Color tones[kTones] = {low, th.back, th.pattern, high};
    Palette out;
    for (int t = 0; t < kTones; ++t)
        for (int l = 0; l < kLights; ++l)
            out[size_t(t * kLights + l)] = mix(tones[t], light, float(l) / (kLights - 1) * (dark ? 0.62f : 0.6f)) | 0xff000000u;
    return out;
}

// Sine made of parabolas. A turn is 1024, the result is from 0 to 255.
inline uint16_t wave(uint16_t turn) {
    const uint16_t half = turn & 512 ? uint16_t(1023 - (turn & 1023)) : uint16_t(turn & 511);
    const uint16_t near = half & 256 ? uint16_t(511 - half) : half, curve = uint16_t(uint16_t(near * near) >> 9);
    return half & 256 ? uint16_t(255 - curve) : curve;
}

// What a row of dots has in common. Only 16-bit math, so the compiler can vectorize it.
struct Row {
    uint16_t a, b, light;
};
void shade(const Row& row, const uint16_t* __restrict a, const uint16_t* __restrict b, const uint16_t* __restrict lit, const uint16_t* __restrict order,
           uint16_t* __restrict out, int count) {
    for (int i = 0; i < count; ++i) {
        const uint16_t height = uint16_t(uint16_t(wave(uint16_t(a[i] + row.a)) * 5 + wave(uint16_t(b[i] + row.b)) * 3) >> 3);
        // Less dithering than a full gradient, so each tone also has a solid part.
        const uint16_t tone = uint16_t(uint16_t(height * (kTones - 1) + 48 + order[i] * 5 / 8) >> 8);
        // Brighter on the crests.
        const uint16_t glow = uint16_t(uint16_t(uint16_t(uint16_t(lit[i] * row.light) >> 8) * uint16_t((128 + height) >> 1)) >> 7);
        const uint16_t level = uint16_t(uint16_t(glow * (kLights - 1) + order[i]) >> 8);
        out[i] = uint16_t(std::min<uint16_t>(tone, kTones - 1) * kLights + std::min<uint16_t>(level, kLights - 1));
    }
}

}  // namespace

void draw_waves(Image& out, int w, int h, int cell, float zoom, const Theme& th, double time, const WaveLight& light) {
    if (w <= 0 || h <= 0) return;
    if (out.w != w || out.h != h) out = Image(w, h);
    const int cols = (w + cell - 1) / cell, rows = (h + cell - 1) / cell;
    const Palette colors = palette_of(th, light.color);
    // The waves travel from the top left to the bottom right. Each one is a sine of a function of x
    // plus a function of y, so the slow part is done once per column and once per row.
    auto turns = [](double v) { return uint16_t((v - std::floor(v)) * 1024); };
    static thread_local std::vector<uint16_t> ax, bx, lit, dots, order[4];
    ax.resize(size_t(cols)), bx.resize(size_t(cols)), lit.resize(size_t(cols)), dots.resize(size_t(cols));
    for (int k = 0; k < 4; ++k) {
        order[k].resize(size_t(cols));
        for (int i = 0; i < cols; ++i) order[k][size_t(i)] = uint16_t(kBayer[k][i & 3] * 16 + 8);  // Out of 256.
    }
    for (int i = 0; i < cols; ++i) {
        const double x = (i + 0.5) * cell / double(zoom);
        ax[size_t(i)] = turns(x * 0.0030 + 0.09 * std::sin(x * 0.0125 + time * 0.23));
        bx[size_t(i)] = turns(x * 0.0052 + 0.07 * std::sin(x * 0.019 - time * 0.17));
        const float d = ((float(i) + 0.5f) * float(cell) - light.x) / (float(w) * 0.3f);
        lit[size_t(i)] = uint16_t(std::min(255.f, std::exp(-d * d * 2.5f) * light.amount * 256));
    }
    for (int j = 0; j < rows; ++j) {
        const double y = (j + 0.5) * cell / double(zoom);
        const uint16_t ay = turns(y * 0.0042 + 0.10 * std::sin(y * 0.016 - time * 0.19) - time * 0.10);
        const uint16_t by = turns(y * 0.0046 + 0.06 * std::sin(y * 0.023 + time * 0.31) - time * 0.13);
        const float d = ((float(j) + 0.5f) * float(cell) - light.y) / (float(h) * 0.55f);
        shade({ay, by, uint16_t(std::exp(-d * d * 2.5f) * 255)}, ax.data(), bx.data(), lit.data(), order[j & 3].data(), dots.data(), cols);
        Color* row = &out.px[size_t(j * cell) * size_t(w)];
        const Color* color = colors.data();
        if (cell == 2) {
            for (int i = 0; i < w / 2; ++i) row[2 * i] = row[2 * i + 1] = color[dots[size_t(i)]];
            if (w & 1) row[w - 1] = color[dots[size_t(cols - 1)]];
        } else
            for (int x = 0; x < w; ++x) row[x] = color[dots[size_t(x / cell)]];
        for (int k = 1; k < cell && j * cell + k < h; ++k) std::copy_n(row, w, row + size_t(k) * size_t(w));
    }
}

Backdrop wave_backdrop(App& app) {
    static Image picture;
    static std::vector<int64_t> made_of;
    static uint64_t serial = 0;
    const double step = std::floor(app.time * double(app.look.drift) / kNormalDrift * kStepsPerSecond) / kStepsPerSecond;
    WaveLight light = app.wave_light;
    light.amount *= 1 - std::clamp(float(app.time - light.seen - 0.1) / 0.5f, 0.f, 1.f);
    light.x = std::floor(light.x / kCell) * kCell, light.y = std::floor(light.y / kCell) * kCell;
    light.amount = std::round(light.amount * 64) / 64;
    if (light.amount <= 0) light = {};
    const Theme& th = app.theme();
    const std::vector<int64_t> now{app.canvas.w(), app.canvas.h(), std::llround(step * kStepsPerSecond), th.back, th.pattern,
                                   light.color, int64_t(light.x), int64_t(light.y), int64_t(light.amount * 64)};
    if (now != made_of) {
        made_of = now, ++serial;
        draw_waves(picture, app.canvas.w(), app.canvas.h(), kCell, 1, th, step, light);
    }
    Backdrop b{&picture, serial};
    b.text_serial = uint64_t(app.time);
    return b;
}

}  // namespace catui
