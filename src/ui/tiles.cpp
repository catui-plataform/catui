#include "ui/tiles.hpp"

#include <algorithm>
#include <cmath>

#include "ui/switch_game.hpp"

namespace catui {

static Color light_of(const Game& g) {  // Average color of the cover, with more saturation.
    if (g.cover.empty()) return rgb(g.system->color);
    double sum[3] = {}, weight = 0;
    for (size_t i = 0; i < g.cover.px.size(); i += 97) {
        const Color p = g.cover.px[i];
        const int r = int(p & 255), gr = int(p >> 8 & 255), b = int(p >> 16 & 255);
        const double k = 1 + std::max({r, gr, b}) - std::min({r, gr, b});
        sum[0] += k * r, sum[1] += k * gr, sum[2] += k * b, weight += k;
    }
    return 0xff000000u | uint32_t(sum[0] / weight) | uint32_t(sum[1] / weight) << 8 | uint32_t(sum[2] / weight) << 16;
}

void Room::update(App& app, const Game* chosen, double dt) {
    const Color light = chosen ? light_of(*chosen) : app.look.accent;
    const bool first = light_[0] < 0;
    for (int i = 0; i < 3; ++i) light_[i] = first ? float(light >> (8 * i) & 255) : light_[i] + (float(light >> (8 * i) & 255) - light_[i]) * (1 - std::exp(-5 * float(dt)));
}
Still::Key Room::key(App& app, const Canvas& c, const Rect& panel, int x) const {
    Still::Key key{c.w(), c.h(), panel.y, panel.h, app.settings.dark, app.look.version};
    if (!app.settings.wallpaper.file.empty()) key.insert(key.end(), {x / 8, int(light_[0]) / 4, int(light_[1]) / 4, int(light_[2]) / 4, int(amount * 32)});
    return key;
}
float Room::strength(const App& app, const Entrance& entrance) const { return app.look.room * amount * entrance.seen(turn::panel); }
void Room::light_waves(App& app, const Rect& focus, const Entrance& entrance) const {
    app.wave_light = {light(), float(focus.cx()), float(focus.cy()), strength(app, entrance), app.time};
}
void Room::draw(App& app, Canvas& c, const Rect& panel, int x, Entrance& entrance, bool paneled) {
    Still::Key same = entrance.done() ? key(app, c, panel, x) : Still::Key{};
    if (!same.empty()) same.push_back(paneled);
    back_.draw(c, same, [&] {
        draw_pattern(app, c);
        if (!entrance.done()) c.clear(see_through(app.theme().back, 1 - entrance.seen(turn::panel)));
        if (!app.settings.wallpaper.file.empty())
            c.glow(light(), x / 8 * 8, c.h() / 2, c.w() / 2, c.h() * 2 / 3, (app.settings.dark ? 0.34f : 0.4f) * strength(app, entrance));
        if (paneled) entrance.piece(c, panel.grown(14), turn::panel, [&](Canvas& on) { draw_panel(app, on, panel); });
    });
}

// Special values for the game index in cache keys.
constexpr int kRim = Tiles::kRim, kEmpty = -2, kLarge = -1, kSmall = -4, kMark = -5, kBare = -6, kMediaBare = -7, kReceived = -8;

// Shadow, faded edges and highlight drawn over the image.
static Image finish(const Theme& t, const Look& look, bool dark, int width, int height, int radius) {
    Image out(width + 2 * kRim, height + 2 * kRim);
    const float w = float(width), h = float(height), soft = std::min(11.f, std::min(w, h) / 4);
    const Color melt = dark ? rgb(0x0b0d12) : rgb(0xffffff);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const float px = float(x - kRim) + 0.5f, py = float(y - kRim) + 0.5f;
            const float under = std::clamp(1 - edge_distance(px, py - 2, w, h, float(radius)) / (kRim - 2), 0.f, 1.f);
            Color p = see_through(t.shadow, std::min(1.f, under * under * (dark ? 0.3f : 0.16f) * look.shadow));
            if (in_round(x - kRim, y - kRim, width, height, radius)) {
                const float k = std::clamp(1 + edge_distance(px, py, w, h, float(radius)) / soft, 0.f, 1.f);
                p = see_through(melt, k * k * 0.8f * look.melt);
                if (on_rim(x - kRim, y - kRim, width, height, radius)) p = over(see_through(dark ? t.edge : t.panel_light, dark ? 0.4f - 0.24f * py / h : 0.6f), p);
            }
            out.at(x, y) = p;
        }
    return out;
}
// Only depends on the size and the look, so all screens share them.
static const Image& finished(App& app, const Rect& r, int radius) {
    static std::map<std::tuple<int, int, int>, Image> all;
    static int look = -1;
    static bool dark = true;
    static std::string tint;
    if (all.size() > 80 || look != app.look.version || dark != app.settings.dark || tint != app.settings.tint) all.clear(), look = app.look.version, dark = app.settings.dark, tint = app.settings.tint;
    auto [it, made] = all.try_emplace({r.w, r.h, radius});
    if (made) it->second = finish(app.theme(), app.look, app.settings.dark, r.w, r.h, radius);
    return it->second;
}
bool moves(const fs::path& file) { return !file.empty() && !is_picture(file); }

