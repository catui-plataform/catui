#include "ui/badge.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <span>
#include <utility>

#include "ui/widgets.hpp"

namespace catui {

namespace {
constexpr int kPill = 13, kSoft = 6, kNameGap = 4, kPad = 8, kApart = 7;
constexpr int kPillFrom = 4, kPillTop = (kBadge - kPill) / 2;
constexpr int kCatUp = 2, kCatHead = 16;

// 1 to 6 are kFlaskInks
constexpr const char* kFlask[] = {"...11111...", "...12231...", "...11111...", "....121....", "....121....", "..1122311..", ".122333331.", "12666666631", "14446444451", "14644444451", ".144444551.", "..1155511..", "....111...."};

// 1 is the outline, 2 to 4 let more of the foil through
constexpr const char* kStar[] = {"......1......", ".....121.....", ".....121.....", "....12231....", "1111223331111", "1222223334441", ".12222333441.", "..122233341..", "..122333441..", ".12231.13441.", ".1231...1341.", ".111.....111."};

const Color kFlaskInks[] = {rgb(0x120638), rgb(0xffffff), rgb(0xbdb6f0), rgb(0x3fdcf5), rgb(0x1f9fdc), rgb(0xd0fbff)};

enum class Icon { Star, Flask, Sketch };

struct Badge {
    const char *id, *name;
    Color cell, from, to, rim, ink, shade, spark;
    Icon icon;
    int name_at() const { return kBadge + kNameGap; }
    int width() const { return name_at() + Canvas::text_width(name) + kPad; }
};

const Badge kBadges[] = {
    {"founder", "founder", rgb(0x0d0a22), rgb(0x2a2350), rgb(0x2a2350), brand::cream, rgb(0x231a4d), rgb(0xffffff), brand::cream, Icon::Star},
    {"tester", "tester", rgb(0x2c1674), rgb(0xa45cff), rgb(0x3f7dff), rgb(0xe2d2ff), rgb(0xfffaf0), rgb(0x3a1690), rgb(0x8af4ff), Icon::Flask},
    {"dev", "dev", rgb(0x173806), brand::green, rgb(0x5aa012), rgb(0xc3ec84), brand::green, rgb(0x2f7409), rgb(0xc3ec84), Icon::Sketch},
};

// only examples for now, given by the debug panel
struct Plain {
    const char *id, *pt, *en;
    const char* const* icon;
    Color hue;
    const char* name() const { return tr(pt, en); }
    int width(bool named) const { return 6 + 9 + (named ? 4 + Canvas::text_width(name()) : 0) + 6; }
};
const Plain kPlain[] = {
    {"night", "coruja", "night owl", mask::eye, rgb(0x6fa8ff)},
    {"party", "parceiro", "partner", mask::people, rgb(0x7fd08a)},
    {"hours", "100 horas", "100 hours", mask::trophy, rgb(0xe0b050)},
};
constexpr int kPlainPill = 11;

const Plain* find_plain(const std::string& id) {
    const auto it = std::find_if(std::begin(kPlain), std::end(kPlain), [&](const Plain& b) { return id == b.id; });
    return it == std::end(kPlain) ? nullptr : it;
}

void draw_plain(App& app, Canvas& c, int x, int y, const Plain& b, bool named) {
    const Theme& t = app.theme();
    const Rect r{x, y + (kBadge - kPlainPill) / 2, b.width(named), kPlainPill};
    const int radius = kPlainPill / 2;
    c.fill_round(r, mix(t.panel_light, b.hue, 0.25f), radius), c.fill_round(r.grown(-1), mix(t.panel, b.hue, 0.1f), std::max(0, radius - 1));
    c.mask(b.icon, 7, r.x + 6, r.y + 2, b.hue);
    if (named) c.text(r.x + 19, r.y + 3, b.name(), t.text, Font::Thin);
}

const Badge* find(const std::string& id) {
    const auto it = std::find_if(std::begin(kBadges), std::end(kBadges), [&](const Badge& b) { return id == b.id; });
    return it == std::end(kBadges) ? nullptr : it;
}

template <size_t N>
void put_icon(Image& out, const char* const (&icon)[N], const Color* inks) {
    const int w = int(std::strlen(icon[0])), h = int(N);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (const char k = icon[y][x]; k != '.') out.at(kSoft + (kBadge - w) / 2 + x, kSoft + (kBadge - h) / 2 + y) = inks[k - '1'];
}

// the head comes out of the medal. A line color draws only the outline
void put_cat(Image& out, bool blinks, Color line = 0) {
    static const Sheet cat = [] {
        Sheet sheet;
        sheet.load("sprites/catui_pet/badge");
        return sheet;
    }();
    if (cat.count() < 2) return;
    const int from = cat.frames[blinks] * cat.w, left = (kBadge - cat.w) / 2;
    for (int y = 0; y < cat.h; ++y)
        for (int x = 0; x < cat.w; ++x) {
            const int ix = left + x, iy = y - kCatUp;
            Color ink = cat.image.at(from + x, y);
            if (line) ink = ink >> 24 && (ink & 0xff) + (ink >> 8 & 0xff) + (ink >> 16 & 0xff) < 200 ? line : 0;
            if (ink >> 24 && (y < kCatHead || in_round(ix - 2, iy - 2, kBadge - 4, kBadge - 4, kBadge / 2 - 2))) out.at(kSoft + ix, kSoft + iy) = ink;
        }
}

// opacity of the tag and the glow around it
float coverage(int x, int y, int w) {
    const int px = x - kPillFrom, py = y - kPillTop, long_w = w - kPillFrom;
    const bool named = w > kBadge;
    if (in_round(x, y, kBadge, kBadge, kBadge / 2) || (named && in_round(px, py, long_w, kPill, kPill / 2))) return 1;
    float d = edge_distance(float(x) + 0.5f, float(y) + 0.5f, float(kBadge), float(kBadge), float(kBadge) / 2);
    if (named) d = std::min(d, edge_distance(float(px) + 0.5f, float(py) + 0.5f, float(long_w), float(kPill), float(kPill) / 2));
    const float near = std::clamp(1 - d / float(kSoft), 0.f, 1.f);
    return near * near * 0.45f;
}

Color grid(const Badge& b, int x, int y) { return x % 4 == 0 || y % 4 == 1 ? mix(b.cell, b.to, 0.42f) : b.cell; }

// only the medal if w is kBadge
const Image& body(const Badge& b, int w) {
    static std::map<std::pair<const Badge*, int>, Image> made;
    Image& out = made[{&b, w}];
    if (!out.empty()) return out;
    out = Image(w + 2 * kSoft, kBadge + 2 * kSoft);
    constexpr int kRound = kBadge / 2;
    const int long_w = w - kPillFrom;
    const bool named = w > kBadge;
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const int ix = x - kSoft, iy = y - kSoft, px = ix - kPillFrom, py = iy - kPillTop;
            const Color base = mix(b.from, b.to, std::clamp(float(ix) / float(w), 0.f, 1.f));
            if (in_round(ix, iy, kBadge, kBadge, kRound)) {
                const float light = float(iy) / float(kBadge - 1);
                if (on_rim(ix, iy, kBadge, kBadge, kRound)) out.at(x, y) = mix(b.rim, b.from, light);
                else if (on_rim(ix - 1, iy - 1, kBadge - 2, kBadge - 2, kRound - 1)) out.at(x, y) = mix(b.from, b.to, light);
                else out.at(x, y) = b.icon == Icon::Sketch ? grid(b, ix, iy) : mix(mix(b.cell, b.from, 0.28f), b.cell, light);
            } else if (named && in_round(px, py, long_w, kPill, kPill / 2)) {
                if (on_rim(px, py, long_w, kPill, kPill / 2)) out.at(x, y) = mix(b.rim, mix(base, b.rim, 0.25f), float(py) / float(kPill - 1));
                else if (b.icon == Icon::Sketch) out.at(x, y) = grid(b, ix, iy);
                else out.at(x, y) = py < kPill / 2 ? mix(base, brand::cream, 0.22f - 0.025f * float(py)) : mix(base, brand::black, 0.02f * float(py - kPill / 2));
            } else out.at(x, y) = see_through(base, coverage(ix, iy, w));
        }
    if (b.icon == Icon::Flask) put_icon(out, kFlask, kFlaskInks);
    return out;
}

// rainbow drawn below foil_cover
constexpr int kRainbow = 60;

const Image& foil(int w, int shift) {
    static const std::array<Color, kRainbow> rainbow = [] {
        std::array<Color, kRainbow> out;
        for (int i = 0; i < kRainbow; ++i) {
            auto channel = [&](int from) { return uint32_t(255 * (1 - 0.5f * (1 - std::clamp(std::abs(std::fmod(float(i) / kRainbow * 6 + float(from), 6.f) - 3) - 1, 0.f, 1.f)))); };
            out[size_t(i)] = rgb(channel(0) << 16 | channel(4) << 8 | channel(2));
        }
        return out;
    }();
    static std::map<int, Image> shapes;
    Image& shape = shapes[w];
    if (shape.empty()) {
        shape = Image(w + 2 * kSoft, kBadge + 2 * kSoft);
        for (int y = 0; y < shape.h; ++y)
            for (int x = 0; x < shape.w; ++x) shape.at(x, y) = see_through(0, coverage(x - kSoft, y - kSoft, w));
    }
    static Image out;
    if (out.w != shape.w) out = Image(shape.w, shape.h);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const int ix = x - kSoft, iy = y - kSoft, speed = in_round(ix, iy, kBadge, kBadge, kBadge / 2) ? 3 : 1;
            const Color hue = rainbow[size_t((x * speed + y * speed + shift) % kRainbow)];
            const Color ink = (x + y + shift) % 6 ? hue : mix(hue, brand::cream, 0.4f);
            out.at(x, y) = (ink & 0xffffff) | (shape.at(x, y) & 0xff000000u);
        }
    return out;
}

