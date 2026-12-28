#include "ui/shelf.hpp"

#include <algorithm>
#include <cmath>

#include "ui/tiles.hpp"

namespace catui {

// Values from home_collection_shelf.gd.
static constexpr float kSpringK = 120, kDamping = 0.86f;
static constexpr float kSpinIdle = 0.9f, kSpinDecay = 3.2f;
static constexpr float kWave = 0.62f, kWaveBack = 0.5f;
static constexpr float kIn = 0.12f, kShake = 0.3f, kPlay = 0.42f;
static constexpr float kTint = 0.34f;
enum Curve { Quint, Cubic, Sine, CubicIn, CubicInOut, SineIn };

static float curve(int how, float t) {
    t = std::clamp(t, 0.f, 1.f);
    switch (how) {
        case Quint: return 1 - std::pow(1 - t, 5.f);
        case Cubic: return 1 - std::pow(1 - t, 3.f);
        case Sine: return std::sin(t * 1.5707963f);
        case CubicIn: return t * t * t;
        case SineIn: return 1 - std::cos(t * 1.5707963f);
        default: return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2;
    }
}
static float lerp(float a, float b, float t) { return a + (b - a) * t; }
static int round_of(float v) { return int(std::lround(v)); }
static Rect centred(float cx, float cy, float w, float h) {
    const int iw = std::max(1, round_of(w)), ih = std::max(1, round_of(h));
    return {round_of(cx - float(iw) / 2), round_of(cy - float(ih) / 2), iw, ih};
}

void Sleeves::fresh(App& app) {
    if (arrived_ != app.art.arrived() || look_ != app.look.version) clear(), arrived_ = app.art.arrived(), look_ = app.look.version;
}

Sleeves::Sleeve& Sleeves::make(App& app, const std::string& key, int game, const fs::path& art, int edge) {
    Sleeve s;
    if (game >= 0) {
        const Game& g = app.library.games()[size_t(game)];
        const fs::path worn = app.art.worn(ArtPlace::Library, g.path);
        s.small = game_picture(app, game, g.name, edge, edge, worn), s.art = g.wears(worn);
    } else if (!art.empty()) s.small = game_picture(app, -1, "", edge, edge, art), s.art = art;
    else {
        Canvas one;
        one.resize(edge, edge), one.clear(0xff000000u | rgb(0x1c1e26));
        for (int k = edge * 44 / 100; k > edge / 8; k -= 3) one.circle(edge / 2, edge / 2, k, rgb(0x262833)), one.circle(edge / 2, edge / 2, k - 1, rgb(0x1c1e26));
        s.small = one.image(), s.empty = true;
    }
    s.dark = s.small;
    for (Color& p : s.dark.px) p = (mix(p | 0xff000000u, brand::black, kTint) & 0xffffffu) | (p & 0xff000000u);
    const int deep = std::max(1, edge * 30 / 100);
    s.mirror = Image(edge, deep);
    for (int y = 0; y < deep; ++y) {
        const uint32_t a = uint32_t(70 * (deep - y) / deep);
        for (int x = 0; x < edge; ++x) s.mirror.at(x, y) = (s.small.at(x, edge - 1 - y) & 0xffffff) | a << 24;
    }
    return kept_[key] = std::move(s);
}

static int index_of(App& app, const fs::path& path) {
    const auto& games = app.library.games();
    for (size_t i = 0; i < games.size(); ++i)
        if (games[i].path == path) return int(i);
    return -1;
}

const Sleeves::Sleeve& Sleeves::disc(App& app, const Disc& d, int edge) {
    fresh(app);
    const std::string key = (d.cover.empty() ? "g" + (d.games.empty() ? std::string() : d.games[0].string()) : "c" + d.cover.string()) + "|" + std::to_string(edge);
    auto it = kept_.find(key);
    Sleeve& s = it != kept_.end() ? it->second
                : !d.cover.empty() ? make(app, key, -1, d.cover, edge)
                                    : make(app, key, d.games.empty() ? -1 : index_of(app, d.games[0]), {}, edge);
    if (!s.fine && !s.art.empty()) s.fine = app.art.image(s.art);
    return s;
}

const Sleeves::Sleeve& Sleeves::game(App& app, int game, int edge) {
    fresh(app);
    const std::string key = "#" + std::to_string(game) + "|" + std::to_string(edge);
    auto it = kept_.find(key);
    Sleeve& s = it != kept_.end() ? it->second : make(app, key, game, {}, edge);
    if (!s.fine && !s.art.empty()) s.fine = app.art.image(s.art);
    return s;
}

const Image& Sleeves::record(App& app, const Disc& d, int r) {
    fresh(app);
    const std::string key = std::to_string(d.vinyl) + "|" + std::to_string(r) + "|" + d.cover.string() + "|" + (d.games.empty() ? "" : d.games[0].string());
    if (auto it = records_.find(key); it != records_.end()) return it->second;
    const Vinyl& v = kVinyls[size_t(std::clamp(d.vinyl, 0, kVinylCount - 1))];
    const Color base = rgb(v.record), white = brand::cream, black = brand::black;
    const bool light = std::string_view(v.id) == "white" || std::string_view(v.id) == "clear";
    Canvas one;
    one.resize(2 * r + 1, 2 * r + 1), one.clear(0);
    one.circle(r, r, r, mix(base, white, 0.3f));
    one.circle(r, r, r - 1, mix(base, black, 0.1f));
    for (int k = r - 3; k > r * 40 / 100; k -= 3)
        one.circle(r, r, k, mix(base, light ? black : white, k % 2 ? 0.05f : 0.09f)), one.circle(r, r, k - 1, mix(base, black, 0.1f));
    const int l = std::max(4, r * 34 / 100);
    one.circle(r, r, l + 1, light ? rgb(0x1e1f24) : white);
    const Sleeve& s = disc(app, d, std::max(8, r));
    one.picture(cover_fit(s.small, 2 * l, 2 * l), {r - l, r - l, 2 * l, 2 * l}, l, 1, 0, 0);
    one.circle(r, r, 1, black);
    Image out = one.image();
    if (std::string_view(v.id) == "clear")
        for (int y = 0; y < out.h; ++y)
            for (int x = 0; x < out.w; ++x)
                if ((x - r) * (x - r) + (y - r) * (y - r) > (l + 1) * (l + 1) && out.at(x, y) >> 24) out.at(x, y) = (out.at(x, y) & 0xffffff) | 0xb0u << 24;
    return records_[key] = std::move(out);
}

const Image& Sleeves::record_mirror(App& app, const Disc& d, int r) {
    const std::string key = "m" + std::to_string(d.vinyl) + "|" + std::to_string(r) + "|" + d.cover.string() + "|" + (d.games.empty() ? "" : d.games[0].string());
    if (auto it = records_.find(key); it != records_.end()) return it->second;
    const Image whole = record(app, d, r);  // Copy it, since adding to the map may move it.
    const int deep = std::max(1, whole.h * 30 / 100);
    Image out(whole.w, deep);
    for (int y = 0; y < deep; ++y)
        for (int x = 0; x < whole.w; ++x) {
            const Color p = whole.at(x, whole.h - 1 - y);
            out.at(x, y) = (p & 0xffffff) | ((p >> 24) * uint32_t(60 * (deep - y) / deep) / 255) << 24;
        }
    return records_[key] = std::move(out);
}

Color vinyl_frame(App& app, int vinyl, bool second) {
    const Vinyl& v = kVinyls[size_t(std::clamp(vinyl, 0, kVinylCount - 1))];
    if (vinyl <= 0) return second ? app.look.accent_to : app.look.accent;
    return rgb(second ? v.frame_b : v.frame_a);
}

static void fill_seen(Canvas& c, const Rect& r, Color color, int radius, float alpha) {
    const Image one(1, 1, color | 0xff000000u);
    c.picture(one, r, radius, 1, 0, 0, alpha);
}

static int sleeve_radius(App& app, const Rect& r) { return std::min(app.look.tile(), std::max(1, r.w * 3 / 100)); }

void draw_sleeve(App& app, Canvas& c, const Sleeves::Sleeve& s, int vinyl, const Rect& r, float alpha, float tint, bool fine) {
    if (alpha <= 0.01f || r.w < 4) return;
    const int radius = sleeve_radius(app, r);
    fill_seen(c, r, vinyl_frame(app, vinyl, false), radius, alpha);
    fill_seen(c, r.grown(-1), vinyl_frame(app, vinyl, true), std::max(0, radius - 1), alpha);
    const Rect in = r.grown(-2);
    if (fine && tint < 0.02f) c.fine(s.fine, s.small, in, std::max(0, radius - 2), 1, 0, 0, alpha);
    else c.picture(s.small, in, std::max(0, radius - 2), 1, 0, 0, alpha);
    if (tint > 0.01f) c.picture(s.dark, in, std::max(0, radius - 2), 1, 0, 0, alpha * std::min(1.f, tint / kTint));
}

void draw_new_sleeve(App& app, Canvas& c, const Rect& r, float alpha) {
    if (alpha <= 0.01f || r.w < 6) return;
    const Theme& t = app.theme();
    const Color line = mix(t.text, t.panel, 0.45f);
    fill_seen(c, r, mix(t.panel, t.back, 0.3f), sleeve_radius(app, r), alpha * 0.85f);
    for (int x = r.x + 3; x < r.right() - 3; x += 6)
        fill_seen(c, {x, r.y, std::min(3, r.right() - 3 - x), 1}, line, 0, alpha), fill_seen(c, {x, r.bottom() - 1, std::min(3, r.right() - 3 - x), 1}, line, 0, alpha);
    for (int y = r.y + 3; y < r.bottom() - 3; y += 6)
        fill_seen(c, {r.x, y, 1, std::min(3, r.bottom() - 3 - y)}, line, 0, alpha), fill_seen(c, {r.right() - 1, y, 1, std::min(3, r.bottom() - 3 - y)}, line, 0, alpha);
    const int arm = std::max(4, r.w / 7);
    fill_seen(c, {r.cx() - arm, r.cy() - 1, 2 * arm + 1, 3}, line, 1, alpha), fill_seen(c, {r.cx() - 1, r.cy() - arm, 3, 2 * arm + 1}, line, 1, alpha);
}

void draw_turning(Canvas& c, const Image& record, int cx, int cy, float spin, float alpha) {
    const int r = record.w / 2;
    c.blend(record, cx - r, cy - r, alpha);
    if (alpha < 0.5f) return;
    const Color light = see_through(brand::cream, 1);
    for (int side = 0; side < 2; ++side)
        for (int k = r * 46 / 100; k < r - 2; k += 2)
            for (int i = -2; i <= 2; ++i) {
                const float a = spin + float(side) * 3.14159f + float(i) * 0.07f;
                const Rect at{cx + round_of(std::cos(a) * float(k)), cy + round_of(std::sin(a) * float(k)), 1, 1};
                fill_seen(c, at, light, 0, alpha * (0.42f - 0.12f * float(std::abs(i))));
            }
    const int l = std::max(4, r * 34 / 100);
    fill_seen(c, {cx + round_of(std::cos(spin * 0.5f) * float(l) * 0.55f) - 1, cy + round_of(std::sin(spin * 0.5f) * float(l) * 0.55f) - 1, 2, 2}, brand::cream, 0, alpha * 0.9f);
}

void Shelf::Spring::step(float to, float dt) {
    const float damping = 2 * std::sqrt(kSpringK) * kDamping;
    speed += (kSpringK * (to - at) - damping * speed) * dt;
    at += speed * dt;
}

void Shelf::Tween::go(float target, float seconds, float after, int how) {
    from = now(), to = target, time = 0, length = seconds, delay = after, curve = how;
}
float Shelf::Tween::now() const { return lerp(from, to, catui::curve(curve, (time - delay) / length)); }

void Shelf::open(App& app, const Collection& collection, Play play, Edit edit, int disc, bool back) {
    collection_ = collection, play_ = std::move(play), edit_ = std::move(edit);
    games_.clear();
    for (const Disc& d : collection_.discs) {
        std::vector<int> found;
        for (const fs::path& p : d.games)
            if (const int g = index_of(app, p); g >= 0) found.push_back(g);
        games_.push_back(std::move(found));
    }
    disc_ = std::clamp(disc, 0, discs()), hero_ = -1, game_ = 0, album_ = false, playing_ = -1;
    disc_row_ = {float(disc_), 0}, game_row_ = {};
    album_t_ = vinyl_t_ = games_t_ = {};
    spin_ = 0, spin_speed_ = 0, punch_ = 0, punch_since_ = shine_since_ = logo_since_ = label_since_ = 9, time_ = 0, label_was_ = -1;
    logos_.clear();
    open_ = true, aside_ = false;
    if (back) out_ = 1, time_ = 1;
    for (const Disc& d : collection_.discs)
        if (!d.cover.empty()) app.art.ahead(d.cover);
    app.mixer.sfx("open");
}

std::vector<Hint> Shelf::hints() const {
    if (album_) {
        std::vector<Hint> h;
        if (!games().empty()) h.push_back({Act::Ok, tr("jogar", "play")});
        h.push_back({Act::Edit, tr("editar", "edit")}), h.push_back({Act::Back, tr("voltar", "back")});
        return h;
    }
    if (disc_ >= discs()) return {{Act::Ok, tr("criar", "create")}, {Act::Back, tr("fechar", "close")}};
    return {{Act::Ok, tr("abrir", "open")}, {Act::Edit, tr("editar", "edit")}, {Act::Back, tr("fechar", "close")}};
}

void Shelf::punch(float strength) { punch_ = strength, punch_since_ = 0; }

void Shelf::step(App& app, int way) {
    if (!album_) {
        const int to = std::clamp(disc_ + way, 0, discs());
        if (to == disc_) return void(disc_row_.speed += 2.2f * float(way));
        label_was_ = disc_, disc_ = to;
    } else {
        const int n = int(games().size()), to = std::clamp(game_ + way, 0, std::max(0, n - 1));
        if (to == game_) return void(game_row_.speed += 2.2f * float(way)), void(spin_speed_ = -3.f * float(way));
        game_ = to, spin_speed_ = 9.f * float(way), logo_since_ = 0;
    }
    app.mixer.sfx("nav");
    punch(1), shine_since_ = 0, label_since_ = 0;
}

void Shelf::open_album(App& app) {
    album_ = true, hero_ = disc_, game_ = 0, logo_since_ = 0;
    game_row_ = {-0.6f, 0};
    spin_speed_ = 0;
    album_t_.go(1, 0.62f, 0, Quint), vinyl_t_.go(1, 0.7f, 0.18f, Quint), games_t_.go(1, 0.9f, 0.24f, Sine);
    logos_.clear();
    for (int g : games()) {
        const Game& game = app.library.games()[size_t(g)];
        if (const fs::path art = game.wears(app.art.worn(ArtPlace::Library, game.path)); !art.empty()) app.art.ahead(art);
        if (const fs::path logo = app.art.logo(game); !logo.empty()) app.art.ahead(logo);
    }
    app.mixer.sfx("open");
}

void Shelf::close_album(App& app) {
    album_ = false;
    games_t_.go(0, 0.3f, 0, SineIn), vinyl_t_.go(0, 0.32f, 0, CubicInOut), album_t_.go(0, 0.55f, 0.14f, Quint);
    shine_since_ = 0, label_since_ = -0.2f, label_was_ = -1;
    app.mixer.sfx("back");
}

void Shelf::activate(App& app) {
    if (!album_) {
        // An empty record has nothing to show, so go straight to the editor.
        if (disc_ >= discs() || games_[size_t(disc_)].empty())
            return app.mixer.sfx("open"), edit_(disc_ >= discs() ? -1 : disc_);
        return open_album(app);
    }
    if (games().empty()) return app.mixer.sfx("back");
    if (const std::string why = app.library.games()[size_t(games()[size_t(game_)])].missing(); !why.empty())
        return app.mixer.sfx("back"), app.alert(why);
    playing_ = 0, punch(1.6f), spin_speed_ = 14;
    vinyl_t_.go(0, kIn, 0, CubicIn);
    app.mixer.sfx("launch");
}

void Shelf::act(App& app, Act a) {
    if (!open_ || aside_ || playing_ >= 0) return;
    switch (a) {
        case Act::Back:
        case Act::Menu:
            if (album_) return close_album(app);
            open_ = false;
            return app.mixer.sfx("back");
        case Act::Left:
        case Act::PrevPage: return step(app, -1);
        case Act::Right:
        case Act::NextPage: return step(app, 1);
        case Act::Ok: return activate(app);
        case Act::Edit:
            if (!album_ && disc_ >= discs()) return app.mixer.sfx("open"), edit_(-1);
            app.mixer.sfx("open");
            return edit_(album_ ? hero_ : disc_);
        default: return;
    }
}

void Shelf::update(App&, double seconds) {
    const float dt = std::min(float(seconds), 1.f / 20);
    out_ = std::clamp(out_ + dt / (open_ ? kWave : -kWaveBack), 0.f, 1.f);
    if (!is_seen()) return;
    time_ += dt, punch_since_ += dt, shine_since_ += dt, logo_since_ += dt, label_since_ += dt;
    punch_ = punch_since_ < 0.5f ? punch_ : 0;
    disc_row_.step(float(disc_), dt), game_row_.step(float(game_), dt);
    album_t_.step(dt), vinyl_t_.step(dt), games_t_.step(dt);
    spin_speed_ = lerp(spin_speed_, album_ ? kSpinIdle : 0, 1 - std::exp(-kSpinDecay * dt));
    spin_ = std::fmod(spin_ + spin_speed_ * dt, 6.2831853f);
    if (playing_ >= 0) {
        const float was = playing_;
        playing_ += dt;
        if (was < kPlay && playing_ >= kPlay) dismiss(), play_(games()[size_t(game_)], cover_);
    }
    if (hero_ >= 0 && !album_ && album_t_.now() <= 0.001f && album_t_.time > album_t_.delay + album_t_.length) hero_ = -1;
}

void Shelf::draw(App& app, Canvas& c, const Rect& panel, int hints_right, int hints_bottom) {
    if (!is_seen()) return;
    const Theme& t = app.theme();
    const bool dark = app.settings.dark;
    const int radius = app.look.panel();
    const Rect inside = panel.grown(-2);
    // Blur the background and darken it from the center outwards. Closing plays the same animation
    // in reverse.
    const float wave = open_ ? curve(Sine, out_) : curve(CubicInOut, out_);
    const Rect was_clip = c.clip();
    c.set_clip(intersect(was_clip, inside));
    c.frost(inside, radius, wave);
    const Color shade = dark ? brand::black : brand::cream;
    const float reach = 0.2f + 1.2f * wave;
    c.glow(shade, inside.cx(), inside.cy(), round_of(float(inside.w) * reach / 2), round_of(float(inside.h) * reach / 2), (dark ? 0.6f : 0.5f) * std::min(1.f, wave * 1.5f));
    c.dim(shade, (dark ? 0.66f : 0.55f) * wave * wave, inside, radius);
    c.set_clip(was_clip);
    if (aside_) return;
    if (open_) app.spots.over(c, panel), app.spots.wheel(c, panel, Act::Left, Act::Right);
    if (open_) draw_hints(app, c, hints(), hints_right, hints_bottom);
    const float seen = open_ ? std::clamp((time_ - 0.1f) / 0.22f, 0.f, 1.f) : std::clamp(out_ * 2 - 1, 0.f, 1.f);
    if (seen <= 0) return;
    const Rect was = c.clip();
    c.set_clip(intersect(was, inside));
    const Rect stage = panel.grown(-8);
    const float W = float(stage.w), H = float(stage.h), sx = float(stage.x), sy = float(stage.y);
    const float album = std::clamp(album_t_.now(), 0.f, 1.f), vinyl_out = std::clamp(vinyl_t_.now(), 0.f, 1.f), games_in = std::clamp(games_t_.now(), 0.f, 1.f);
    const float bob = std::sin(time_ * 2.1f) * H * 0.006f;
    const float intro = std::clamp(curve(Sine, (time_ - 0.08f) / 0.75f), 0.f, 1.f);
    const float punch = punch_ * (1 - curve(Sine, punch_since_ / 0.5f));
    const float kick = punch_since_ < 0.45f ? 1 - ease_back(punch_since_ / 0.45f, app.look.bounce) : 0;
    auto stretch_of = [](float speed) { return std::min(std::fabs(speed) * 0.012f, 0.07f); };
    auto edge_fade = [&](float x, float cw) {
        const float outside = std::max(x + cw / 2 - W, -(x - cw / 2));
        return 1 - std::clamp((outside + cw * 0.15f) / (cw * 0.55f), 0.f, 1.f);
    };
    const float disc_edge = std::min(H * 0.48f, W * 0.25f), game_edge = std::min(H * 0.42f, W * 0.2f), margin = H * 0.07f;
    const float sleeve = std::min({H * 0.58f, W * 0.3f, (W * 0.5f - game_edge * 0.5f - W * 0.035f - margin) / 1.47f});
    const int made = round_of(std::max(disc_edge, sleeve)) - 4;
    const int lit = hero_ >= 0 ? hero_ : disc_;
    c.glow(lit < discs() ? vinyl_frame(app, collection_.discs[size_t(lit)].vinyl, false) : t.dim, stage.cx(), round_of(sy + H * 0.45f), stage.w / 2,
           stage.h * 2 / 3, (dark ? 0.32f : 0.22f) * seen);

    struct Card {
        int index;
        bool game;
        Rect r;
        float alpha, tint, depth;
    };
    std::vector<Card> cards;
    Card hero{-1, false, {}, 0, 0, 0};
    const float dstretch = stretch_of(disc_row_.speed);
    for (int i = 0; i <= discs(); ++i) {
        const float o = float(i) - disc_row_.at, a = std::fabs(o), side = o < 0 ? -1.f : 1.f;
        float x = W * 0.5f + side * (std::min(a, 1.f) * disc_edge * 1.04f + std::max(a - 1, 0.f) * disc_edge * 0.88f);
        float y = H * 0.43f + std::min(a, 1.f) * disc_edge * 0.05f;
        float scale = 1 - std::min(a, 1.f) * 0.16f - std::clamp(a - 1, 0.f, 2.f) * 0.08f;
        float alpha = edge_fade(x, disc_edge * scale), focus = 1 - std::clamp(a, 0.f, 1.f);
        if (i == disc_) scale *= 1 + punch * 0.06f, y += bob;
        const float rise = std::clamp(intro * 1.7f - a * 0.2f, 0.f, 1.f);
        y += (1 - curve(Cubic, rise)) * disc_edge * 0.5f;
        scale *= lerp(0.7f, 1.f, ease_back(rise, app.look.bounce));
        alpha *= std::clamp(rise * 1.6f, 0.f, 1.f);
        float tint = (1 - focus) * kTint, sw = 1 + dstretch, sh = 1 - dstretch * 0.6f;
        if (i == hero_) {
            x = lerp(x, margin + sleeve * 0.5f, album), y = lerp(y, H * 0.5f, album);
            scale = lerp(scale, sleeve / disc_edge, album), tint = lerp(tint, 0, album);
            sw = lerp(sw, 1, album), sh = lerp(sh, 1, album);
            hero = {i, false, centred(sx + x, sy + y, disc_edge * scale * sw, disc_edge * scale * sh), alpha * seen, tint, 0};
            continue;
        }
        y += curve(CubicIn, album) * H * 0.5f, alpha *= 1 - album;
        cards.push_back({i, false, centred(sx + x, sy + y, disc_edge * scale * sw, disc_edge * scale * sh), alpha * seen, tint, a});
    }
    const Disc* open_disc = hero_ >= 0 ? &collection_.discs[size_t(hero_)] : nullptr;
    // Draw games behind the record as they reach its edge.
    const float r_now = hero.r.w * 0.94f / 2, vinyl_x = float(hero.r.cx()) + vinyl_out * float(hero.r.w) * 0.5f;
    const float vinyl_right = vinyl_x + r_now - sx;
    if (open_disc && games_in > 0.001f) {
        const float gstretch = stretch_of(game_row_.speed);
        const std::vector<int>& list = games_[size_t(hero_)];
        for (int i = 0; i < int(list.size()); ++i) {
            const float o = float(i) - game_row_.at, a = std::fabs(o), side = o < 0 ? -1.f : 1.f;
            float x = W * 0.5f + side * (std::min(a, 1.f) * game_edge * 1.08f + std::max(a - 1, 0.f) * game_edge * 0.92f);
            float scale = 1 - std::min(a, 1.f) * 0.16f - std::clamp(a - 1, 0.f, 2.f) * 0.08f;
            float alpha = edge_fade(x, game_edge * scale);
            if (o < 0) {
                const float lo = vinyl_right - game_edge * 0.5f, hi = vinyl_right + game_edge * 0.7f, k = std::clamp((x - lo) / (hi - lo), 0.f, 1.f);
                alpha *= k * k * (3 - 2 * k);
            }
            float y = H * 0.5f + std::min(a, 1.f) * game_edge * 0.05f;
            const float focus = 1 - std::clamp(a * 1.3f, 0.f, 1.f);
            if (i == game_) scale *= 1 + punch * 0.06f, y += bob;
            const float in = std::clamp(games_in * 1.7f - std::max(o, 0.f) * 0.22f, 0.f, 1.f);
            x += (1 - curve(Cubic, in)) * game_edge * 1.8f;
            scale *= lerp(0.75f, 1.f, ease_back(in, app.look.bounce));
            alpha *= std::clamp(in * 1.4f, 0.f, 1.f);
            cards.push_back({i, true, centred(sx + x, sy + y, game_edge * scale * (1 + gstretch), game_edge * scale * (1 - gstretch * 0.6f)), alpha * seen,
                             (1 - focus) * kTint * 0.5f, a});
        }
    }
    // Back to front.
    std::sort(cards.begin(), cards.end(), [](const Card& a, const Card& b) { return a.game != b.game ? !a.game : a.depth > b.depth; });

    float shake = 0;
    if (playing_ >= kIn && playing_ < kShake) shake = std::sin((playing_ - kIn) * 70) * 4 * (1 - (playing_ - kIn) / (kShake - kIn));
    const int game_made = round_of(game_edge) - 4;
    auto sleeve_of = [&](const Card& k) -> const Sleeves::Sleeve& {
        return k.game ? sleeves_.game(app, games_[size_t(hero_)][size_t(k.index)], game_made) : sleeves_.disc(app, collection_.discs[size_t(k.index)], made);
    };
    auto vinyl_of = [&](const Card& k) { return k.game ? open_disc->vinyl : k.index < discs() ? collection_.discs[size_t(k.index)].vinyl : 0; };
    const int gap = std::max(2, round_of(disc_edge * 0.03f));
    for (const Card& k : cards)
        if (k.game || k.index < discs()) {
            const Image& m = sleeve_of(k).mirror;
            c.blend(m, {k.r.x, k.r.bottom() + gap, k.r.w, std::max(1, k.r.h * 30 / 100)}, k.alpha);
        }
    if (hero.index >= 0) c.blend(sleeve_of(hero).mirror, {hero.r.x + round_of(shake), hero.r.bottom() + gap, hero.r.w, std::max(1, hero.r.h * 30 / 100)}, hero.alpha);
    const int record_r = std::max(6, round_of(r_now));
    if (open_disc && vinyl_out > 0.01f)
        c.blend(sleeves_.record_mirror(app, *open_disc, record_r), round_of(vinyl_x) - record_r, hero.r.bottom() + gap, std::clamp(vinyl_out * 3, 0.f, 1.f) * hero.alpha);
    Rect focus_rect{};
    for (const Card& k : cards) {
        const bool focused = k.game ? k.index == game_ : k.index == disc_ && !album_;
        if (!k.game && k.index >= discs()) draw_new_sleeve(app, c, k.r, k.alpha * (1 - k.tint));
        else draw_sleeve(app, c, sleeve_of(k), vinyl_of(k), k.r, k.alpha, k.tint, focused);
        if (focused && k.alpha > 0.5f) focus_rect = k.r;
        if (k.game && k.index == game_) cover_ = k.r;
        if (open_ && k.alpha > 0.3f && k.game == album_) {
            const int way = k.index - (album_ ? game_ : disc_);
            app.spots.pick_pressed(c, k.r, k.index, album_ ? game_ : disc_, [this, way](App& app) { step(app, way); });
            app.spots.right([this, way](App& app) {
                if (way) step(app, way);
                Spots::press(app, Act::Edit);
            });
        }
    }
    if (open_disc && hero.index >= 0) {
        if (vinyl_out > 0.01f) draw_turning(c, sleeves_.record(app, *open_disc, record_r), round_of(vinyl_x), hero.r.cy(), spin_, std::clamp(vinyl_out * 3, 0.f, 1.f) * hero.alpha);
        draw_sleeve(app, c, sleeve_of(hero), open_disc->vinyl, hero.r.moved(round_of(shake), 0), hero.alpha, 0, true);
    }
    if (focus_rect.w > 0 && playing_ < 0) {
        draw_focus(app, c, focus_rect, sleeve_radius(app, focus_rect), seen);
        if (shine_since_ < 0.55f) {
            const float p = lerp(-0.25f, 1.6f, curve(CubicInOut, shine_since_ / 0.55f));
            const Rect& f = focus_rect;
            const int band = std::max(2, f.w / 6), along = round_of(p * float(f.w + f.h));
            for (int y = 2; y < f.h - 2; ++y) {
                const int x0 = std::max(f.x + 2, f.x + along - y), x1 = std::min(f.right() - 2, f.x + along - y + band);
                if (x1 > x0) fill_seen(c, {x0, f.y + y, x1 - x0, 1}, brand::cream, 0, 0.18f * seen);
            }
        }
    }

    const float anchor = sx + W * 0.5f;
    const float bottom = lerp(H * 0.43f + disc_edge * 0.5f, H * 0.5f + game_edge * 0.5f, album);
    const float pointer_y = sy + bottom + std::max(H * 0.08f, disc_edge * 0.3f + 4) + std::sin(time_ * 3.4f) * H * 0.008f - kick * H * 0.03f;
    const bool empty_album = album_ && games().empty();
    const Color ink = dark ? brand::cream : brand::ink;
    if (!empty_album && !(album_ && playing_ >= 0)) {
        const int size = round_of(5 * (1 + kick * 0.22f)), ax = round_of(anchor), ay = round_of(pointer_y);
        for (int i = 0; i < size; ++i) fill_seen(c, {ax - i, ay + i, 2 * i + 1, 1}, ink, 0, intro * seen);
    }
    if (album < 0.5f) {
        const float k = (1 - album * 2) * seen;
        const int ty = round_of(pointer_y) + 10;
        // Draw it on a layer, since text can't be drawn with an alpha value.
        auto label = [&](int disc, float alpha, float size, float down) {
            if (alpha <= 0.01f) return;
            std::string title, under;
            if (disc >= discs()) title = tr("novo disco", "new disc"), under = tr("capa, cor do vinil e jogos", "a cover, a vinyl colour and games");
            else {
                const Disc& d = collection_.discs[size_t(disc)];
                const size_t n = games_[size_t(disc)].size();
                title = d.title.empty() ? tr("disco", "disc") : d.title;
                under = n == 1 ? tr("1 jogo", "1 game") : std::to_string(n) + tr(" jogos", " games");
            }
            const int w = std::min(stage.w - 20, std::max(Canvas::text_width(title, Font::Big), Canvas::text_width(under)) + 8);
            const Rect room{round_of(anchor) - w / 2 - 4, ty - 4, w + 8, 28};
            labels_.layer_of(c, room);
            labels_.text_center(round_of(anchor), ty, ellipsis(title, stage.w - 20, Font::Big), ink, Font::Big);
            labels_.text_center(round_of(anchor), ty + 14, ellipsis(under, stage.w - 20), mix(ink, dark ? brand::black : brand::cream, 0.4f));
            c.stretch(labels_, room, size, size, down, alpha);
        };
        if (label_was_ >= 0 && label_was_ != disc_ && label_since_ < 0.16f) {
            const float t = curve(Cubic, label_since_ / 0.16f);
            label(label_was_, (1 - t) * k, lerp(1.f, 0.94f, t), -3 * t);
        }
        const float since = std::min(label_since_ - (label_was_ >= 0 && label_was_ != disc_ ? 0.06f : 0.f), (intro - 0.35f) / 0.65f * 0.4f);
        if (since > 0)
            label(disc_, std::clamp(since / 0.18f, 0.f, 1.f) * k, lerp(0.92f, 1.f, ease_back(since / 0.3f, app.look.bounce)), (1 - curve(Cubic, since / 0.3f)) * 4);
    }
    if (open_disc && !games().empty() && album > 0.5f) {
        const int g = games()[size_t(game_)];
        Logo& logo = logos_[g];
        if (logo.path.empty()) logo.path = app.art.logo(app.library.games()[size_t(g)]);
        const float top = H * 0.5f - game_edge * 0.5f;
        const int lw = round_of(std::min(W * 0.4f, game_edge * 2.2f)), lh = std::max(8, round_of(top * 0.78f));
        if (!logo.image && !logo.path.empty())
            if ((logo.image = app.art.image(logo.path))) logo.small = fit_inside(*logo.image, lw, lh);
        const float come = std::clamp(logo_since_ / 0.18f, 0.f, 1.f) * std::clamp(album * 2 - 1, 0.f, 1.f) * seen;
        const float grow = lerp(0.86f, 1.f, ease_back(logo_since_ / 0.4f, app.look.bounce));
        const float cy = sy + top * 0.1f + float(lh) / 2;
        if (!logo.small.empty()) {
            const Rect at = centred(anchor, cy, float(logo.small.w) * grow, float(logo.small.h) * grow);
            c.fine_clear(logo.image, logo.small, at, come);
        } else if (come > 0.5f) {
            const std::string& name = app.library.games()[size_t(g)].name;
            if (Canvas::text_width(name, Font::Big) <= stage.w - 16) c.text_center(round_of(anchor), round_of(cy) - 5, name, ink, Font::Big);
            else c.text_center(round_of(anchor), round_of(cy) - 2, ellipsis(name, stage.w - 16), ink);
        }
    }
    if (empty_album && album > 0.5f)
        c.text_center(round_of(anchor), round_of(sy + H * 0.5f) - 2, tr("disco vazio: edite para pôr jogos", "an empty disc: edit it to put games in"), t.dim);
    c.set_clip(was);
}

}  // namespace catui