std::shared_ptr<const Image> moving_frame(App& app, std::map<std::string, Showing>& kept, const fs::path& art) {
    // Already converted files can be played without ffmpeg.
    if (!moves(art) || app.animations.state(art) != Animations::Ready) return nullptr;
    if (kept.size() > 32) kept.clear();
    Showing& s = kept[art.string()];
    // Blend transparency with the panel color, since a fine image would show black below it.
    const Color back = app.theme().panel;
    return app.animations.show(s, art, app.time, Motion{}, kTilePicture, kTilePicture, back) ? s.fine : nullptr;
}

Color quiet_color(const Theme& t) { return mix(t.panel, t.panel_light, 0.5f); }

Image game_picture(App& app, int game, const std::string& name, int w, int h, const fs::path& chosen, const Crop& crop) {
    const Game* g = game < 0 ? nullptr : &app.library.games()[size_t(game)];
    if (const fs::path& art = g ? g->wears(chosen) : chosen; !art.empty()) {
        if (const auto worn = app.art.image(art)) return app.art.fitted(worn, w, h, crop);
        if (app.art.awaits(art)) return Image(w, h, 0xff000000u | quiet_color(app.theme()));
    }
    if (g && !g->cover.empty()) return cover_fit(g->cover, w, h, crop);
    const Theme& t = app.theme();
    const Color color = g ? mix(rgb(g->system->color), t.panel, !g->missing().empty() ? 0.7f : 0.2f) : t.panel_light;
    Canvas one;
    one.resize(w, h), one.clear(color);
    if (g && !g->icon.empty()) {
        if (!g->icon.see_through()) return cover_fit(g->icon, w, h);
        // As large as it fits in a circle too.
        const int side = std::max(8, std::min(w, h) * 5 / 8);
        const Image icon = fit_inside(g->icon, side, side);
        one.blend(icon, (w - icon.w) / 2, (h - icon.h) / 2);
        return one.image();
    }
    draw_head(one, w / 2 - 7, h / 2 - (h > 60 ? 12 : 6), mix(color, brand::black, 0.35f));
    if (h > 60) one.text_center(w / 2, h / 2 + 8, ellipsis(name, w - 24), brand::cream);
    return one.image();
}
static Image empty_place(const Theme& t, int w, int h, int radius) {
    Image out(w + 2 * kRim, h + 2 * kRim);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!in_round(x, y, w, h, radius)) continue;
            const float k = std::clamp(1 + edge_distance(float(x) + 0.5f, float(y) + 0.5f, float(w), float(h), float(radius)) / 7, 0.f, 1.f);
            out.at(x + kRim, y + kRim) = on_rim(x, y, w, h, radius) ? see_through(t.panel_light, 0.6f) : see_through(mix(t.back, t.panel_light, k * k * 0.5f), 0.35f + 0.2f * k * k);
        }
    return out;
}

template <class Make>
const Image& Tiles::kept(App& app, int what, const Rect& r, int round, Make make, const std::string& art) {
    if (art_.size() > 150 || dark_ != app.settings.dark || look_ != app.look.version || arrived_ != app.art.arrived())
        art_.clear(), dark_ = app.settings.dark, look_ = app.look.version, arrived_ = app.art.arrived();
    const std::tuple key{what, r.w, r.h, round, art};
    if (auto it = art_.find(key); it != art_.end()) return it->second;
    Image made = make();  // Call it first, it may add other images to the cache.
    return art_[key] = std::move(made);
}

