#include "ui/look_picker.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr int kTintColumns = 4, kPreviewGap = 16;
int language_on(const App& app) {
    for (int k = 0; k < int(languages().size()); ++k)
        if (!languages()[size_t(k)].soon && languages()[size_t(k)].portuguese == app.settings.portuguese) return k;
    return 0;
}
int tint_on(const App& app) {
    for (int k = 0; k < int(tints().size()); ++k)
        if (app.settings.tint == tints()[size_t(k)].id) return k;
    return 0;
}
// The first accent color and the normal corners always match the defaults (assets/look.json).
std::pair<Color, Color> focus_pair(const App& app, int k) {
    if (k == 0) return {app.settings.defaults.accent, app.settings.defaults.accent_to};
    return {focus_colors()[size_t(k)].from, focus_colors()[size_t(k)].to};
}
float corners_value(const App& app, int k) {
    return std::string_view(corners()[size_t(k)].en) == "normal" ? app.settings.defaults.roundness : corners()[size_t(k)].roundness;
}
int focus_on(const App& app) {  // -1 if the player uses custom colors.
    for (int k = 0; k < int(focus_colors().size()); ++k)
        if (focus_pair(app, k) == std::pair{app.look.accent, app.look.accent_to}) return k;
    return -1;
}
int corners_on(const App& app) {
    int best = 0;
    for (int k = 1; k < int(corners().size()); ++k)
        if (std::abs(corners_value(app, k) - app.look.roundness) < std::abs(corners_value(app, best) - app.look.roundness)) best = k;
    return best;
}
constexpr const char* kGlassNames[3][2] = {{"sólido", "solid"}, {"fosco", "frosted"}, {"líquido", "liquid"}};
int glass_on(const App& app) { return std::clamp(int(std::lround(app.look.material)), 0, 2); }
// The last two sliders are only for liquid glass, so they can be hidden.
struct GlassRow {
    const char *pt, *en;
    float Look::*value;
    float least, most, step;
    bool liquid;
};
constexpr GlassRow kTunes[] = {{"opacidade", "opacity", &Look::clear_glass, 0.1f, 1, 0.05f, false},
                           {"desfoque", "blur", &Look::glass_blur, 0, 16, 1, false},
                           {"refração", "refraction", &Look::refraction, 0, 3, 0.25f, true},
                           {"brilho", "shine", &Look::sheen, 0, 3, 0.25f, true}};
constexpr int kTuneCount = int(std::size(kTunes));
bool tune_usable(const App& app, int k) { return glass_on(app) >= (kTunes[k].liquid ? 2 : 1); }
int tunes_shown(const App& app) {
    int n = 0;
    while (n < kTuneCount && tune_usable(app, n)) ++n;
    return n;
}
std::string tune_text(const App& app, int k) {
    const float v = app.look.*kTunes[k].value;
    char text[16];
    if (k == 0) std::snprintf(text, sizeof text, "%d%%", int(std::lround(v * 100)));
    else if (k == 1) std::snprintf(text, sizeof text, "%d", int(std::lround(v)));
    else std::snprintf(text, sizeof text, "%.1f", double(v));
    return text;
}

