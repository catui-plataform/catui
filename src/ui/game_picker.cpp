#include "ui/game_picker.hpp"

#include <algorithm>
#include <cmath>

#include "library/art.hpp"

namespace catui {
namespace {

constexpr int kRow = 20;
constexpr Turn kFieldIn{0, 0.22f, 0.97f, 2};
constexpr Turn row_in(int i) { return {0.03f + 0.025f * float(std::clamp(i, 0, 12)), 0.24f, 0.95f, 3}; }
int seen_in(const Rect& rows) { return std::max(1, rows.h / kRow); }

}  // namespace

void GamePicker::open(App& app, Only only) {
    only_ = std::move(only), search_.clear(), app.input.typed.clear(), focused_.clear(), in_ = {}, put_ = 1e9f;
    refresh(app);
}

void GamePicker::refresh(App& app) {
    const auto& games = app.library.games();
    changes_ = app.library.changes();
    games_.clear(), keys_.clear(), near_.assign(games.size(), 0.f);
    for (int i = 0; i < int(games.size()); ++i) {
        const Game& g = games[size_t(i)];
        if (only_ && !only_(g)) continue;
        games_.push_back(i), keys_.push_back(search_key(g.name));
        app.art.ahead(g.wears(app.art.worn(ArtPlace::Library, g.path)));
    }
    const float scroll = scroll_, lit = lit_;
    const fs::path focused = focused_;
    filter();
    for (int k = 0; k < int(found_.size()) && !focused.empty(); ++k)
        if (games[size_t(found_[size_t(k)])].path == focused) pick_ = k, scroll_ = scroll, lit_ = lit;
}

void GamePicker::filter() {
    const std::string want = search_key(search_.query);
    found_.clear();
    for (size_t i = 0; i < games_.size(); ++i)
        if (want.empty() || keys_[i].find(want) != std::string::npos) found_.push_back(games_[i]);
    pick_ = 0, scroll_ = 0, lit_ = 0, held_ = 0, roll_.reset();
}

int GamePicker::chosen() const { return pick_ < int(found_.size()) ? found_[size_t(pick_)] : -1; }

GamePicker::Went GamePicker::act(App& app, Act a) {
    if (search_.focused) {
        if (search_.act(app, a)) filter();
        return Went::Stay;
    }
    const int last = std::max(0, int(found_.size()) - 1), page = seen_in(rows_);
    int to = pick_;
    switch (a) {
        case Act::Back:
        case Act::Menu: return app.mixer.sfx("back"), Went::Back;
        // Up doesn't leave the list, since the search field has its own button.
        case Act::Up: to = pick_ - 1; break;
        case Act::Down: to = pick_ + 1; break;
        case Act::PrevPage: to = pick_ - page; break;
        case Act::NextPage: to = pick_ + page; break;
        case Act::Edit: return search_.focus(app), Went::Stay;
        case Act::Ok: return chosen() < 0 ? (app.mixer.sfx("back"), Went::Stay) : Went::Chosen;
        default: return Went::Stay;
    }
    to = std::clamp(to, 0, last);
    if (to != pick_) pick_ = to, held_ = 0, put_ = 1e9f, app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
    return Went::Stay;
}

void GamePicker::update(App& app, double dt) {
    in_.update(app.look, dt), held_ += float(dt), put_ += float(dt);
    if (changes_ != app.library.changes()) refresh(app);
    if (search_.update(app, dt)) filter();
    keys_out_ = std::clamp(keys_out_ + float(dt) / (apart && on_screen(app) ? 0.22f : -0.16f), 0.f, 1.f);
    const int seen = seen_in(rows_), game = chosen();
    focused_ = game < 0 ? fs::path() : app.library.games()[size_t(game)].path;
    scroll_ = follow(scroll_, roll_.to(pick_, std::clamp(scroll_, float(pick_ - seen + 1), float(pick_))), dt, 16);
    lit_ = follow(lit_, float(pick_), dt, 26);
    come_closer(near_, game, dt);
}

std::vector<Hint> GamePicker::hints(App& app, const char* choose) const {
    if (search_.focused && !(apart && on_screen(app))) return search_.hints(app);
    return {{Act::Ok, choose}, {Act::Edit, tr("pesquisar", "search")}, {Act::Back, tr("voltar", "back")}};
}

void GamePicker::draw_keys(App& app, Canvas& c) {
    const int w = std::min(kTypingW, c.w() - 20), h = std::min(kTypingH + popup_foot(app), c.h() - 24);
    draw_popup(app, c, keys_layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, keys_out_, on_screen(app), search_.hints(app), [&](Canvas& on, const Rect& r) { search_.draw_typing(app, on, {r.x + 12, r.y + 10, r.w - 24, r.h - 16}); });
}

void GamePicker::draw(App& app, Canvas& c, const Rect& r, const Mark& mark, int margin) {
    if (!apart && on_screen(app)) return search_.draw_typing(app, c, r);
    const Theme& t = app.theme();
    const auto& games = app.library.games();
    const int key = key_width(app, Act::Edit), n = int(found_.size());
    const Rect button{r.x, r.y, key, 18}, field{button.right() + 5, r.y, r.w - key - 5, 18};
    rows_ = {r.x, r.y + 24, r.w, r.h - 24};
    if (n > seen_in(rows_)) rows_.w -= kMoreRoom;
    in_.piece(c, {r.x - 4, r.y - 4, r.w + 8, 26}, kFieldIn, [&](Canvas& on) { search_.draw(app, on, button, field, found_.size()); });
    roll_.area(app, c, rows_, kRow, float(n * kRow - 2 - rows_.h) / kRow, scroll_);
    melt_.keep(c, rows_.grown(2));
    const Rect was = c.clip();
    c.set_clip(intersect(was, rows_.grown(2)));
    const int thumb = kRow - 4;
    for (int i = std::max(0, int(scroll_)); i < n; ++i) {
        const Rect row{rows_.x, rows_.y + int(std::lround((float(i) - scroll_) * kRow)), rows_.w, kRow - 2};
        if (row.y > rows_.bottom() + 4) break;
        const int game = found_[size_t(i)];
        const Game& g = games[size_t(game)];
        search_.pick(app, c, row, pick_, i, [this](App&) { held_ = 0, put_ = 1e9f; });
        in_.piece(c, row.grown(4), row_in(i - int(scroll_)), [&](Canvas& on) {
            if (i == pick_) on.fill_round(row, mix(t.panel_light, t.panel, 0.4f), 5);
            tiles_.draw(app, on, game, g.name, {row.x + 2, row.y + 1, thumb, thumb}, 4, near_[size_t(game)], app.art.worn(ArtPlace::Library, g.path),
                        app.art.crop(ArtPlace::Library, g.path));
            int right = row.right() - 6;
            if (const std::string m = mark ? mark(g) : ""; !m.empty()) {
                const float grow = i == pick_ ? ease_back(std::min(1.f, put_ / 0.25f), app.look.bounce) : 1;
                const int w = Canvas::text_width(m) + 6, h = 11, cx = right - w / 2, cy = row.y + row.h / 2;
                const int gw = std::max(1, int(std::lround(float(w) * grow))), gh = std::max(1, int(std::lround(float(h) * grow)));
                on.fill_round({cx - gw / 2, cy - gh / 2, gw, gh}, app.look.accent, 4);
                if (grow > 0.8f) on.text(cx - w / 2 + 3, cy - 2, m, brand::ink);
                right -= w + 6;
            }
            const std::string tag = g.system ? g.system->tag : "";
            const int tw = tag.empty() ? 0 : tag_width(tag), from = row.x + thumb + 8;
            draw_fitted(app, on, from, row.y + (row.h - 5) / 2, right - (tw ? tw + 8 : 0) - from, g.name, i == pick_ ? t.text : mix(t.text, t.dim, 0.35f), i == pick_ ? held_ : -1);
            if (tw) draw_tag(on, right - tw, row.y + (row.h - 9) / 2, tag, rgb(g.system->color));
        });
    }
    if (!n) c.text_center(rows_.cx(), rows_.y + 24, tr("nenhum jogo com esse nome", "no game by that name"), t.dim);
    else if (!search_.focused)
        draw_focus(app, c, {rows_.x, rows_.y + int(std::lround((lit_ - scroll_) * kRow)), rows_.w, kRow - 2}, 5, in_.seen(row_in(pick_ - int(scroll_))));
    c.set_clip(was);
    const int above = int(scroll_ * kRow), below = std::max(0, n * kRow - 2 - rows_.h - above);
    melt_.draw(c, above, below), draw_more_beside(app, c, rows_.right(), r.right() + margin, rows_, above, below);
}

}  // namespace catui