void Tiles::draw_empty(App& app, Canvas& c, const Rect& r, int radius) {
    c.blend(kept(app, kEmpty, r, radius, [&] { return empty_place(app.theme(), r.w, r.h, radius); }), r.x - kRim, r.y - kRim);
}

static const std::shared_ptr<const Image>& hold(App& app, MediaShown::Held& held, const fs::path& file) {
    if (auto image = app.art.image(file); image || held.file != file) held = {file, std::move(image)};
    return held.image;
}

static Animations::State shape(App& app, Showing& s, MediaShown::Held& held, const fs::path& file, double time, const Motion& motion, int w, int h, Color back) {
    if (is_picture(file)) {
        const auto& picture = hold(app, held, file);
        app.animations.show_still(s, picture, motion, w, h, back);
        return picture ? Animations::Ready : Animations::Working;
    }
    const Animations::State state = app.animations.state(file);
    return state == Animations::Ready && !app.animations.show(s, file, time, motion, w, h, back) ? Animations::Reading : state;
}

void Tiles::draw_media(App& app, Canvas& c, MediaShown& s, const Media& m, const Rect& r, int radius, float near, Detail detail) {
    const Theme& t = app.theme();
    auto mark = [&] {
        for (int i = 0; i < 9; ++i) c.fill({r.cx() - 2, r.cy() - 4 + i, 1 + std::min(i, 8 - i), 1}, t.dim);
    };
    auto frame = [&] { c.blend(finished(app, r, radius), r.x - kRim, r.y - kRim); };
    if (m.files.empty()) return;
    const Color back = mix(t.panel, t.back, 0.5f);
    const int n = int(m.files.size());
    double since;
    float gone;
    const int k = m.slide(app.time, since, gone), turn = int(std::lround(since / double(std::max(1, m.seconds)))) & 1;
    const fs::path& file = m.files[size_t(k)];
    auto detailed = [&] {
        if (detail == Detail::Off) return;
        if (s.owner_of != file) {  // Find out which game it belongs to by its folder.
            s.owner_of = file, s.owner = -1;
            const auto& games = app.library.games();
            for (int i = 0; i < int(games.size()) && s.owner < 0; ++i)
                if (games[size_t(i)].system && file.parent_path() == games[size_t(i)].media_dir()) s.owner = i;
        }
        draw_detail(app, c, r, radius, detail, s.owner, media_name(m.files, size_t(k)), n, k, gone);
    };
    if (const auto still = is_picture(file) || moves(file) ? hold(app, s.held[turn], file) : nullptr; still && still->see_through())
        return draw_bare(app, c, kMediaBare, file, *still, r, near), detailed();
    Showing& now = s.slide[turn];
    const Animations::State state = shape(app, now, s.held[turn], m.files[size_t(k)], app.time - since, m.motion, r.w, r.h, back);
    float zoom, dx, dy;
    tile_float(app, r, near, zoom, dx, dy);
    const float in = n > 1 ? std::clamp(float(app.time - since) / 0.35f, 0.f, 1.f) : 1;
    if (in < 1 && shape(app, s.slide[1 - turn], s.held[1 - turn], m.files[size_t((k + n - 1) % n)], double(m.seconds), m.motion, r.w, r.h, back) == Animations::Ready)
        c.fine(s.slide[1 - turn].fine, s.slide[1 - turn].small, r, radius, zoom, dx, dy);
    else if (state != Animations::Ready) {
        draw_empty(app, c, r, radius);
        if (state == Animations::Working) draw_loading(app, c, r.cx(), r.cy(), std::min(11, std::min(r.w, r.h) / 2 - 4));
        else if (state != Animations::Reading) mark();
    }
    if (state == Animations::Ready) c.fine(now.fine, now.small, r, radius, zoom, dx, dy, ease_out(in));
    frame();
    detailed();
}

static constexpr int kHigh = 19, kMargin = 3, kMarkSide = kHigh - 2 * kMargin;  // Of the label of a tile.