int part_count(int part) {
    switch (part) {
        case LookPicker::Language: return int(languages().size());
        case LookPicker::Mode: return 2;
        case LookPicker::Panels: return int(tints().size());
        case LookPicker::Glass: return 3;
        case LookPicker::GlassTune: return kTuneCount;
        case LookPicker::Focus: return int(focus_colors().size());
        case LookPicker::Pages: return 2;
        default: return int(corners().size());
    }
}
int part_on(const App& app, int part) {
    switch (part) {
        case LookPicker::Language: return language_on(app);
        case LookPicker::Mode: return app.settings.dark ? 0 : 1;
        case LookPicker::Panels: return tint_on(app);
        case LookPicker::Glass: return glass_on(app);
        case LookPicker::GlassTune: return -1;
        case LookPicker::Focus: return focus_on(app);
        case LookPicker::Pages: return app.settings.home_peek ? 1 : 0;
        default: return corners_on(app);
    }
}
void part_choose(App& app, int part, int k) {
    switch (part) {
        case LookPicker::Language: app.settings.portuguese = languages()[size_t(k)].portuguese, set_portuguese(app.settings.portuguese); break;
        case LookPicker::Mode: app.settings.dark = k == 0; break;
        case LookPicker::Panels: app.settings.tint = tints()[size_t(k)].id; break;
        case LookPicker::Glass: app.settings.look.material = float(k); break;
        case LookPicker::Focus: std::tie(app.settings.look.accent, app.settings.look.accent_to) = focus_pair(app, k); break;
        case LookPicker::Pages: app.settings.home_peek = k == 1; break;
        default: app.settings.look.roundness = corners_value(app, k);
    }
    app.settings.look.version++, app.wear_look();
}
std::string part_value(const App& app, int part) {
    switch (part) {
        case LookPicker::Language: {
            const LanguageChoice& l = languages()[size_t(language_on(app))];
            return l.name ? l.name : tr(l.pt, l.en);
        }
        case LookPicker::Mode: return app.settings.dark ? tr("escuro", "dark") : tr("claro", "light");
        case LookPicker::Panels: return tr(tint_of(app.settings.tint).pt, tint_of(app.settings.tint).en);
        case LookPicker::Glass: return tr(kGlassNames[glass_on(app)][0], kGlassNames[glass_on(app)][1]);
        case LookPicker::GlassTune: return "";
        case LookPicker::Focus: return focus_on(app) < 0 ? tr("o seu", "your own") : tr(focus_colors()[size_t(focus_on(app))].pt, focus_colors()[size_t(focus_on(app))].en);
        case LookPicker::Pages: return app.settings.home_peek ? tr("as do lado aparecem", "the ones beside are seen") : tr("uma de cada vez", "one at a time");
        default: return tr(corners()[size_t(corners_on(app))].pt, corners()[size_t(corners_on(app))].en);
    }
}

void draw_theme_tile(Canvas& c, const Rect& r, const Theme& th, Color accent, int radius) {
    c.fill_round(r, th.back, radius);
    const Rect panel{r.x + 3, r.y + 3, r.w - 6, r.h - 6};
    c.fill_round(panel, th.panel, std::max(1, radius - 2));
    c.fill({panel.x + 3, panel.y + 3, std::max(2, panel.w / 2), 2}, th.text);
    c.fill({panel.x + 3, panel.y + 7, std::max(2, panel.w / 3), 1}, th.dim);
    c.fill_round({panel.x + 3, panel.bottom() - 5, std::max(3, panel.w / 3), 3}, accent, 1);
}

// The panel of a page of the home, with its tiles, and the ones beside it cut by the edges.
void draw_pages(Canvas& c, const Rect& r, const Rect& panel, int gap, bool peek, auto&& paint) {
    const Rect was = c.clip();
    c.set_clip(intersect(was, r));
    for (int k = peek ? -1 : 0; k <= (peek ? 1 : 0); ++k) {
        const Rect at = panel.moved(k * (panel.w + gap), 0);
        const int inside = std::max(2, panel.h / 8), side = (panel.h - 2 * inside - 1) / 2, step = side + 1, n = (panel.w - 2 * inside + 1) / step, from = at.x + (panel.w - n * step + 1) / 2;
        paint(at, -1);
        for (int i = 0; i < 2 * n; ++i) paint(Rect{from + i % n * step, at.y + inside + i / n * step, side, side}, (i * 5 + k * 3 + 9) % 7);
    }
    c.set_clip(was);
}

