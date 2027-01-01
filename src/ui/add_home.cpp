#include "ui/add_home.hpp"

#include <algorithm>
#include <cmath>

#include "library/art.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
static constexpr Turn row_in(int i) { return {0.03f + 0.025f * float(std::clamp(i, 0, 12)), 0.24f, 0.95f, 3}; }

// Icons are defined as shapes in -1..1 coordinates, so they stay sharp at any size.
namespace {
bool box(float x, float y, float cx, float cy, float w, float h) { return std::fabs(x - cx) <= w && std::fabs(y - cy) <= h; }
bool disc(float x, float y, float cx, float cy, float rx, float ry) { return (x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry) <= 1; }
bool cards(float x, float y) {
    const bool front = box(x, y, -0.14f, 0.14f, 0.5f, 0.4f), back = box(x, y, 0.16f, -0.16f, 0.5f, 0.4f) && !box(x, y, 0.16f, -0.16f, 0.36f, 0.26f);
    return front || (back && !box(x, y, -0.14f, 0.14f, 0.62f, 0.52f));
}
bool folder(float x, float y) { return (box(x, y, -0.4f, -0.44f, 0.3f, 0.12f) || box(x, y, 0, 0.08f, 0.7f, 0.46f)) && !box(x, y, 0, -0.2f, 0.7f, 0.035f); }
bool picture(float x, float y) {
    if (!box(x, y, 0, 0, 0.72f, 0.56f)) return false;
    if (!box(x, y, 0, 0, 0.56f, 0.4f)) return true;
    return disc(x, y, 0.28f, -0.16f, 0.13f, 0.13f) || y >= 0.4f - (0.46f - std::fabs(x + 0.14f)) * 1.3f;
}
bool media(float x, float y) {
    if (x >= 0.02f && y >= 0.02f) {
        const float px = (x - 0.02f) / 0.98f * 2 - 1, py = (y - 0.02f) / 0.98f * 2 - 1;
        return disc(px, py, 0, 0, 0.92f, 0.92f) && !(px >= -0.3f && px <= 0.45f && std::fabs(py) <= (0.45f - px) * 0.62f);
    }
    return picture(x, y) && !disc(x, y, 0.51f, 0.51f, 0.62f, 0.62f);
}
bool trophy(float x, float y) {
    const float ax = std::fabs(x);
    const bool bowl = y >= -0.62f && y <= 0.1f && disc(x, y, 0, -0.62f, 0.44f, 0.72f);
    const bool ears = disc(ax, y, 0.46f, -0.36f, 0.24f, 0.2f) && !disc(ax, y, 0.46f, -0.36f, 0.12f, 0.09f);
    return bowl || ears || box(x, y, 0, 0.26f, 0.08f, 0.16f) || box(x, y, 0, 0.44f, 0.22f, 0.05f) || box(x, y, 0, 0.58f, 0.36f, 0.09f);
}

bool slot(float x, float y) {
    const bool body = box(x, y, -0.14f, 0.18f, 0.62f, 0.56f), dome = disc(x, y, -0.14f, -0.38f, 0.5f, 0.32f) && y <= -0.36f;
    const bool foot = box(x, y, -0.14f, 0.82f, 0.72f, 0.1f);
    bool window = false;
    for (const float cx : {-0.52f, -0.14f, 0.24f}) window |= box(x, y, cx, 0.12f, 0.13f, 0.26f);
    const bool lever = box(x, y, 0.7f, 0.02f, 0.07f, 0.34f) || box(x, y, 0.56f, 0.3f, 0.1f, 0.07f) || disc(x, y, 0.7f, -0.48f, 0.2f, 0.2f);
    return (body || dome || foot || lever) && !window;
}

bool letter(float x, float y) {
    return box(x, y, 0, -0.52f, 0.62f, 0.13f) || box(x, y, -0.53f, -0.34f, 0.09f, 0.16f) || box(x, y, 0.53f, -0.34f, 0.09f, 0.16f) || box(x, y, 0, 0.06f, 0.14f, 0.5f) ||
           box(x, y, 0, 0.6f, 0.32f, 0.1f);
}

bool divider(float x, float y) {
    return box(x, y, 0, 0, 0.8f, 0.07f) || box(x, y, -0.34f, -0.45f, 0.26f, 0.2f) || box(x, y, 0.34f, -0.45f, 0.26f, 0.2f) || box(x, y, 0, 0.45f, 0.6f, 0.2f);
}

struct Kind {
    const char *pt, *en;
    Shape shape;
    uint32_t from, to;
    bool ready;
};
const Kind kKinds[] = {
    {"jogo", "game", icon::pad, 0x2f6cf0, 0x27c6ee, true},           {"coleção", "collection", cards, 0x6a3ce0, 0xc04fd0, true},
    {"pasta", "folder", folder, 0xf0a020, 0xe0532e, false},          {"mídia", "media", media, 0xd8409a, 0x7a3ce8, true},
    {"conquistas", "achievements", trophy, 0xf0b81c, 0xd0641a, true}, {"tigrinho", "casino", slot, 0xf0566e, 0xf09a3c, true},
    {"texto", "text", letter, 0x22a884, 0x2a6fc0, true},             {"separador", "divider", divider, 0x5a6478, 0x363d4e, true},
};
constexpr int kKindCount = int(std::size(kKinds)), kGame = 0, kCollection = KindCards::kCollection, kCasino = 5;
// Same order as kKinds.
constexpr Tile::Kind kTiles[] = {Tile::Kind::Game, Tile::Kind::Collection, Tile::Kind::Game, Tile::Kind::Media, Tile::Kind::Achievements, Tile::Kind::Casino, Tile::Kind::Words, Tile::Kind::Divider};

// App::fake_widgets adds many simulated types, to test long lists.
const std::vector<Kind>& kinds_of(bool fake) {
    static const std::vector<Kind> real(std::begin(kKinds), std::end(kKinds));
    static const std::vector<Kind> many = [] {
        static std::vector<std::string> names;
        constexpr int n = 60;
        names.reserve(2 * n);
        for (int i = 1; i <= n; ++i) names.push_back("widget de teste " + std::to_string(i)), names.push_back("test widget " + std::to_string(i));
        std::vector<Kind> all = real;
        for (int i = 0; i < n; ++i) {
            const Kind& like = kKinds[size_t(i % kKindCount)], &tint = kKinds[size_t((i * 5 + 2) % kKindCount)];
            all.push_back({names[size_t(2 * i)].c_str(), names[size_t(2 * i + 1)].c_str(), like.shape, tint.from, tint.to, false});
        }
        return all;
    }();
    return fake ? many : real;
}
const Kind& kind_at(int i) { return kinds_of(true)[size_t(i)]; }


constexpr int kKindRow = 28, kKindTop = 26, kKindRows = 6;
struct KindList {
    Rect button, field, rows;
    int shown;
};
KindList kind_list(App& app, const Rect& r, int tall = 0) {
    const int key = key_width(app, Act::Edit);
    const Rect button{r.x + 10, r.y + kKindTop, key, 18}, field{button.right() + 5, r.y + kKindTop, r.w - 20 - key - 5, 18};
    Rect rows{r.x + 10, field.bottom() + 6, r.w - 20, r.bottom() - 6 - (field.bottom() + 6)};
    if (tall > rows.h) rows.w -= kMoreRoom;
    return {button, field, rows, std::max(1, rows.h / kKindRow)};
}

Rect popup_of(App& app, int cw, int ch) {
    const int w = std::min(300, cw - 20), h = std::min(kKindTop + 18 + 6 + kKindRows * kKindRow + 6 + popup_foot(app), ch - 30);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
void draw_title(Canvas& c, const Rect& r, const char* title, Color ink) {
    const bool big = Canvas::text_width(title, Font::Big) <= r.w - 24;
    c.text(r.x + 12, r.y + (big ? 8 : 11), title, ink, big ? Font::Big : Font::Small);
}
}  // namespace

void AddHome::open(App& app, Put put, Widget widget, bool page) {
    page_ = page, put_ = std::move(put), widget_ = std::move(widget), open_ = true, games_ = false, kind_ = 0, kinds_in_ = {}, lit_set_ = false;
    search_.clear(), app.input.typed.clear(), search_kinds(app);
    app.mixer.sfx("open");
}

void AddHome::open_games(App& app) {
    games_ = true, games_in_ = {}, picker_.open(app);
    app.mixer.sfx("open");
}

void AddHome::search_kinds(App& app) {
    const std::vector<Kind>& all = kinds_of(app.fake_widgets);
    const std::string want = search_key(search_.query);
    kinds_shown_.clear();
    for (int i = 0; i < int(all.size()); ++i)
        if (page_ && (!all[size_t(i)].ready || i == kCollection || i == kCasino || i == KindCards::kAchievements)) continue;
        else if (want.empty() || search_key(tr(all[size_t(i)].pt, all[size_t(i)].en)).find(want) != std::string::npos) kinds_shown_.push_back(i);
    kinds_for_ = all.size(), kind_ = 0, kinds_scroll_ = 0, kinds_roll_.reset(), lit_set_ = false;
}

void AddHome::act(App& app, Act a) {
    if (!open_) return;
    const Rect body = popup_body(app, popup_of(app, app.canvas.w(), app.canvas.h()));
    if (!games_) {
        if (search_.focused) {
            if (search_.act(app, a)) search_kinds(app);
            return;
        }
        const int n = int(kinds_shown_.size()), page = kind_list(app, body).shown;
        int to = kind_;
        switch (a) {
            case Act::Up:
                to = std::max(0, kind_ - 1);
                break;
            case Act::Down: to = std::min(n - 1, kind_ + 1); break;
            case Act::PrevPage: to = std::max(0, kind_ - page); break;
            case Act::NextPage: to = std::min(n - 1, kind_ + page); break;
            case Act::Edit: return search_.focus(app);
            case Act::Ok: {
                if (n == 0) return app.mixer.sfx("back");
                const int kind = kinds_shown_[size_t(kind_)];
                if (!kind_at(kind).ready) return app.mixer.sfx("back"), app.alert(tr("em breve", "coming soon"));
                if (kind < kKindCount && kTiles[kind] != Tile::Kind::Game) return void(open_ = false), widget_(kTiles[kind]);
                if (kind == kGame && app.library.games().empty()) return app.mixer.sfx("back"), app.alert(tr("nenhum jogo ainda", "no games yet"));
                return open_games(app);
            }
            case Act::Back:
            case Act::Menu: open_ = false, app.mixer.sfx("back"); return;
            default: return;
        }
        if (to != kind_ && to >= 0) kind_ = to, app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
        return;
    }
    switch (picker_.act(app, a)) {
        case GamePicker::Went::Chosen: return choose(app);
        case GamePicker::Went::Back:
            if (a == Act::Menu) return void(open_ = false);
            games_ = false, kinds_in_ = {}, lit_set_ = false, search_.clear(), search_kinds(app);
            return;
        case GamePicker::Went::Stay: return;
    }
}

void AddHome::choose(App& app) { open_ = false, app.mixer.sfx("ok"), put_(picker_.chosen()); }

void AddHome::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    kinds_in_.update(app.look, dt), games_in_.update(app.look, dt);
    if (!open_) return;
    if (games_) return picker_.update(app, dt);
    if (search_.update(app, dt) || kinds_for_ != kinds_of(app.fake_widgets).size()) search_kinds(app);
    const int shown = kind_list(app, popup_body(app, popup_of(app, app.canvas.w(), app.canvas.h()))).shown;
    kinds_scroll_ = follow(kinds_scroll_, kinds_roll_.to(kind_, std::clamp(kinds_scroll_, float(kind_ - shown + 1), float(kind_))), dt, 16);
    if (!lit_set_) lit_y_ = float(kind_), lit_set_ = true;
    lit_y_ = follow(lit_y_, float(kind_), dt, 22);
}