void Tiles::draw_detail(App& app, Canvas& c, const Rect& r, int radius, Detail d, int game, const std::string& name, int n, int k, float gone,
                        const fs::path& art, const std::shared_ptr<const Image>& picture) {
    if (d == Detail::Off || r.w < 28 || r.h < 30) return;
    if (d == Detail::Detailed && r.w < 44) d = Detail::Minimal;
    const Theme& t = app.theme();
    // The icon has the same margin on all sides and a smaller radius, so both corners are
    // concentric.
    const int round = std::min(radius, 5), side = kMarkSide, inner = std::max(1, round - kMargin);
    // Fit the width to the text, with the same margin on the right as above and below.
    const int after = (kHigh - 5) / 2, words = kMargin + side + 4 + std::max(Canvas::text_width(name), n > 1 ? n * 4 : 0) + after;
    const Rect bar{r.x + 4, r.bottom() - 4 - kHigh, d == Detail::Minimal ? kHigh : std::min(r.w - 8, words), kHigh};
    draw_panel(app, c, bar, true, round);
    const Rect icon{bar.x + kMargin, bar.y + kMargin, side, side};
    if (picture) {
        c.fine(picture, kept(app, kMark, icon, inner, [&] { return cover_fit(*picture, side, side); }, "|" + art.string()), icon, inner, 1, 0, 0);
    } else if (!art.empty() || game == kNoMark) {
        const Image& mark = kept(app, kMark, icon, inner, [&] { return game_picture(app, -1, name, side, side, art); }, "|" + art.string());
        c.fine(art.empty() ? nullptr : app.art.image(art), mark, icon, inner, 1, 0, 0);
    } else if (game < 0) {
        c.fill_round(icon, t.panel_light, inner);
        c.mask(mask::monitor, 7, icon.x + (side - 9) / 2, icon.y + (side - 7) / 2, t.text);
    } else {
        const Game& g = app.library.games()[size_t(game)];
        const fs::path worn = app.art.worn(ArtPlace::Library, g.path);
        const Image& mark = kept(app, kMark, icon, inner, [&] { return game_picture(app, game, g.name, side, side, worn); }, g.path.string() + "|" + worn.string());
        const fs::path& wears = g.wears(worn);
        c.fine(wears.empty() ? nullptr : app.art.image(wears), mark, icon, inner, 1, 0, 0);
    }
    if (d == Detail::Minimal) return;
    const int x = icon.right() + 4, w = bar.right() - after - x;
    c.text(x, n > 1 ? icon.y + 1 : icon.y + (side - 5) / 2, ellipsis(name, w), t.text);
    if (n < 2) return;
    // One progress bar per file. Without enough room, a single one.
    const int gap = n * 3 <= w ? 2 : 0, y = icon.bottom() - 2;
    for (int i = 0; i < n; ++i) {
        const int x0 = x + i * (w + gap) / n, x1 = x + (i + 1) * (w + gap) / n - gap;
        if (x1 <= x0) continue;
        // Draw the last pixel partially, for a smooth progress.
        const float filled = i < k ? float(x1 - x0) : i > k ? 0 : std::clamp(float(x1 - x0) * gone, 0.f, float(x1 - x0));
        const int full = int(filled);
        c.fill({x0, y, x1 - x0, 2}, t.panel_light);
        c.fill({x0, y, full, 2}, app.look.accent);
        if (full < x1 - x0 && filled > float(full)) c.fill({x0 + full, y, 1, 2}, mix(t.panel_light, app.look.accent, filled - float(full)));
    }
}

void Tiles::draw_received(App& app, Canvas& c, const std::string& mark, const std::shared_ptr<const Image>& image, bool clear, const Rect& r, int radius) {
    const Image& small = kept(app, kReceived, r, radius, [&] { return cover_fit(*image, r.w, r.h); }, mark);
    if (clear) return c.blend(small, r.x, r.y);
    c.fine(image, small, r, radius, 1, 0, 0);
    c.blend(finished(app, r, radius), r.x - kRim, r.y - kRim);
}

void Tiles::draw_moving(App& app, Canvas& c, const std::shared_ptr<const Image>& frame, const Image& small, const Rect& r, int radius) {
    c.fine(frame, small, r, radius, 1, 0, 0);
    c.blend(finished(app, r, radius), r.x - kRim, r.y - kRim);
}

const char* detail_name(Detail d) {
    return d == Detail::Detailed ? tr("detalhado", "detailed") : d == Detail::Minimal ? tr("mínimo", "minimal") : tr("desligado", "off");
}