// Simplified glass for thumbnails. blur, sheen and clear match the settings in Look.
void draw_glass_tile(Canvas& c, const Rect& r, const Theme& th, Color accent, int kind, int radius, int blur = 5, float clear = 0.5f, float sheen = 1) {
    c.fill_round(r, th.back, radius);
    const Rect was = c.clip();
    c.set_clip(intersect(was, r));
    c.circle(r.x + r.w / 4, r.y + r.h / 3, r.h / 3, accent);
    c.circle(r.right() - r.w / 4, r.bottom() - r.h / 4, r.h / 3, rgb(0x5fc2f0));
    c.circle(r.cx(), r.y + 2, r.h / 4, rgb(0xf27ab0));
    c.set_clip(was);
    const int ix = std::max(5, r.w / 6), iy = std::max(4, r.h / 5);
    const Rect panel{r.x + ix, r.y + iy, r.w - 2 * ix, r.h - 2 * iy};
    const int round = std::max(1, radius - 2);
    if (kind > 0 && blur > 0) c.frost(panel, round, 1, blur);
    c.fill_round(panel, see_through(th.panel, kind == 0 ? 0.96f : std::clamp(clear, 0.f, 1.f)), round);
    if (kind == 2) {
        const float k = std::clamp(sheen, 0.f, 2.f) / 2;
        c.fill({panel.x + round, panel.y, panel.w - 2 * round, 1}, see_through(rgb(0xffffff), 0.9f * k));
        c.fill({panel.x, panel.y + round, 1, panel.h - 2 * round}, see_through(rgb(0xffffff), 0.7f * k));
        c.fill({panel.x + round, panel.bottom() - 1, panel.w - 2 * round, 1}, see_through(rgb(0xffffff), 0.3f * k));
        c.fill({panel.right() - 1, panel.y + round, 1, panel.h - 2 * round}, see_through(rgb(0xffffff), 0.25f * k));
    }
    const int line = std::max(2, panel.h / 12);
    c.fill({panel.x + 2 * line, panel.y + 2 * line, std::max(2, panel.w / 2), line}, th.text);
    if (panel.h > 30) c.fill({panel.x + 2 * line, panel.y + 4 * line, std::max(2, panel.w / 3), std::max(1, line / 2)}, th.dim);
}

// Box blur, two passes in each direction.
Image out_of_focus(const Image& from, int reach) {
    if (reach < 1) return from;
    Image a = from, b(from.w, from.h);
    auto pass = [&](const Image& src, Image& dst, bool rows) {
        const int n = rows ? src.w : src.h, lines = rows ? src.h : src.w;
        for (int l = 0; l < lines; ++l) {
            auto at = [&](int i) -> Color { i = std::clamp(i, 0, n - 1); return rows ? src.at(i, l) : src.at(l, i); };
            uint32_t sum[4] = {};
            for (int i = -reach; i <= reach; ++i)
                for (int k = 0; k < 4; ++k) sum[k] += at(i) >> (8 * k) & 255;
            for (int i = 0; i < n; ++i) {
                Color out = 0;
                for (int k = 0; k < 4; ++k) out |= (sum[k] / uint32_t(2 * reach + 1)) << (8 * k);
                (rows ? dst.at(i, l) : dst.at(l, i)) = out;
                for (int k = 0; k < 4; ++k) sum[k] += (at(i + reach + 1) >> (8 * k) & 255) - (at(i - reach) >> (8 * k) & 255);
            }
        }
    };
    for (int twice = 0; twice < 2; ++twice) pass(a, b, true), pass(b, a, false);
    return a;
}