const Image& foil_cover(const Badge& b, int w) {
    static std::map<int, Image> made;
    Image& out = made[w];
    if (!out.empty()) return out;
    out = Image(w + 2 * kSoft, kBadge + 2 * kSoft);
    const int long_w = w - kPillFrom;
    for (int y = 0; y < kBadge; ++y)
        for (int x = 0; x < w; ++x) {
            const int px = x - kPillFrom, py = y - kPillTop;
            Color& at = out.at(x + kSoft, y + kSoft);
            if (in_round(x, y, kBadge, kBadge, kBadge / 2)) {
                if (!on_rim(x, y, kBadge, kBadge, kBadge / 2)) at = mix(b.from, b.cell, float(y) / float(kBadge - 1));
            } else if (w > kBadge && in_round(px, py, long_w, kPill, kPill / 2)) {
                if (on_rim(px, py, long_w, kPill, kPill / 2)) at = see_through(b.rim, 0.95f - 0.5f * float(py) / float(kPill - 1));
                else if (py < kPill / 2) at = see_through(b.rim, 0.3f);
            }
        }
    const Color inks[] = {rgb(0x05030f), see_through(brand::cream, 0.85f), see_through(brand::cream, 0.4f), 0};
    put_icon(out, kStar, inks);
    return out;
}