void tile_float(App& app, const Rect& r, float near, float& zoom, float& dx, float& dy) {
    const float time = float(app.time), reach = near * std::min(app.look.floating, float(std::min(r.w, r.h)) * app.look.zoom * 0.4f);
    zoom = 1 + app.look.zoom * near, dx = reach * std::sin(time * 0.7f), dy = reach * std::cos(time * 0.53f);
}

void Tiles::draw(App& app, Canvas& c, int game, const std::string& name, const Rect& r, int radius, float near, const fs::path& chosen, const Crop& crop) {
    const fs::path& art = game < 0 ? chosen : app.library.games()[size_t(game)].wears(chosen);
    std::shared_ptr<const Image> fine = art.empty() ? nullptr : app.art.image(art);
    if (fine && fine->see_through()) return draw_bare(app, c, game, art, *fine, r, near);
    if (fine)
        if (auto frame = moving_frame(app, moving_, art)) fine = std::move(frame);
    // Without a picture it's what is drawn of the game itself, whose number changes with the library.
    const std::string key = (art.empty() && game >= 0 ? app.library.games()[size_t(game)].path : art).string() + "|" + std::to_string(crop.zoom) + "," + std::to_string(crop.x) + "," + std::to_string(crop.y) + (fine ? "" : "|-");
    // The canvas only needs a low resolution copy, the presenter draws the full image.
    if (near > 0) {
        const Image& large = kept(app, game, r, kLarge, [&] { return game_picture(app, game, name, r.w * 9 / 8, r.h * 9 / 8, art, crop); }, key);
        float zoom, dx, dy;
        tile_float(app, r, near, zoom, dx, dy);
        if (fine) c.fine(fine, large, r, radius, zoom, dx, dy, 1, crop);
        else c.picture(large, r, radius, zoom, dx, dy);
        return c.blend(finished(app, r, radius), r.x - kRim, r.y - kRim);
    }
    if (fine) {
        c.fine(fine, kept(app, game, r, kSmall, [&] { return game_picture(app, game, name, r.w, r.h, art, crop); }, key), r, radius, 1, 0, 0, 1, crop);
        return c.blend(finished(app, r, radius), r.x - kRim, r.y - kRim);
    }
    c.blend(kept(app, game, r, radius, [&] {
        Canvas one;
        one.resize(r.w + 2 * kRim, r.h + 2 * kRim), one.clear(0);
        one.picture(game_picture(app, game, name, r.w, r.h, art, crop), {kRim, kRim, r.w, r.h}, radius, 1, 0, 0);
        one.blend(finished(app, r, radius), 0, 0);
        return one.image();
    }, key), r.x - kRim, r.y - kRim);
}

void Tiles::prepare(App& app, int game, const Rect& r, const fs::path& chosen, const Crop& crop) {
    const Game* g = game < 0 ? nullptr : &app.library.games()[size_t(game)];
    const fs::path& art = g ? g->wears(chosen) : chosen;
    app.art.fit_ahead(art, r.w, r.h, crop), app.art.fit_ahead(art, r.w * 9 / 8, r.h * 9 / 8, crop);
    if (g) app.art.fit_ahead(g->wears(app.art.worn(ArtPlace::Library, g->path)), kMarkSide, kMarkSide);
}

void Tiles::draw_bare(App& app, Canvas& c, int game, const fs::path& art, const Image& image, const Rect& r, float near) {
    float zoom, dx, dy;
    tile_float(app, r, near, zoom, dx, dy);
    const float k = std::min(float(r.w) / float(image.w), float(r.h) / float(image.h)) / (1 + app.look.zoom) * zoom;
    const int w = std::max(1, int(std::lround(float(image.w) * k))), h = std::max(1, int(std::lround(float(image.h) * k)));
    const Rect at{r.cx() - w / 2 + int(std::lround(dx)), r.cy() - h / 2 + int(std::lround(dy)), w, h};
    // Blend it into the canvas, so glass and blur effects still work.
    if (moves(art) && app.animations.state(art) == Animations::Ready) {
        if (bare_.size() > 32) bare_.clear();
        Showing& s = bare_[art.string()];
        if (app.animations.show(s, art, app.time, Motion{}, w, h, kClear)) return c.blend(s.small, at.x, at.y);
    }
    c.blend(kept(app, game, at, kBare, [&] { return fit_inside(image, w, h); }, art.string()), at.x, at.y);
}

