#include "gfx/blocks.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace catui {

namespace {

using Rgb = std::array<float, 3>;
constexpr int kMostSide = 1024;

Rgb parts(Color c) { return {float(c & 255), float(c >> 8 & 255), float(c >> 16 & 255)}; }
uint16_t to_565(const Rgb& c) {
    auto bits = [](float v, int most) { return uint16_t(std::clamp(int(std::lround(v * float(most) / 255)), 0, most)); };
    return uint16_t(bits(c[0], 31) << 11 | bits(c[1], 63) << 5 | bits(c[2], 31));
}
std::array<Color, 4> palette(uint16_t a, uint16_t b) {
    std::array<std::array<int, 3>, 2> ends;
    for (int i = 0; i < 2; ++i) {
        const int v = i ? b : a, red = v >> 11, green = v >> 5 & 63, blue = v & 31;
        ends[size_t(i)] = {red << 3 | red >> 2, green << 2 | green >> 4, blue << 3 | blue >> 2};
    }
    std::array<Color, 4> out;
    for (int k = 0; k < 4; ++k) {  // Evenly spaced from a to b.
        uint32_t c = 0xff000000u;
        for (int i = 0; i < 3; ++i) c |= uint32_t((ends[0][size_t(i)] * (3 - k) + ends[1][size_t(i)] * k + 1) / 3) << (8 * i);
        out[size_t(k)] = c;
    }
    return out;
}

struct Fit {
    uint16_t a = 0, b = 0;
    uint32_t picks = 0;
    float error = 0;
};
Fit fit_to(const std::array<Color, 16>& px, const Rgb& from, const Rgb& to) {
    Fit fit{to_565(from), to_565(to), 0, 0};
    const std::array<Color, 4> all = palette(fit.a, fit.b);
    for (int i = 0; i < 16; ++i) {
        if (!(px[size_t(i)] >> 24)) continue;
        const Rgb p = parts(px[size_t(i)]);
        float best = 1e9f;
        uint32_t pick = 0;
        for (uint32_t k = 0; k < 4; ++k) {
            const Rgb q = parts(all[k]);
            const float d = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
            if (d < best) best = d, pick = k;
        }
        fit.picks |= pick << (2 * i), fit.error += best;
    }
    return fit;
}

// Fits the colors to a line through their main axis, then adjusts its ends by least squares.
Fit fit_block(const std::array<Color, 16>& px) {
    Rgb mean{};
    int n = 0;
    for (const Color c : px)
        if (c >> 24) {
            const Rgb p = parts(c);
            for (size_t i = 0; i < 3; ++i) mean[i] += p[i];
            ++n;
        }
    if (!n) return {};
    for (float& m : mean) m /= float(n);
    float spread[3][3] = {};
    for (const Color c : px)
        if (c >> 24) {
            const Rgb p = parts(c);
            for (size_t i = 0; i < 3; ++i)
                for (size_t j = 0; j < 3; ++j) spread[i][j] += (p[i] - mean[i]) * (p[j] - mean[j]);
        }
    Rgb axis{1, 1, 1};
    for (int turn = 0; turn < 6; ++turn) {
        Rgb next{};
        for (size_t i = 0; i < 3; ++i)
            for (size_t j = 0; j < 3; ++j) next[i] += spread[i][j] * axis[j];
        const float size = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
        if (size < 0.01f) break;
        for (size_t i = 0; i < 3; ++i) axis[i] = next[i] / size;
    }
    float least = 1e9f, most = -1e9f;
    const float along = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
    for (const Color c : px)
        if (c >> 24) {
            const Rgb p = parts(c);
            const float at = ((p[0] - mean[0]) * axis[0] + (p[1] - mean[1]) * axis[1] + (p[2] - mean[2]) * axis[2]) / along;
            least = std::min(least, at), most = std::max(most, at);
        }
    Rgb from, to;
    for (size_t i = 0; i < 3; ++i) from[i] = mean[i] + axis[i] * least, to[i] = mean[i] + axis[i] * most;
    Fit best = fit_to(px, from, to);
    float aa = 0, ab = 0, bb = 0;
    Rgb pa{}, pb{};
    for (int i = 0; i < 16; ++i) {
        if (!(px[size_t(i)] >> 24)) continue;
        const float b = float(best.picks >> (2 * i) & 3) / 3, a = 1 - b;
        const Rgb p = parts(px[size_t(i)]);
        aa += a * a, ab += a * b, bb += b * b;
        for (size_t k = 0; k < 3; ++k) pa[k] += a * p[k], pb[k] += b * p[k];
    }
    if (const float det = aa * bb - ab * ab; det > 0.001f) {
        for (size_t k = 0; k < 3; ++k) from[k] = std::clamp((pa[k] * bb - pb[k] * ab) / det, 0.f, 255.f), to[k] = std::clamp((pb[k] * aa - pa[k] * ab) / det, 0.f, 255.f);
        if (const Fit again = fit_to(px, from, to); again.error < best.error) best = again;
    }
    return best;
}

}  // namespace

SharedPiece pack_blocks(const Image& image, bool clear) {
    SharedPiece out{image.w, image.h, clear, {}};
    out.data.reserve(size_t(image.w) * size_t(image.h) / (clear ? 1 : 2));
    auto put = [&](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.data += char(v >> (8 * i) & 255);
    };
    for (int by = 0; by + 4 <= image.h; by += 4)
        for (int bx = 0; bx + 4 <= image.w; bx += 4) {
            std::array<Color, 16> px;
            for (int i = 0; i < 16; ++i) px[size_t(i)] = image.at(bx + (i & 3), by + (i >> 2)) | (clear ? 0 : 0xff000000u);
            if (clear)
                for (int row = 0; row < 4; ++row) {
                    uint32_t alpha = 0;
                    for (int i = 0; i < 4; ++i) alpha |= ((px[size_t(row * 4 + i)] >> 24) * 15 + 127) / 255 << (4 * i);
                    put(alpha, 2);
                }
            const Fit fit = fit_block(px);
            put(fit.a, 2), put(fit.b, 2), put(fit.picks, 4);
        }
    return out;
}

Image unpack_blocks(const SharedPiece& p) {
    const bool sized = p.w >= 4 && p.h >= 4 && p.w <= kMostSide && p.h <= kMostSide && p.w % 4 == 0 && p.h % 4 == 0;
    if (!sized || p.data.size() != size_t(p.w) * size_t(p.h) / (p.clear ? 1 : 2)) return {};
    Image out(p.w, p.h);
    size_t at = 0;
    auto take = [&](int bytes) {
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= uint32_t(static_cast<unsigned char>(p.data[at++])) << (8 * i);
        return v;
    };
    for (int by = 0; by < p.h; by += 4)
        for (int bx = 0; bx < p.w; bx += 4) {
            uint32_t alpha[4] = {0xffff, 0xffff, 0xffff, 0xffff};
            if (p.clear)
                for (uint32_t& row : alpha) row = take(2);
            const uint16_t a = uint16_t(take(2)), b = uint16_t(take(2));
            const uint32_t picks = take(4);
            const std::array<Color, 4> all = palette(a, b);
            for (int i = 0; i < 16; ++i) out.at(bx + (i & 3), by + (i >> 2)) = (all[picks >> (2 * i) & 3] & 0xffffff) | (alpha[i >> 2] >> (4 * (i & 3)) & 15) * 17 << 24;
        }
    return out;
}

}  // namespace catui