void draw_sparkle(Canvas& c, int x, int y, float size, Color color) {
    const int reach = int(std::lround(size * 2));
    c.fill({x - reach, y, 2 * reach + 1, 1}, see_through(color, size)), c.fill({x, y - reach, 1, 2 * reach + 1}, see_through(color, size));
}

// sketch of the cat and the name, filled in by a scan line
void draw_sketch(Canvas& c, int x, int y, const Badge& b, bool named, float time) {
    constexpr float kFill = 1.9f, kFade = 3.9f, kLoop = 4.4f;
    static const std::array<Image, 3> cats = [&] {
        std::array<Image, 3> out;
        out.fill(Image(kBadge + 2 * kSoft, kBadge + 2 * kSoft));
        put_cat(out[0], false), put_cat(out[1], true), put_cat(out[2], false, b.spark);
        return out;
    }();
    const float t = still() ? kFill : std::fmod(time, kLoop), alpha = 1 - std::clamp((t - kFade) / (kLoop - kFade), 0.f, 1.f);
    const Rect was = c.clip();
    const int top = y - kCatUp - 1, scan = top + int(t / kFill * float(kBadge + kCatUp + 2));
    c.blend(cats[2], x - kSoft, y - kSoft);
    if (t < kFill) c.set_clip(intersect(was, {x - kSoft, top, kBadge + 2 * kSoft, scan - top}));
    c.blend(cats[t > 2.8f && t < 3.2f], x - kSoft, y - kSoft, alpha);
    c.set_clip(was);
    if (t < kFill) c.fill({x - 1, scan - 1, kBadge + 2, 1}, see_through(b.spark, 0.5f)), c.fill({x - 1, scan, kBadge + 2, 1}, brand::cream);
    if (named) {
        const int from = x + b.name_at(), text_y = y + (kBadge - 5) / 2, wide = Canvas::text_width(b.name);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) c.text(from + dx, text_y + dy, b.name, b.cell);
        c.text(from, text_y, b.name, mix(b.cell, b.to, 0.75f));
        const float filled = std::clamp((t - 0.6f) / (kFill - 0.6f), 0.f, 1.f);
        const int edge = from - 2 + int(filled * float(wide + 4));
        c.set_clip(intersect(was, {from - 2, y, edge - from + 2, kBadge}));
        c.text(from, text_y + 1, b.name, see_through(b.shade, alpha)), c.text(from, text_y, b.name, see_through(b.ink, alpha));
        c.set_clip(was);
        if (filled > 0 && filled < 1) c.fill({edge, y + 5, 1, 9}, brand::cream), draw_sparkle(c, edge, y + 4, 0.6f, b.spark);
    }
    const std::pair<int, int> places[] = {{x, y + 1}, {x + kBadge - 2, y + kBadge - 2}, {x + b.width() - 4, y + 4}};
    if (const float shine = (t - kFill) / 0.6f; shine > 0 && shine < 1)
        for (const auto& [px, py] : std::span(places, named ? 3 : 2)) draw_sparkle(c, px, py, std::sin(shine * 3.14159f), brand::cream);
}