// Uses the real glass (Canvas::glass) over moving balls, so the sliders show the actual result.
void draw_glass_preview(App& app, Canvas& c, const Rect& r, const Theme& t) {
    static Canvas scene;
    scene.resize(r.w, r.h), scene.reset_clip(), scene.clear(0);
    scene.fill_round({0, 0, r.w, r.h}, t.back, app.look.tile());
    const float time = float(app.time);
    auto ball = [&](float x, float y, float size, Color color) { scene.circle(int(x * float(r.w)), int(y * float(r.h)), int(size * float(r.h)), color); };
    ball(0.28f + 0.14f * std::sin(time * 0.7f), 0.34f + 0.12f * std::cos(time * 0.9f), 0.3f, app.look.accent);
    ball(0.7f + 0.12f * std::cos(time * 0.6f), 0.7f + 0.1f * std::sin(time * 0.8f), 0.3f, rgb(0x5fc2f0));
    ball(0.52f + 0.2f * std::sin(time * 0.5f + 2), 0.12f + 0.08f * std::cos(time * 1.1f), 0.2f, rgb(0xf27ab0));
    c.blend(scene.image(), r.x, r.y);
    const Rect panel{r.x + r.w / 6, r.y + r.h / 4, r.w * 2 / 3, r.h / 2};
    const int round = std::min(app.look.panel(), panel.h / 2);
    if (glass_on(app) == 0) draw_panel(app, c, panel);
    else {
        c.fill_round(panel, 0, round);
        c.glass(panel, round, 1, std::make_shared<const Image>(out_of_focus(scene.image(), int(std::lround(app.look.glass_blur)))), r);
        const float tint = std::clamp(app.look.clear_glass, 0.f, 1.f) * (glass_on(app) == 2 ? 0.6f : 1.f);
        c.fill_round(panel, see_through(t.panel, tint), round);
        const Color rim = see_through(t.edge, 0.5f);
        c.fill({panel.x + round, panel.y, panel.w - 2 * round, 1}, rim), c.fill({panel.x + round, panel.bottom() - 1, panel.w - 2 * round, 1}, rim);
        c.fill({panel.x, panel.y + round, 1, panel.h - 2 * round}, rim), c.fill({panel.right() - 1, panel.y + round, 1, panel.h - 2 * round}, rim);
    }
    c.fill_round({panel.x + 12, panel.y + 12, panel.w / 2, 4}, t.text, 2);
    c.fill_round({panel.x + 12, panel.y + 22, panel.w / 3, 3}, t.dim, 1);
}

void draw_part_preview(App& app, Canvas& c, const Rect& r, const Theme& t, int part, const int colors[7]) {
    if (part == LookPicker::Language) return draw_small_home(app, c, r, t, colors);
    if (part == LookPicker::Glass || part == LookPicker::GlassTune) return draw_glass_preview(app, c, r, t);
    draw_small_wall(app, c, r, t);
    const int key = app.look.key();
    switch (part) {
        case LookPicker::Mode: {
            const Rect card{r.cx() - r.w * 3 / 10, r.cy() - r.h / 4, r.w * 3 / 5, r.h / 2};
            draw_panel(app, c, card, true);
            const int x = card.x + 12;
            c.fill_round({x, card.y + 12, card.w / 2, 4}, t.text, 2);
            c.fill_round({x, card.y + 22, card.w / 3, 3}, t.dim, 1);
            c.fill_round({x, card.bottom() - 18, 24, 10}, app.look.accent, 5);
            const int sx = card.right() - 20, sy = card.y + 18;
            if (app.settings.dark) c.circle(sx, sy, 7, rgb(0xf2e6b8)), c.circle(sx + 4, sy - 3, 6, t.panel);
            else {
                c.circle(sx, sy, 5, rgb(0xffc14d));
                for (int k = 0; k < 8; ++k) {
                    const float a = float(k) * 0.785f;
                    c.fill({sx + int(std::lround(std::cos(a) * 9)), sy + int(std::lround(std::sin(a) * 9)), 2, 2}, rgb(0xffc14d));
                }
            }
            break;
        }
        case LookPicker::Panels: {
            const int w = r.w * 3 / 5, h = r.h / 5;
            for (int k = 0; k < 3; ++k) {
                const Rect p{r.cx() - w / 2 + (k - 1) * 10, r.y + r.h / 5 + k * (h + 6), w, h};
                draw_panel(app, c, p, k > 0);
                c.fill_round({p.x + 10, p.cy() - 2, p.w / 3, 4}, k == 2 ? t.text : t.dim, 2);
            }
            break;
        }
        case LookPicker::Focus: {
            const int side = std::min(r.w / 5, r.h / 2), gap = side / 4, x0 = r.cx() - (3 * side + 2 * gap) / 2;
            for (int k = 0; k < 3; ++k) {
                const Rect tile{x0 + k * (side + gap), r.cy() - side / 2, side, side};
                c.fill_round(tile, mix(t.panel_light, t.panel, k == 1 ? 0 : 0.5f), app.look.tile());
                if (k == 1) draw_focus(app, c, tile, app.look.tile());
            }
            break;
        }
        case LookPicker::Pages: {
            const bool peek = app.settings.home_peek;
            const int w = r.w * (peek ? 66 : 74) / 100, h = w * 2 / 5;
            draw_pages(c, r, {r.cx() - w / 2, r.cy() - h / 2, w, h}, 6, peek, [&](const Rect& at, int tile) {
                static constexpr Color kTiles[] = {rgb(0xffb320), rgb(0x86d11f), rgb(0x5fc2f0), rgb(0xf27ab0), rgb(0xb89cf0), rgb(0xe0504a)};
                if (tile < 0) draw_panel(app, c, at);
                else c.fill_round(at.grown(-1), tile < 6 ? mix(kTiles[tile], t.panel, 0.15f) : t.panel_light, std::min(key, at.w / 4));
            });
            break;
        }
        default: {
            const Rect card{r.cx() - r.w * 7 / 20, r.cy() - r.h * 3 / 10, r.w * 7 / 10, r.h * 3 / 5};
            draw_panel(app, c, card, true);
            const int side = card.h / 2 - 8;
            for (int k = 0; k < 2; ++k) c.fill_round({card.x + 10 + k * (side + 8), card.y + 10, side, side}, mix(t.panel_light, t.panel, 0.3f * float(k)), app.look.tile());
            c.fill_round({card.x + 10, card.bottom() - 22, card.w - 20, 12}, t.panel_light, key);
        }
    }
}

}  // namespace

