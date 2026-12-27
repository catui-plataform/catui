#include "ui/badge.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>
#include <utility>

#include "ui/widgets.hpp"

namespace catui {

namespace {
constexpr int kPill = 13, kSoft = 6, kNameGap = 4, kPad = 8, kApart = 7;
constexpr int kCatUp = 2, kCatHead = 16;

// 1 to 6 are kFlaskInks
constexpr const char* kFlask[] = {"...11111...", "...12231...", "...11111...", "....121....", "....121....", "..1122311..", ".122333331.", "12666666631", "14446444451", "14644444451", ".144444551.", "..1155511..", "....111...."};

const Color kFlaskInks[] = {rgb(0x120638), rgb(0xffffff), rgb(0xbdb6f0), rgb(0x3fdcf5), rgb(0x1f9fdc), rgb(0xd0fbff)};

struct Badge {
    const char *id, *name;
    Color cell, from, to, rim, ink, shade, spark;
    bool cat;  // otherwise a flask
    int name_at() const { return kBadge + kNameGap; }
    int width() const { return name_at() + Canvas::text_width(name) + kPad; }
};

const Badge kBadges[] = {
    {"founder", "founder", rgb(0x1d4a0c), rgb(0xaeea35), brand::leaf, rgb(0xecffb0), rgb(0x173a06), rgb(0xd2ff8a), rgb(0xff7fa6), true},
    {"tester", "tester", rgb(0x2c1674), rgb(0xa45cff), rgb(0x3f7dff), rgb(0xe2d2ff), rgb(0xfffaf0), rgb(0x3a1690), rgb(0x8af4ff), false},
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

void put_flask(Image& out) {
    const int w = int(std::strlen(kFlask[0])), h = int(std::size(kFlask));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (const char k = kFlask[y][x]; k != '.') out.at(kSoft + (kBadge - w) / 2 + x, kSoft + (kBadge - h) / 2 + y) = kFlaskInks[k - '1'];
}

// the head comes out of the medal
void put_cat(Image& out, bool blinks) {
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
            const Color ink = cat.image.at(from + x, y);
            if (ink >> 24 && (y < kCatHead || in_round(ix - 2, iy - 2, kBadge - 4, kBadge - 4, kBadge / 2 - 2))) out.at(kSoft + ix, kSoft + iy) = ink;
        }
}

// only the medal if w is kBadge
const Image& body(const Badge& b, int w, bool blinks) {
    static std::map<std::tuple<const Badge*, int, bool>, Image> made;
    Image& out = made[{&b, w, blinks}];
    if (!out.empty()) return out;
    out = Image(w + 2 * kSoft, kBadge + 2 * kSoft);
    constexpr int kTop = (kBadge - kPill) / 2, kFrom = 4, kRound = kBadge / 2;
    const int long_w = w - kFrom;
    const bool named = w > kBadge;
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const int ix = x - kSoft, iy = y - kSoft, px = ix - kFrom, py = iy - kTop;
            const Color base = mix(b.from, b.to, std::clamp(float(ix) / float(w), 0.f, 1.f));
            if (in_round(ix, iy, kBadge, kBadge, kRound)) {
                const float light = float(iy) / float(kBadge - 1);
                if (on_rim(ix, iy, kBadge, kBadge, kRound)) out.at(x, y) = mix(b.rim, b.from, light);
                else if (on_rim(ix - 1, iy - 1, kBadge - 2, kBadge - 2, kRound - 1)) out.at(x, y) = mix(b.from, b.to, light);
                else out.at(x, y) = mix(mix(b.cell, b.from, 0.28f), b.cell, light);
            } else if (named && in_round(px, py, long_w, kPill, kPill / 2)) {
                if (on_rim(px, py, long_w, kPill, kPill / 2)) out.at(x, y) = mix(b.rim, mix(base, b.rim, 0.25f), float(py) / float(kPill - 1));
                else out.at(x, y) = py < kPill / 2 ? mix(base, brand::cream, 0.22f - 0.025f * float(py)) : mix(base, brand::black, 0.02f * float(py - kPill / 2));
            } else {
                float d = edge_distance(float(ix) + 0.5f, float(iy) + 0.5f, float(kBadge), float(kBadge), float(kBadge) / 2);
                if (named) d = std::min(d, edge_distance(float(px) + 0.5f, float(py) + 0.5f, float(long_w), float(kPill), float(kPill) / 2));
                const float near = std::clamp(1 - d / float(kSoft), 0.f, 1.f);
                out.at(x, y) = see_through(base, near * near * 0.45f);
            }
        }
    b.cat ? put_cat(out, blinks) : put_flask(out);
    return out;
}

void draw_sparkle(Canvas& c, int x, int y, float size, Color color) {
    const int reach = int(std::lround(size * 2));
    c.fill({x - reach, y, 2 * reach + 1, 1}, see_through(color, size)), c.fill({x, y - reach, 1, 2 * reach + 1}, see_through(color, size));
}

void draw_badge(App& app, Canvas& c, int x, int y, const Badge& b, bool named, int turn) {
    const Rect pill{x, y + (kBadge - kPill) / 2, named ? b.width() : kBadge, kPill};
    const float time = float(std::fmod(app.time + 1.3 * turn, 720.0));
    c.blend(body(b, pill.w, b.cat && !still() && std::fmod(time, 4.2f) < 0.16f), x - kSoft, y - kSoft);
    if (named && !still()) {
        const Rect was = c.clip();
        const int at = x - 12 + int(std::fmod(time, 3.6f) * 90);
        for (int i = 1; i < kPill - 1; ++i) {
            const int cut = std::max(0, std::abs(i - kPill / 2) - 2) + 1;
            c.set_clip(intersect(was, {x + kBadge, pill.y + i, pill.w - kBadge - cut, 1}));
            c.fill({at - i / 2, pill.y + i, 6, 1}, see_through(brand::cream, 0.4f));
            c.fill({at - i / 2 + 8, pill.y + i, 2, 1}, see_through(brand::cream, 0.4f));
        }
        c.set_clip(was);
    }
    if (named) {
        const int text_y = pill.y + (kPill - 5) / 2;
        c.text(x + b.name_at(), text_y + 1, b.name, b.shade), c.text(x + b.name_at(), text_y, b.name, b.ink);
    }
    if (still()) return;
    for (int i = 0; i < (b.cat ? 2 : 3); ++i) {
        const float t = std::fmod(time * (b.cat ? 0.4f : 0.55f) + float(i) / (b.cat ? 2 : 3), 1.f);
        const int sway = int(std::lround(std::sin(t * 9 + float(i) * 2))), px = x + kBadge / 2 + sway, py = y - int(t * (b.cat ? 4 : 5));
        const Color ink = see_through(b.spark, std::min(1.f, 2 * (1 - t)));
        if (b.cat) {
            const int hx = px + (i ? 3 : -3);
            c.fill({hx - 1, py - 2, 1, 1}, ink), c.fill({hx + 1, py - 2, 1, 1}, ink), c.fill({hx - 1, py - 1, 3, 1}, ink), c.fill({hx, py, 1, 1}, ink);
        } else c.fill({px + i - 1, py, i == 1 ? 2 : 1, i == 1 ? 2 : 1}, ink);
    }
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