void draw_badge(App& app, Canvas& c, int x, int y, const Badge& b, bool named, int turn) {
    const Rect pill{x, y + (kBadge - kPill) / 2, named ? b.width() : kBadge, kPill};
    const float time = float(std::fmod(app.time + 1.3 * turn, 720.0));
    const bool star = b.icon == Icon::Star;
    if (star) {
        const int shift = still() ? 0 : int(time * 15) % kRainbow;
        c.blend(foil(pill.w, kRainbow - shift), x - kSoft, y - kSoft), c.blend(foil_cover(b, pill.w), x - kSoft, y - kSoft);
    } else c.blend(body(b, pill.w), x - kSoft, y - kSoft);
    if (b.icon == Icon::Sketch) return draw_sketch(c, x, y, b, named, time);
    if (named && !still()) {
        const Rect was = c.clip();
        const float gleam = star ? 0.65f : 0.4f;
        const int at = x - 12 + int(std::fmod(time, 3.6f) * 90);
        for (int i = 1; i < kPill - 1; ++i) {
            const int cut = std::max(0, std::abs(i - kPill / 2) - 2) + 1;
            c.set_clip(intersect(was, {x + kBadge, pill.y + i, pill.w - kBadge - cut, 1}));
            c.fill({at - i / 2, pill.y + i, 6, 1}, see_through(brand::cream, gleam));
            c.fill({at - i / 2 + 8, pill.y + i, 2, 1}, see_through(brand::cream, gleam));
        }
        c.set_clip(was);
    }
    if (named) {
        const int text_y = pill.y + (kPill - 5) / 2;
        c.text(x + b.name_at(), text_y + 1, b.name, b.shade), c.text(x + b.name_at(), text_y, b.name, b.ink);
    }
    if (still()) return;
    for (int i = 0; i < 3 && b.icon == Icon::Flask; ++i) {
        const float t = std::fmod(time * 0.55f + float(i) / 3, 1.f);
        const int sway = int(std::lround(std::sin(t * 9 + float(i) * 2)));
        c.fill({x + kBadge / 2 + sway + i - 1, y - int(t * 5), i == 1 ? 2 : 1, i == 1 ? 2 : 1}, see_through(b.spark, std::min(1.f, 2 * (1 - t))));
    }
    if (const float t = std::fmod(time * 0.5f + 0.25f, 1.f) * 3; star && t < 1) draw_sparkle(c, x + 5, y + 5, std::sin(t * 3.14159f), b.spark);
    if (const float t = std::fmod(time * 0.5f + 0.75f, 1.f) * 3; star && t < 1) draw_sparkle(c, x + 15, y + 14, std::sin(t * 3.14159f), b.spark);
    if (!named) return;
    const std::pair<int, int> places[] = {{pill.right() - 4, pill.y + 1}, {pill.right() - 15, pill.bottom() - 1}};
    for (int i = 0; i < 2; ++i)
        if (const float t = std::fmod(time * 0.5f + float(i) / 2, 1.f) * 3; t < 1) draw_sparkle(c, places[i].first, places[i].second, std::sin(t * 3.14159f), b.rim);
}
}  // namespace

int badges_width(const std::vector<std::string>& ids, bool named) {
    int w = 0;
    for (const std::string& id : ids)
        if (const Badge* b = find(id)) w += (w ? kApart : 0) + (named ? b->width() : kBadge);
        else if (const Plain* p = find_plain(id)) w += (w ? kApart : 0) + p->width(named);
    return w;
}

void draw_badges(App& app, Canvas& c, int x, int y, int room, const std::vector<std::string>& ids) {
    const bool named = badges_width(ids, true) <= room;
    const int end = x + room;
    int turn = 0;
    for (const std::string& id : ids) {
        const int w = badges_width({id}, named);
        if (!w || x + w > end) continue;
        if (const Badge* b = find(id)) draw_badge(app, c, x, y, *b, named, turn++);
        else if (const Plain* p = find_plain(id)) draw_plain(app, c, x, y, *p, named);
        x += w + kApart;
    }
}

}  // namespace catui