LookPicker::LookPicker(Part first, uint32_t chance) : first_(first) {
    for (int& k : colors_) chance = chance * 1664525u + 1013904223u, k = int((chance >> 8) % 64);
    start();
}

void LookPicker::start() {
    row_ = was_ = before_ = first_;
    std::fill(std::begin(since_), std::end(since_), 1.f), since_[first_] = 0;
}

void LookPicker::update(double dt) {
    changed_ += float(dt);
    if (row_ != was_) since_[was_] = 0, since_[row_] = 0, before_ = was_, was_ = row_;
    for (float& s : since_) s += float(dt);
    scroll_ = follow(scroll_, scroll_to_, dt, 16);
}

LookPicker::Went LookPicker::act(App& app, Act a) {
    if (a == Act::Ok && asked_ >= 0) {  // Clicked with the mouse.
        const int to = std::exchange(asked_, -1);
        if (to == part_on(app, row_)) return Went::Stay;
        part_choose(app, row_, to), changed_ = 0, app.mixer.sfx("nav");
        return Went::Changed;
    }
    if (a == Act::Ok) {
        if (last()) return Went::Done;
        return row_++, app.mixer.sfx("ok"), Went::Stay;
    }
    if (a == Act::Back) {
        if (row_ == first_) return Went::Back;
        return row_--, app.mixer.sfx("back"), Went::Stay;
    }
    if (a != Act::Up && a != Act::Down && a != Act::Left && a != Act::Right) return Went::Stay;
    if (row_ == GlassTune) {
        if (!tune_usable(app, 0)) return app.mixer.sfx("back"), Went::Stay;
        if (a == Act::Up || a == Act::Down) {
            int to = tune_ + (a == Act::Down ? 1 : -1);
            while (to >= 0 && to < kTuneCount && !tune_usable(app, to)) to += a == Act::Down ? 1 : -1;
            if (to < 0 || to >= kTuneCount) return Went::Stay;
            return tune_ = to, app.mixer.sfx("nav"), Went::Stay;
        }
        if (!tune_usable(app, tune_)) tune_ = 0;
        const GlassRow& k = kTunes[tune_];
        float& v = app.settings.look.*k.value;
        const float to = std::clamp(std::round((v + (a == Act::Right ? k.step : -k.step)) / k.step) * k.step, k.least, k.most);
        if (to == v) return app.mixer.sfx("back"), Went::Stay;
        v = to, app.settings.look.version++, app.wear_look(), changed_ = 0, app.mixer.sfx("nav");
        return Went::Changed;
    }
    const bool lines = a == Act::Up || a == Act::Down;
    const int step = a == Act::Down || a == Act::Right ? 1 : -1, on = part_on(app, row_), n = part_count(row_);
    int to = on < 0 ? (step > 0 ? 0 : n - 1) : on + step;
    if (lines) to = row_ == Panels ? on + step * kTintColumns : row_ == Language ? on + step * 2 : -1;
    if (row_ == Language)
        // Skip languages that are not available yet.
        while (to >= 0 && to < n && languages()[size_t(to)].soon) to += step;
    if (to < 0 || to >= n || to == on) return Went::Stay;
    part_choose(app, row_, to), changed_ = 0, app.mixer.sfx("nav");
    return Went::Changed;
}