void come_closer(std::vector<float>& near, int focus, double dt) {
    for (size_t i = 0; i < near.size(); ++i) {
        const float to = int(i) == focus ? 1.f : 0.f;
        near[i] += (to - near[i]) * (1 - std::exp(-7 * float(dt)));
        if (std::fabs(to - near[i]) < 0.004f) near[i] = to;
    }
}
bool only_focus_moves(const std::vector<float>& near, int focus) {
    for (size_t i = 0; i < near.size(); ++i)
        if (near[i] > 0 && int(i) != focus) return false;
    return true;
}

void draw_divider(App& app, Canvas& c, const Rect& r, bool upright) {
    const Theme& t = app.theme();
    const Color ink = mix(t.panel_light, t.text, 0.25f);
    const int n = (upright ? r.h : r.w) - 6, soft = std::min(14, n / 3);
    for (int i = 0; i < n; ++i) {
        const float k = std::min(1.f, float(std::min(i, n - 1 - i) + 1) / float(std::max(1, soft)));
        c.fill(upright ? Rect{r.cx() - 1, r.y + 3 + i, 2, 1} : Rect{r.x + 3 + i, r.cy() - 1, 1, 2}, see_through(ink, k));
    }
}

void draw_no_games(App& app, Canvas& c, const Rect& panel) {
    const Theme& t = app.theme();
    c.text_center(panel.cx(), panel.cy() - 14, tr("nenhum jogo ainda", "no games yet"), t.text, Font::Big);
    if (const size_t waiting = app.library.waiting().size()) {
        c.text_center(panel.cx(), panel.cy() + 10, std::to_string(waiting) + tr(" esperam o seu core ou emulador", " wait for their core or emulator"), t.dim);
        c.text_center(panel.cx(), panel.cy() + 20, tr("pegue na loja: ajustes > sistema > loja", "get it in the store: settings > system > store"), t.dim);
    } else c.text_center(panel.cx(), panel.cy() + 10, tr("aponte a pasta dos jogos em ajustes > emulação", "point to your games folder in settings > emulation"), t.dim);
}

namespace {
// GAME_LAUNCH_* in home.gd and library.gd, in canvas pixels.
constexpr float kUp = 14;
constexpr float kWait = 0.07f, kTravel = 0.36f, kSettle = 0.10f;
constexpr float kEnd = kWait + kTravel + kSettle;
float clamp01(float t) { return std::clamp(t, 0.f, 1.f); }
float lerp(float a, float b, float k) { return a + (b - a) * k; }
float cubic_out(float t) { t = 1 - clamp01(t); return 1 - t * t * t; }
float cubic_in(float t) { t = clamp01(t); return t * t * t; }
float quint_out(float t) { t = 1 - clamp01(t); return 1 - t * t * t * t * t; }
float quad_in_out(float t) { t = clamp01(t); return t < 0.5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t); }
float sine_out(float t) { return std::sin(1.5707963f * clamp01(t)); }
float back_out(float t) { t = clamp01(t) - 1; return 1 + t * t * (2.70158f * t + 1.70158f); }
int whole(float v) { return int(std::lround(v)); }
}  // namespace

static bool cannot(App& app, const Game* game) {
    if (game && game->missing().empty()) return false;
    app.mixer.sfx("back");
    app.alert(game ? game->missing() : tr("o jogo não está mais na pasta", "the game is no longer in its folder"));
    return true;
}

static void opening_sound(App& app, const Game& game) {
    const fs::path sound = app.art.sound(SoundPlace::Opening, game);
    if (sound.empty()) app.mixer.sfx("launch");
    else app.mixer.bite(sound == kSilence ? "" : sound.string());
}

void Launching::go(App& app, const Game* game, bool sure) {
    if (cannot(app, game) || (!sure && app.switch_game->asks(app, *game))) return;
    app.library.pause(), app.app_art.pause();
    opening_sound(app, *game);
    app.show(make_loading(app, *game));
}