void AddHome::draw(App& app, Canvas& c) {
    const Rect r = popup_of(app, c.w(), c.h());
    std::vector<Hint> hints;
    if (games_) hints = picker_.hints(app, tr("adicionar", "add"));
    else if (search_.focused) hints = search_.hints(app);
    else hints = {{Act::Ok, tr("escolher", "select")}, {Act::Edit, tr("pesquisar", "search")}, {Act::Back, tr("fechar", "close")}};
    draw_popup(app, c, layer_, r, out_, open_, std::move(hints), [&](Canvas& on, const Rect& body) {
        if (games_) draw_games(app, on, body);
        else draw_kinds(app, on, body);
    });
}

// Card background: dithered gradient, dots that grow towards the top right corner, and a faint cat
// in the opposite corner.
const Image& KindCards::card(App& app, int kind, int w, int h, int radius) {
    if (kept_.size() > 256 || look_ != app.look.version) kept_.clear(), look_ = app.look.version;
    auto [it, made] = kept_.try_emplace({kind, w, h, radius, 0});
    if (!made) return it->second;
    const Kind& k = kind_at(kind);
    const Color from = rgb(k.from), to = rgb(k.to), rim = mix(from, brand::cream, 0.45f);
    static constexpr int kBayer[2][2] = {{0, 2}, {3, 1}};
    constexpr int kBands = 6;
    Image img(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!in_round(x, y, w, h, radius)) continue;
            const float t = std::clamp((float(x) * 0.55f + float(y)) / (float(w) * 0.55f + float(h)), 0.f, 1.f) * float(kBands - 1);
            int band = int(t);
            if ((t - float(band)) * 4 > float(kBayer[y & 1][x & 1]) + 0.5f) ++band;
            Color p = mix(from, to, float(std::min(band, kBands - 1)) / float(kBands - 1));
            const int gx = x % 6, gy = (y + (x / 6 % 2) * 3) % 6;
            const float near = 1 - std::hypot(float(w - x) / float(w), float(y) / float(h)) / 1.1f;
            const int dot = near > 0.62f ? 2 : near > 0.3f ? 1 : 0;
            if (gx < dot && gy < dot) p = mix(p, brand::cream, 0.28f);
            if (on_rim(x, y, w, h, radius)) p = rim;
            else if (y == 1 || (y == 2 && x > radius && x < w - radius)) p = mix(p, brand::cream, 0.2f);
            else if (y == h - 2) p = mix(p, brand::ink, 0.15f);
            img.at(x, y) = p;
        }
    const int cat = std::max(12, h * 7 / 10) / 15 * 15, cat_h = cat * 12 / 15, cx = w - cat * 2 / 3, cy = h - cat_h * 3 / 5;
    for (int y = 0; y < cat_h; ++y)
        for (int x = 0; x < cat; ++x)
            if (const int px = cx + x, py = cy + y; px < w && py < h && in_round(px, py, w, h, radius) && !on_rim(px, py, w, h, radius) &&
                                                    icon::head((float(x) + 0.5f) / float(cat) * 2 - 1, (float(y) + 0.5f) / float(cat_h) * 2 - 1))
                img.at(px, py) = mix(img.at(px, py), brand::ink, 0.18f);
    return it->second = std::move(img);
}