void LookPicker::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const bool wide = r.w >= 300;
    const int lw = wide ? std::clamp(r.w * 49 / 100, 120, 230) : r.w, top = r.y, gap = 4, key = app.look.key();
    auto choice = [&](int k, Rect box, bool lit, bool active, auto&& paint) {
        if (active && !(row_ == Language && languages()[size_t(k)].soon) &&
            app.spots.add(c, box.grown(gap / 2), nullptr, [this, k](App& app) { asked_ = k, Spots::press(app, Act::Ok); }) && !lit) box = box.moved(0, -1);
        if (lit && active && changed_ < 0.09f) box = box.moved(0, -2);
        if (lit) c.fill_round(box.grown(2), app.look.accent, key + 2);
        paint(box);
        if (lit) draw_focus(app, c, box, key, active ? 1 : 0.35f);
    };
    auto gradient = [&](const Rect& box, Color from, Color to) {
        for (int i = 0; i < box.w; ++i) {
            const bool end = i == 0 || i == box.w - 1;
            c.fill({box.x + i, box.y + (end ? 1 : 0), 1, box.h - (end ? 2 : 0)}, mix(from, to, float(i) / float(std::max(1, box.w - 1))));
        }
    };
    const int cell = (lw - 8 - gap * (kTintColumns - 1)) / kTintColumns, tint_h = std::max(12, cell * 2 / 3);
    const int tint_lines = (int(tints().size()) + kTintColumns - 1) / kTintColumns, below = 14;
    const int inners[kParts] = {(part_count(Language) + 1) / 2 * (18 + gap) + 6 + below + 6, 22 + 12, tint_lines * (tint_h + gap) + 6 + below, 28 + 6 + below, tunes_shown(app) ? tunes_shown(app) * 20 + 10 : 22, 14 + 10 + below, 22 + 10 + below, 28 + 6 + below};
    const int parts = kParts - first_;
    auto bar_with = [&](int open) { return float(std::clamp((r.h - inners[open] - 8 * (parts - 1)) / parts, 24, 36)); };
    const float k = ease_out(std::min(1.f, since_[row_] / 0.2f));
    const int bar = int(std::lround(bar_with(before_) + (bar_with(row_) - bar_with(before_)) * k));

    // Scroll as little as possible, keeping the previous part visible.
    const Rect view{r.x - 4, top, lw + 8, r.bottom() - top};
    int total = 0, open_top = 0, open_bottom = 0;
    for (int part = first_; part < kParts; ++part) {
        if (part == row_) open_top = total, open_bottom = total + bar + inners[part];
        total += bar + (part == row_ ? inners[part] : 0) + 8;
    }
    const int most = std::max(0, total - 8 - view.h);
    int to = std::clamp(open_top - (bar + 8), 0, most);
    if (open_bottom - to > view.h) to = std::min(most, open_bottom - view.h);
    roll_.area(app, c, view, 1, float(most), scroll_), scroll_to_ = roll_.to(row_ * kTuneCount + tune_, float(to));
    const int scroll = int(std::lround(scroll_));

    melt_.keep(c, view);
    c.set_clip(view);
    int y = top - scroll;
    const char* names[kParts] = {tr("idioma", "language"), tr("modo", "mode"), tr("cor dos painéis", "panel colour"), tr("vidro", "glass"), tr("efeito do vidro", "glass effect"), tr("cor do foco", "focus colour"),
                                     tr("cantos", "corners"), tr("páginas da home", "home pages")};
    for (int part = first_; part < kParts; ++part) {
        const bool active = part == row_;
        const float since = since_[part];
        const Rect b{r.x, y, lw, bar};
        const bool under = !active && app.spots.add(c, b, nullptr, [this, part](App& app) { row_ = part, app.mixer.sfx("nav"); });
        c.fill_round(b, active || under ? t.panel_light : mix(t.panel_light, t.panel, 0.6f), key);
        const std::string number = std::to_string(part - first_ + 1) + "/" + std::to_string(kParts - first_);
        c.text(b.x + 10, b.cy() - 2, number, active ? app.look.accent : t.dim);
        const int label_x = b.x + 18 + Canvas::text_width(number);
        c.text(label_x, b.cy() - 2, ellipsis(names[part], b.right() - 12 - (active ? sides_width(app) : 22) - label_x), active ? t.text : t.dim);
        if (active) draw_sides(app, c, b.right() - 8 - sides_width(app), b.cy()), draw_focus(app, c, b, key);
        y += bar;
        const int inner = inners[part];
        const float open_by = active ? ease_back(std::min(1.f, since / 0.3f), app.look.bounce * 0.6f) : 1 - std::min(1.f, since / 0.14f);
        const int shown = std::max(0, int(std::lround(open_by * float(inner))));
        if (shown > 0) {
            c.set_clip(Rect{r.x - 4, std::max(y, view.y), lw + 8, std::min(y + shown, view.bottom()) - std::max(y, view.y)});
            auto drop = [&](int k) { return active ? int(std::lround((1 - ease_out(std::clamp((since - 0.04f - float(k) * 0.025f) / 0.16f, 0.f, 1.f))) * 6)) : 0; };
            const int on = part_on(app, part), x0 = r.x + 4, w = lw - 8;
            int below_y = y + 6;
            switch (part) {
                case Language: {
                    const int half = (w - gap) / 2;
                    for (int k = 0; k < part_count(Language); ++k) {
                        const bool soon = languages()[size_t(k)].soon;
                        const LanguageChoice& l = languages()[size_t(k)];
                        choice(k, {x0 + (k % 2) * (half + gap), y + 6 + (k / 2) * (18 + gap) - drop(k), half, 18}, k == on, active, [&](const Rect& at) {
                            c.fill_round(at, mix(t.panel_light, t.panel, soon ? 0.75f : 0.35f), key);
                            const Image& f = flag(l.code);
                            c.blend(f, at.x + 5, at.cy() - f.h / 2, soon ? 0.3f : 1.f);
                            const int x = at.x + 5 + f.w + 5;
                            c.text(x, at.cy() - 2, ellipsis(l.name ? l.name : tr(l.pt, l.en), at.right() - 2 - x), soon ? mix(t.dim, t.panel, 0.5f) : t.text);
                        });
                    }
                    below_y = y + 6 + (part_count(Language) + 1) / 2 * (18 + gap) + 2;
                    break;
                }
                case Mode: {
                    const int half = (w - gap) / 2;
                    for (int k = 0; k < 2; ++k)
                        choice(k, {x0 + k * (half + gap), y + 6 - drop(k), half, 22}, k == on, active, [&](const Rect& at) {
                            const Theme& th = theme_colors(k == 0, app.settings.tint);
                            c.fill_round(at, th.panel, key);
                            c.fill_round({at.x + 5, at.cy() - 4, 8, 8}, th.back, 2);
                            c.text(at.x + 18, at.cy() - 2, k == 0 ? tr("escuro", "dark") : tr("claro", "light"), th.text);
                        });
                    below_y = -1;
                    break;
                }
                case Panels:
                    for (int k = 0; k < part_count(Panels); ++k)
                        choice(k, {x0 + (k % kTintColumns) * (cell + gap), y + 6 + (k / kTintColumns) * (tint_h + gap) - drop(k), cell, tint_h}, k == on, active,
                               [&](const Rect& at) { draw_theme_tile(c, at, theme_colors(app.settings.dark, tints()[size_t(k)].id), app.look.accent, key); });
                    below_y = y + 6 + tint_lines * (tint_h + gap) + 2;
                    break;
                case Glass: {
                    const int n = part_count(Glass), gw = (w - gap * (n - 1)) / n;
                    for (int k = 0; k < n; ++k)
                        choice(k, {x0 + k * (gw + gap), y + 6 - drop(k), gw, 28}, k == on, active,
                               [&](const Rect& at) { draw_glass_tile(c, at, t, app.look.accent, k, key); });
                    below_y = y + 6 + 28 + 6;
                    break;
                }
                case GlassTune: {
                    const int n = tunes_shown(app);
                    for (int k = 0; k < n; ++k) {
                        const bool lit = active && k == std::min(tune_, n - 1);
                        const Rect line{x0, y + 6 + k * 20 - drop(k), w, 18};
                        if (active) app.spots.pick(c, line.grown(1), tune_, k), app.spots.add(c, line.grown(1), nullptr), app.spots.quiet();
                        if (lit) draw_focus(app, c, line.grown(1), key);
                        c.text(line.x + 6, line.cy() - 2, ellipsis(tr(kTunes[k].pt, kTunes[k].en), w - 6 - 24 - 8 - 76 - 10), lit ? t.text : mix(t.text, t.dim, 0.4f));
                        const float frac = (app.look.*kTunes[k].value - kTunes[k].least) / (kTunes[k].most - kTunes[k].least);
                        draw_slider(app, c, line.right() - 4, line.cy(), frac, tune_text(app, k));
                    }
                    below_y = -1;
                    if (!n) c.text(x0 + 6, y + 10, ellipsis(tr("nada para ajustar no sólido", "nothing to tune on solid"), w - 6), t.dim);
                    break;
                }
                case Focus: {
                    const int n = part_count(Focus), fw = (w - gap * (n - 1)) / n;
                    for (int k = 0; k < n; ++k)
                        choice(k, {x0 + k * (fw + gap), y + 6 - drop(k), fw, 14}, k == on, active,
                               [&](const Rect& at) { gradient(at, focus_pair(app, k).first, focus_pair(app, k).second); });
                    below_y = y + 6 + 14 + 6;
                    break;
                }
                case Pages: {
                    const int half = (w - gap) / 2;
                    for (int k = 0; k < 2; ++k)
                        choice(k, {x0 + k * (half + gap), y + 6 - drop(k), half, 28}, k == on, active, [&](const Rect& at) {
                            c.fill_round(at, mix(t.panel_light, t.panel, 0.3f), key);
                            const int pw = std::min(40, at.w / 2);
                            draw_pages(c, at.grown(-2), {at.cx() - pw / 2, at.cy() - 9, pw, 18}, 4, k == 1, [&](const Rect& box, int tile) {
                                c.fill_round(box, tile < 0 ? t.panel : tile % 3 ? t.dim : t.text, tile < 0 ? 2 : 1);
                            });
                        });
                    below_y = y + 6 + 28 + 6;
                    break;
                }
                default: {
                    const int m = part_count(Corner), cw = (w - gap * (m - 1)) / m;
                    for (int k = 0; k < m; ++k)
                        choice(k, {x0 + k * (cw + gap), y + 6 - drop(k), cw, 22}, k == on, active, [&](const Rect& at) {
                            c.fill_round(at, mix(t.panel_light, t.panel, 0.3f), key);
                            c.fill_round({at.cx() - 9, at.cy() - 6, 18, 12}, t.dim, int(std::lround(4 * corners_value(app, k))));
                        });
                    below_y = y + 6 + 22 + 6;
                }
            }
            if (part == Language) {
                draw_note(app, c, {x0, below_y - 2, w, kNoteHeight}, tr("os apagados vêm em breve", "the faded ones come soon"));
            }
            else if (below_y >= 0) c.text(x0, below_y, part_value(app, part), t.dim);
            c.set_clip(view);
            y += shown;
        }
        y += 8;
    }
    c.reset_clip();
    melt_.draw(c, scroll, std::max(0, most - scroll)), draw_more_beside(app, c, r.x + lw, r.x + lw + kPreviewGap, view, scroll, std::max(0, most - scroll), &roll_);
    const int rise = int(std::lround((1 - ease_out(std::min(1.f, since_[row_] / 0.22f))) * 8));
    if (wide) draw_part_preview(app, c, Rect{r.x + lw + kPreviewGap, top, r.w - lw - kPreviewGap, r.bottom() - top}.moved(0, rise + (changed_ < 0.09f ? -2 : 0)), t, row_, colors_);
}

}  // namespace catui