void Launching::start(App& app, const Game* game, const Rect& from, int radius, const fs::path& art, const Crop& crop) {
    if (still()) return go(app, game);
    if (cannot(app, game) || app.switch_game->asks(app, *game)) return;
    const int cw = app.canvas.w() > 0 ? app.canvas.w() : 640, ch = app.canvas.h() > 0 ? app.canvas.h() : 360;
    const int w = from.w, h = from.h;
    to_ = {cw / 2 - w / 2, whole(float(ch) / 2 - kUp) - h / 2, w, h};
    from_ = from, radius_ = radius, time_ = 0, game_ = *game, under_ = {}, handed_ = false;
    const auto& games = app.library.games();
    int index = -1;
    for (size_t i = 0; i < games.size(); ++i)
        if (games[i].path == game->path) index = int(i);
    const fs::path& worn = game->wears(art);
    picture_ = game_picture(app, index, game->name, w, h, art, crop), fine_ = worn.empty() ? nullptr : app.art.image_now(worn), crop_ = crop;
    app.library.pause(), app.app_art.pause();
    opening_sound(app, *game);
}

Rect Launching::now(float& scale) const {
    const float t = float(time_);
    float travel = 0;
    if (t < kWait) scale = 1 - 0.06f * quad_in_out(t / kWait);
    else if (t < kWait + kTravel) travel = quint_out((t - kWait) / kTravel), scale = lerp(0.94f, 1.f, sine_out((t - kWait) / kTravel));
    else travel = 1, scale = 1;
    const float cx = lerp(float(from_.x) + float(from_.w) / 2, float(to_.x) + float(to_.w) / 2, travel);
    const float cy = lerp(float(from_.y) + float(from_.h) / 2, float(to_.y) + float(to_.h) / 2, travel);
    const int w = std::max(2, whole(float(from_.w) * scale)), h = std::max(2, whole(float(from_.h) * scale));
    return {whole(cx - float(w) / 2), whole(cy - float(h) / 2), w, h};
}

void Launching::update(App& app, double dt) {
    if (time_ < 0) return;
    time_ += dt;
    // Wait until a frame without the animation has been drawn, since the loading screen needs it.
    // There are no frames without a window.
    if (time_ < kEnd || (under_.image.empty() && app.visible && time_ < kEnd + 0.25)) return;
    if (handed_) return;
    handed_ = true;
    app.show(make_loading(app, game_, Handoff{picture_, to_, whole(float(radius_) * float(to_.w) / float(std::max(1, from_.w))), under_, fine_, crop_}));
}

void Launching::draw(App& app, Canvas& c) const {
    if (time_ < 0) return;
    if (handed_ && under_.image.w == c.w() && under_.image.h == c.h()) c.restore(under_);
    else if (time_ >= kEnd && under_.image.empty()) c.put_backdrop(), under_ = c.keep();
    float scale = 1;
    const Rect r = now(scale);
    if (fine_) return c.fine(fine_, picture_, r, whole(float(radius_) * scale), 1, 0, 0, 1, crop_);
    c.picture(picture_.empty() ? game_picture(app, -1, game_.name, r.w, r.h) : picture_, r, whole(float(radius_) * scale), 1, 0, 0);
}

const Image& logo_placeholder() {
    static const Image logo = load_image(asset_path("sprites/logo.png").string());
    return logo;
}

LoadCard::LoadCard(App& app, const Game& game, bool handed, const fs::path& picture) : handed_(handed) {
    const Rect box = logo_box(Canvas{});
    fs::path chosen = app.art.logo(game);
    if (chosen.empty()) chosen = picture;
    Image logo = chosen.empty() ? Image{} : load_image(chosen.string());
    logo_ = logo.empty() ? logo_placeholder() : fit_inside(logo, box.w, box.h);
    // Blue tint for the part that isn't filled yet, like in the Godot version.
    auto cold = [&](Image i) {
        if (app.settings.dark)
            for (Color& p : i.px)
                p = (p & 0xff000000u) | (p >> 16 & 255) << 16 | uint32_t(float(p >> 8 & 255) * 0.84f) << 8 | uint32_t(float(p & 255) * 0.68f);
        return i;
    };
    ghost_ = cold(logo_);
    if (logo.empty()) return;
    // Limit it to the size needed for a 4K window.
    if (logo.w > box.w * 4 || logo.h > box.h * 4) logo = fit_inside(logo, box.w * 4, box.h * 4);
    fine_ghost_ = std::make_shared<const Image>(cold(logo)), fine_logo_ = std::make_shared<const Image>(std::move(logo));
}