const Image& KindCards::glyph(int kind, int w, int h, Color ink) {
    auto [it, made] = kept_.try_emplace({100 + kind, w, h, 0, uint64_t(ink)});
    if (!made) return it->second;
    Image img(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (kind_at(kind).shape((float(x) + 0.5f) / float(w) * 2 - 1, (float(y) + 0.5f) / float(h) * 2 - 1)) img.at(x, y) = ink;
    return it->second = std::move(img);
}

void KindCards::draw(App& app, Canvas& c, int kind, const Rect& a, int radius, int lift, bool named, float alpha) {
    const Kind& k = kind_at(kind);
    c.blend(card(app, kind, a.w, a.h, radius), a.x, a.y, alpha);
    const int foot = named ? 12 : 0, s = std::clamp(named ? std::min(a.h - 2 * foot, a.w / 2) : std::min(a.w, a.h) * 2 / 3, 10, 46);
    const int cat = std::max(1, s * 2 / 3 / 12);
    const int ih = k.shape == icon::head ? 12 * cat : s * 4 / 5, iw = k.shape == icon::head ? 15 * cat : s, ix = a.cx() - iw / 2, iy = a.y + (a.h - foot - ih) / 2 - 1 + lift;
    c.blend(glyph(kind, iw, ih, see_through(mix(rgb(k.to), brand::ink, 0.55f), 0.55f)), ix, iy + 1, alpha);
    c.blend(glyph(kind, iw, ih, brand::cream), ix, iy, alpha);
}

void AddHome::draw_kinds(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    if (search_.on_screen(app))
        return search_.draw_typing(app, c, {r.x + 12, r.y + 8, r.w - 24, r.h - 12}, tr("digite o nome do widget", "type the name of the widget"));
    const KindList l = kind_list(app, r, int(kinds_shown_.size()) * kKindRow);
    const std::vector<Kind>& all = kinds_of(app.fake_widgets);
    kinds_in_.piece(c, {r.x + 8, r.y + 4, r.w - 16, 20}, kTitleIn, [&](Canvas& on) {
        draw_title(on, r, page_ ? tr("adicionar ao perfil", "add to the profile") : tr("adicionar à home", "add to home"), t.text);
    });
    kinds_in_.piece(c, {l.button.x - 4, l.field.y - 4, l.field.right() - l.button.x + 8, l.field.h + 8}, kTitleIn, [&](Canvas& on) {
        search_.draw(app, on, l.button, l.field, kinds_shown_.size());
    });
    static const char* const kClock[] = {".###.", "#.#.#", "#.###", "#...#", ".###."};
    kinds_roll_.area(app, c, l.rows, kKindRow, float(int(kinds_shown_.size()) * kKindRow - 2 - l.rows.h) / kKindRow, kinds_scroll_);
    melt_.keep(c, l.rows.grown(2));
    const Rect before = c.clip();
    c.set_clip(intersect(before, l.rows.grown(2)));
    const int thumb = kKindRow - 4, lift = int(std::lround(std::sin(float(app.time) * 1.8f)));
    for (int i = 0; i < int(kinds_shown_.size()); ++i) {
        const Rect row{l.rows.x, l.rows.y + int(std::lround((float(i) - kinds_scroll_) * kKindRow)), l.rows.w, kKindRow - 2};
        if (row.bottom() < l.rows.y - 4 || row.y > l.rows.bottom() + 4) continue;
        const int kind = kinds_shown_[size_t(i)];
        const Kind& k = all[size_t(kind)];
        search_.pick(app, c, row, kind_, i);
        kinds_in_.piece(c, row.grown(4), row_in(i - int(kinds_scroll_)), [&](Canvas& on) {
            if (i == kind_) on.fill_round(row, mix(t.panel_light, t.panel, 0.4f), 5);
            const Rect card{row.x + 2, row.y + 1, thumb, thumb};
            const float seen = k.ready ? 1.f : 0.4f;
            cards_.draw(app, on, kind, card, std::min(app.look.tile(), thumb / 4), i == kind_ ? lift : 0, false, seen);
            const Color ink = !k.ready ? mix(t.dim, t.panel, 0.35f) : i == kind_ ? t.text : mix(t.text, t.dim, 0.35f);
            on.text(card.right() + 8, row.y + (row.h - 5) / 2, ellipsis(tr(k.pt, k.en), row.right() - card.right() - 16 - (k.ready ? 0 : 12)), ink);
            if (!k.ready) on.mask(kClock, 5, row.right() - 11, row.y + (row.h - 5) / 2, ink);
        });
    }
    if (kinds_shown_.empty()) c.text_center(l.rows.cx(), l.rows.y + 10, tr("nada com esse nome", "nothing by that name"), t.dim);
    else if (!search_.focused)
        draw_focus(app, c, {l.rows.x, l.rows.y + int(std::lround((lit_y_ - kinds_scroll_) * kKindRow)), l.rows.w, kKindRow - 2}, 5,
                   kinds_in_.seen(row_in(kind_ - int(kinds_scroll_))));
    c.set_clip(before);
    const int above = int(kinds_scroll_ * kKindRow), below = std::max(0, int(kinds_shown_.size()) * kKindRow - 2 - l.rows.h - above);
    melt_.draw(c, above, below), draw_more_beside(app, c, l.rows.right(), r.right(), l.rows, above, below);
}

void AddHome::draw_games(App& app, Canvas& c, const Rect& r) {
    if (picker_.on_screen(app)) return picker_.draw(app, c, {r.x + 12, r.y + 8, r.w - 24, r.h - 12});
    games_in_.piece(c, {r.x + 8, r.y + 4, r.w - 16, 20}, kTitleIn, [&](Canvas& on) {
        draw_title(on, r, tr("escolha um jogo", "choose a game"), app.theme().text);
    });
    picker_.draw(app, c, {r.x + 10, r.y + kKindTop, r.w - 20, r.h - 6 - kKindTop});
}

}  // namespace catui
