#include "ui/banner.hpp"

#include <algorithm>
#include <cmath>

#include "core/platform.hpp"
#include "ui/app.hpp"

namespace catui {

namespace {

struct Sky {
    Named name;
    Color top, bottom, print;
    int kind;
};

const std::vector<Sky>& skies() {
    static const std::vector<Sky> all = {
        {{"pôr do sol", "sunset"}, rgb(0xffb38a), rgb(0xf27ab0), rgb(0xffe1a0), 0},
        {{"oceano", "ocean"}, rgb(0x5fc2f0), rgb(0x2a3566), rgb(0xd8f3ff), 2},
        {{"floresta", "forest"}, rgb(0x9fe0bf), rgb(0x2f7a4a), rgb(0xffd24a), 0},
        {{"noite", "night"}, rgb(0x2a3566), rgb(0x1d1f27), rgb(0xffffff), 1},
        {{"lavanda", "lavender"}, rgb(0xc9a8e8), rgb(0x6f7fa8), rgb(0xfff4fb), 1},
        {{"algodão-doce", "candy floss"}, rgb(0xffd6ec), rgb(0xb89cf0), rgb(0xffffff), 3},
        {{"brasa", "embers"}, rgb(0xffd24a), rgb(0x7a2a4a), rgb(0xfff1c2), 2},
    };
    return all;
}

// Vertical gradient with ordered dithering in 2 pixel steps, and a staggered pattern.
Image make_sky(const Sky& s, int w, int h) {
    static constexpr int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    Image out(w, h);
    for (int y = 0; y < h; ++y) {
        const float k = float(y) / float(std::max(1, h - 1));
        for (int x = 0; x < w; ++x) {
            const float band = k * 4;
            const int lo = std::min(3, int(band));
            const bool up = float(kBayer[(y / 2) & 3][(x / 2) & 3]) < (band - float(lo)) * 16;
            out.at(x, y) = mix(s.top, s.bottom, float(lo + (up ? 1 : 0)) / 4.f) | 0xff000000u;
        }
    }
    static const char* const kPrints[4][5] = {{".#.#.", "#...#", "..#..", ".###.", ".###."},
                                             {"..#..", "#####", ".###.", "##.##", "....."},
                                             {".##..", "####.", "####.", ".##..", "....."},
                                             {"##.##", "#####", "#####", ".###.", "..#.."}};
    const int gap = 22;
    for (int row = 0, y = 6; y < h - 4; y += gap / 2, ++row)
        for (int x = 6 + (row % 2) * gap / 2; x < w - 4; x += gap) {
            const float k = float(y) / float(h);
            const Color ink = mix(s.print, mix(s.top, s.bottom, k), 0.35f) | 0xff000000u;
            for (int py = 0; py < 5; ++py)
                for (int px = 0; px < 5; ++px)
                    if (kPrints[s.kind][py][px] == '#' && x + px < w && y + py < h) out.at(x + px, y + py) = ink;
        }
    return out;
}

}  // namespace

const std::vector<Named>& profile_banners() {
    static const std::vector<Named> all = [] {
        std::vector<Named> names = {{"ilustração", "artwork"}};
        for (const Sky& s : skies()) names.push_back(s.name);
        return names;
    }();
    return all;
}

Image banner_picture(const Image& photo) {
    if (photo.empty()) return {};
    const int w = std::min(960, photo.w), h = std::max(1, std::min(photo.h, w * 2 / 5));
    return cover_fit(photo, w, h);
}

void BannerView::draw(App& app, Canvas& c, const Rect& r, int banner, float alpha, const Image* own, bool still, int radius) {
    if (r.w <= 0 || r.h <= 0) return;
    if (banner != kOwnBanner || !own || own->empty()) banner = std::clamp(banner, 0, int(profile_banners().size()) - 1);
    const int drift = still ? 0 : kDrift, w = r.w + 2 * drift;
    if (banner != banner_ || still != still_ || wide_.w != w || wide_.h != r.h) {
        const bool other = banner != banner_ || still != still_;
        banner_ = banner, still_ = still;
        static const auto cover = std::make_shared<const Image>(load_image(asset_path("art/cover_lc.png").string()));
        if (other) fine_ = !still || banner > 0 ? nullptr : banner == kOwnBanner ? std::make_shared<const Image>(*own) : cover;
        if (banner > 0) wide_ = make_sky(skies()[size_t(banner - 1)], w, r.h);
        else if (const Image& picture = banner == kOwnBanner ? *own : *cover; !picture.empty()) wide_ = cover_fit(picture, w, r.h);
        else wide_ = Image(w, r.h, 0);
    }
    if (radius < 0) radius = app.look.tile();
    if (still) return fine_ ? c.fine(fine_, wide_, r, radius, 1, 0, 0, alpha) : c.picture(wide_, r, radius, 1, 0, 0, alpha);
    const int shift = drift + int(std::lround(std::sin(app.time * 0.35) * drift));
    if (window_.w != r.w || window_.h != r.h) window_ = Image(r.w, r.h, 0);
    for (int y = 0; y < r.h; ++y) std::copy_n(&wide_.px[size_t(y) * size_t(wide_.w) + size_t(shift)], r.w, &window_.px[size_t(y) * size_t(r.w)]);
    c.picture(window_, r, radius, 1, 0, 0, alpha);
}

}  // namespace catui