Rect LoadCard::logo_box(const Canvas& c) {
    const int w = c.w() > 0 ? c.w() : 640, h = c.h() > 0 ? c.h() : 360;
    return {w / 2 - 90, h / 2 - 63, 180, 98};
}

void LoadCard::update(double dt, float progress, float speed) {
    time_ += float(dt);
    // LOGO_PROGRESS_SMOOTH_SPEED in the Godot version.
    shown_ = progress < shown_ ? progress : shown_ + (progress - shown_) * (1 - std::exp(-speed * float(dt)));
}

// Timing from game_load.gd.
void LoadCard::draw(App& app, Canvas& c, const std::string& status, float out) const {
    const Theme& t = app.theme();
    const Rect box = logo_box(c);
    float alpha = 1 - cubic_in(out / 0.72f), size = 1 + 0.025f * cubic_in(out), logo_alpha = 1, logo_size = 1;
    if (!handed_) {
        alpha *= cubic_out((time_ - 0.04f) / 0.24f), size *= 0.9f + 0.1f * back_out((time_ - 0.035f) / 0.48f);
        logo_alpha = cubic_out((time_ - 0.14f) / 0.24f), logo_size = 0.76f + 0.24f * back_out((time_ - 0.14f) / 0.42f);
    }
    // Each part has its own layer to be scaled. The logo keeps its transparency.
    layer_.resize(c.w(), c.h());
    auto apart = [&](const Rect& r, float by, float seen, auto draw) {
        if (seen <= 0.004f) return;
        layer_.set_clip(r), layer_.fill(r, 0);
        draw();
        c.stretch(layer_.image(), r, by, by, 0, seen);
    };
    const float ghost = 0.22f + 0.06f * std::sin(time_ * 2.24f), filled = float(box.w) * shown_;
    // Drawn directly, a layer would reduce it to canvas resolution.
    if (fine_logo_ && alpha * logo_alpha > 0.004f) {
        const float by = size * logo_size, seen = alpha * logo_alpha;
        const int w = whole(float(logo_.w) * by), h = whole(float(logo_.h) * by);
        const Rect at{box.cx() - w / 2, box.cy() - h / 2, w, h};
        c.fine_clear(fine_ghost_, ghost_, at, seen * ghost);
        const Rect before = c.clip();
        const int left = box.cx() - whole(float(box.w) / 2 * by);
        c.set_clip(intersect(before, {left, at.y, whole(filled * by), at.h}));
        c.fine_clear(fine_logo_, logo_, at, seen);
        c.set_clip(before);
    } else
        apart(box, size * logo_size, alpha * logo_alpha, [&] {
            const int x = box.x + (box.w - logo_.w) / 2, y = box.y + (box.h - logo_.h) / 2;
            layer_.blend(ghost_, x, y, ghost);
            layer_.set_clip({box.x, box.y, whole(filled), box.h});
            layer_.blend(logo_, x, y);
        });
    const Rect line{box.x - 5, box.bottom() + 7, box.w + 10, 21};
    apart(line, size, alpha * cubic_out((time_ - 0.30f) / 0.24f) * (0.91f + 0.09f * std::sin(time_ * 2.8f)), [&] {
        layer_.text_center(line.cx(), line.y + 8, ellipsis(status, line.w, Font::Thin), t.dim, Font::Thin);
    });
    const std::vector<Hint> close{{Act::Back, tr("fechar", "close")}};
    const int w = hints_width(app, close) - 16 - Canvas::text_width(close[0].text) + Canvas::text_width(close[0].text, Font::Thin);
    const Rect foot{c.w() / 2 - w / 2 - 2, c.h() - 42, w + 4, 22};
    // The whole word can be clicked, not only its key.
    const bool under = out <= 0 && app.spots.button(c, foot.grown(6), Act::Back);
    const size_t spots = app.spots.count();
    apart(foot, 1, clamp01((time_ - 0.14f) / 0.24f) * (1 - clamp01(out / 0.72f)), [&] {
        if (under) layer_.fill_round(foot, see_through(t.text, 0.1f), app.look.key());
        const int x = foot.x + 2 + draw_key(app, layer_, Act::Back, foot.x + 2, foot.y + 4) + 5;
        layer_.text(x, foot.y + 8, close[0].text, see_through(t.text, 0.72f), Font::Thin);
    });
    app.spots.drop(spots);
}

}  // namespace catui
