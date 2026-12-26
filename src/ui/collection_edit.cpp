#include "ui/collection_edit.hpp"

#include <algorithm>
#include <cmath>

#include "library/art.hpp"
#include "ui/notices.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
static constexpr Turn row_in(int i) { return {0.02f + 0.03f * float(i), 0.24f, 0.95f, 3}; }
static constexpr int kW = 356, kH = 196, kSide = 104;  // Same size as the game editor.
static constexpr int kMost = 60;
static constexpr int kGames = 0, kComputer = 1, kAdds = 2;
static constexpr int kListTop = 16;

static Rect popup_of(App& app, int cw, int ch) {
    const int w = std::min(kW, cw - 20), h = std::min((w < 300 ? kH + 70 : kH) + popup_foot(app), ch - 40);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
static bool narrow_of(const Rect& r) { return r.w < 300; }
static Rect stage_of(const Rect& r) { return narrow_of(r) ? Rect{r.x + 8, r.y + 8, r.w - 16, 62} : Rect{r.x + 8, r.y + 8, kSide, r.h - 16}; }
static Rect right_of(const Rect& r) {
    const Rect stage = stage_of(r);
    return narrow_of(r) ? Rect{r.x + 10, stage.bottom() + 6, r.w - 20, r.bottom() - stage.bottom() - 12}
                        : Rect{stage.right() + 10, r.y + 8, r.right() - 10 - stage.right() - 10, r.h - 14};
}
static Rect whole_of(const Rect& body) { return {body.x + 10, body.y + 8, body.w - 20, body.h - 14}; }

static std::string next_title(const Collection& c) {  // First unused "disc N".
    for (size_t n = c.discs.size() + 1;; ++n) {
        const std::string title = tr("disco ", "disc ") + std::to_string(n);
        if (std::none_of(c.discs.begin(), c.discs.end(), [&](const Disc& d) { return d.title == title; })) return title;
    }
}

void CollectionEdit::open(App& app, const Collection& collection, int disc, const Rect& panel, Done done) {
    collection_ = collection, done_ = std::move(done), set_icon_ = {}, panel_ = panel;
    row_ = 0, since_ = 1e9f, held_ = 0, rows_in_ = {}, waiting_file_ = false, removing_ = false, page_ = Rows, open_ = true;
    app.input.dropped.clear();
    disc_ = std::clamp(disc, 0, std::max(0, int(collection_.discs.size()) - 1));
    if (disc < 0 || collection_.discs.empty()) add_disc(app);
    else row_ = Title;
    focus_ = float(row_), strip_ = float(disc_);
    slide_out();
    app.mixer.sfx("open");
}

void CollectionEdit::changed(App&) { done_(collection_); }

void CollectionEdit::open_icon(App& app, const Collection& collection, const fs::path& art, int w, int h, SetIcon set_icon) {
    collection_ = collection, icon_ = art, set_icon_ = std::move(set_icon), done_ = {}, cells_w_ = w, cells_h_ = h, for_ = ForIcon, panel_ = {};
    since_ = 1e9f, held_ = 0, waiting_file_ = false, removing_ = false, open_ = true;
    app.input.dropped.clear();
    open_pictures(app, ForIcon);
    app.mixer.sfx("open");
}

bool CollectionEdit::in_panel(App&) const { return panel_.w > 0; }

// Records are edited inside the shelf's panel. The icon editor is a popup.
Rect CollectionEdit::body_of(App& app) const {
    if (!in_panel(app)) return popup_body(app, popup_of(app, app.canvas.w(), app.canvas.h()));
    const int w = std::min(panel_.w - 28, 480), h = panel_.h - 24;
    // Expand it if the panel is too short, which happens on vertical screens.
    if (const int most = need(w); h < most)
        return {panel_.cx() - w / 2, std::clamp(panel_.cy() - most / 2, 44, std::max(44, app.canvas.h() - 30 - hints_height(app) - most)), w, most};
    return {panel_.cx() - w / 2, panel_.y + 12, w, h};
}
int CollectionEdit::need(int w) { return (w < 300 ? 62 + 12 : 0) + 22 + kRows * 15; }

Rect CollectionEdit::pages_of(App& app) const { return whole_of(body_of(app)); }

// Fills the list of images: import options, the default, the current one, and then those of every
// game in the record (or collection, for the icon). They are preloaded.
void CollectionEdit::open_pictures(App& app, For what) {
    for_ = what, pictures_ = {fs::path()};
    std::vector<fs::path> games;
    if (what == ForCover) games = now().games;
    else for (const Disc& d : collection_.discs) games.insert(games.end(), d.games.begin(), d.games.end());
    auto add = [&](const fs::path& p) {
        if (p.empty() || std::find(pictures_.begin(), pictures_.end(), p) != pictures_.end()) return;
        std::error_code ec;
        if (fs::exists(p, ec)) pictures_.push_back(p), app.art.ahead(p);
    };
    add(worn());
    for (const fs::path& path : games)
        if (const int g = game_of(app, path); g >= 0) {
            const Game& game = app.library.games()[size_t(g)];
            add(game.wears(app.art.worn(ArtPlace::Library, game.path)));
            for (const fs::path& p : art_of(game)) add(p);
            add(game.cover_path());
        }
    const auto at = std::find(pictures_.begin(), pictures_.end(), worn());
    pick_ = kAdds + (at == pictures_.end() ? 0 : int(at - pictures_.begin())), page_ = Pictures, page_in_ = {}, grid_.start(pick_);
}

void CollectionEdit::wear(App& app, const fs::path& art) {
    app.mixer.sfx("ok");
    if (for_ == ForIcon) return void(icon_ = art), set_icon_(art);
    now().cover = art, page_ = Rows, rows_in_ = {}, slide_out(), changed(app);
}

void CollectionEdit::act_pictures(App& app, Act a) {
    const int all = int(pictures_.size()) + kAdds;
    switch (a) {
        case Act::Back:
        case Act::Menu:
            app.mixer.sfx("back"), waiting_file_ = false;
            if (for_ == ForIcon) return void(open_ = false);
            return void(page_ = Rows), void(rows_in_ = {});
        case Act::Left:
        case Act::Right:
        case Act::Up:
        case Act::Down:
            if (const int to = grid_.go(a, pick_, all); to != pick_) pick_ = to, app.mixer.sfx("nav");
            return;
        case Act::Ok:
            if (pick_ == kGames) {
                if (games_.open(app, true)) page_ = FromGames;
                return;
            }
            if (pick_ == kComputer) return void(waiting_file_ = true), choose_file(for_ == ForIcon ? tr("Ícone", "Icon") : tr("Capa", "Cover"), "png;jpg;jpeg;bmp", home_dir()), app.mixer.sfx("open");
            return wear(app, pictures_[size_t(pick_ - kAdds)]);
        default: return;
    }
}

void CollectionEdit::act_from_games(App& app, Act a) {
    const GameMedia::Went went = games_.act(app, a);
    if (went == GameMedia::Went::Back) open_pictures(app, for_);
    else if (went == GameMedia::Went::Chosen) games_.marked(), wear(app, games_.chosen());
}

void CollectionEdit::open_name(App& app, bool fresh) {
    name_.start(fresh ? std::string() : now().title, 24), page_ = Name, page_in_ = {}, name_since_ = 0;
    app.input.typed.clear();
}

void CollectionEdit::add_disc(App& app) {
    collection_.discs.push_back({next_title(collection_), {}, 0, {}});
    disc_ = int(collection_.discs.size()) - 1, row_ = Title;
    slide_out();
    changed(app);
    open_name(app, true);  // If nothing is typed, it keeps the default title.
}

void CollectionEdit::choose(App& app, int disc) {
    disc = std::clamp(disc, 0, int(collection_.discs.size()) - 1);
    if (disc == disc_) return;
    way_ = disc > disc_ ? 1 : -1, disc_ = disc, removing_ = false;
    slide_out(), app.mixer.sfx("nav");
}

int CollectionEdit::game_of(App& app, const fs::path& path) const {
    const auto& games = app.library.games();
    for (size_t i = 0; i < games.size(); ++i)
        if (games[i].path == path) return int(i);
    return -1;
}

int CollectionEdit::in_it(const fs::path& path) const {
    const auto at = std::find(now().games.begin(), now().games.end(), path);
    return at == now().games.end() ? -1 : int(at - now().games.begin());
}

std::string CollectionEdit::value(App&, Row row) const {
    switch (row) {
        case Title: return now().title;
        case Cover: return now().cover.empty() ? tr("do primeiro jogo", "of its first game") : now().cover.filename().string();
        case Games: return count() == 0 ? tr("pôr jogos...", "put games...") : std::to_string(count()) + (count() == 1 ? tr(" jogo", " game") : tr(" jogos", " games"));
        default: return "";
    }
}

void CollectionEdit::act_name(App& app, Act a) {
    const TextEntry::Went went = name_.act(app, a);
    if (went == TextEntry::Went::Stay) return;
    if (went == TextEntry::Went::Done && letters(name_.text) > 0) now().title = name_.text, changed(app);
    page_ = Rows, rows_in_ = {}, app.mixer.sfx(went == TextEntry::Went::Done ? "ok" : "back");
}

void CollectionEdit::act(App& app, Act a) {
    if (!open_ || choosing_file()) return;
    if (page_ == Name) return act_name(app, a);
    if (page_ == Pictures) return act_pictures(app, a);
    if (page_ == FromGames) return act_from_games(app, a);
    if (page_ == List) return act_list(app, a);
    if (page_ == Pick) return act_pick(app, a);
    if (a != Act::Ok) removing_ = false;
    switch (a) {
        case Act::Back:
        case Act::Menu: open_ = false, waiting_file_ = false, app.mixer.sfx("back"); return;
        case Act::PrevPage:
        case Act::NextPage: return choose(app, disc_ + (a == Act::NextPage ? 1 : -1));
        case Act::Up:
        case Act::Down: {
            if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, kRows - 1); to != row_) row_ = to, held_ = 0, app.mixer.sfx("nav");
            return;
        }
        case Act::Left:
        case Act::Right: {
            const int way = a == Act::Left ? -1 : 1;
            if (row_ == Discs) return choose(app, disc_ + way);
            if (row_ == Vinyl) {
                now().vinyl = std::clamp(now().vinyl + way, 0, kVinylCount - 1), way_ = way, since_ = 0;
                slide_out(), app.mixer.sfx("nav");
                return changed(app);
            }
            return;
        }
        case Act::Ok:
            switch (row_) {
                case Discs: return void(row_ = Title), app.mixer.sfx("nav");
                case Title: return open_name(app, false), app.mixer.sfx("open");
                case Cover: return open_pictures(app, ForCover), app.mixer.sfx("open");
                case Vinyl: return slide_out(), app.mixer.sfx("ok");
                case Games: {
                    page_ = List, pick_ = count() ? 1 : 0, grid_.start(pick_), page_in_ = {}, at_.assign(now().games.size(), {});
                    return app.mixer.sfx("open");
                }
                case Remove: {
                    // Requires a second press.
                    if (!removing_) return void(removing_ = true), app.mixer.sfx("nav");
                    collection_.discs.erase(collection_.discs.begin() + disc_), removing_ = false;
                    changed(app), app.mixer.sfx("back");
                    if (collection_.discs.empty()) return void(disc_ = 0), void(open_ = false);
                    disc_ = std::min(disc_, int(collection_.discs.size()) - 1), strip_ = float(disc_), row_ = Discs;
                    return slide_out();
                }
                default: return;
            }
        default: return;
    }
}

void CollectionEdit::remove(App& app, int i) {
    now().games.erase(now().games.begin() + i), at_.erase(at_.begin() + i);
    for (int k = i; k < count(); ++k) {
        const Rect was = grid_.place(k + 2), now = grid_.place(k + 1);
        at_[size_t(k)].dx += float(was.x - now.x), at_[size_t(k)].dy += float(was.y - now.y);
    }
    app.mixer.sfx("back");
    changed(app);
}

void CollectionEdit::move(App& app, int way) {
    const int one = pick_ - 1, other = one + way;
    if (one < 0 || other < 0 || other >= count()) return app.mixer.sfx("back");
    const Rect a = grid_.place(one + 1), b = grid_.place(other + 1);
    std::swap(now().games[size_t(one)], now().games[size_t(other)]), std::swap(at_[size_t(one)], at_[size_t(other)]);
    at_[size_t(other)].dx += float(a.x - b.x), at_[size_t(other)].dy += float(a.y - b.y);
    at_[size_t(one)].dx += float(b.x - a.x), at_[size_t(one)].dy += float(b.y - a.y);
    pick_ = other + 1, app.mixer.sfx("nav");
    changed(app);
}

void CollectionEdit::act_list(App& app, Act a) {
    const int all = count() + 1;
    switch (a) {
        case Act::Back:
        case Act::Menu: page_ = Rows, rows_in_ = {}, app.mixer.sfx("back"); return;
        case Act::Left:
        case Act::Right:
        case Act::Up:
        case Act::Down:
            if (const int to = grid_.go(a, pick_, all); to != pick_) pick_ = to, app.mixer.sfx("nav");
            return;
        case Act::PrevPage:
        case Act::NextPage: return move(app, a == Act::NextPage ? 1 : -1);
        case Act::Edit:
            if (pick_ == 0) return app.mixer.sfx("back");
            remove(app, pick_ - 1);
            pick_ = std::min(pick_, all - 2);
            return;
        case Act::Ok:
            if (pick_ == 0) return open_pick(app);
            return;
        default: return;
    }
}

void CollectionEdit::open_pick(App& app) {
    page_ = Pick, picker_.open(app);
    app.mixer.sfx("open");
}

void CollectionEdit::act_pick(App& app, Act a) {
    const GamePicker::Went went = picker_.act(app, a);
    if (went == GamePicker::Went::Back) page_ = List, pick_ = 0, page_in_ = {};
    if (went != GamePicker::Went::Chosen) return;
    const fs::path& path = app.library.games()[size_t(picker_.chosen())].path;
    picker_.marked();
    if (const int at = in_it(path); at >= 0) return remove(app, at);
    if (count() >= kMost) return app.mixer.sfx("back"), app.alert(tr("uma coleção tem até 60 jogos", "a collection holds up to 60 games"));
    now().games.push_back(path), at_.push_back({0, float(grid_.place(0).h) / 2, 0});
    app.mixer.sfx("ok");
    changed(app);
}

void CollectionEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    rows_in_.update(app.look, dt), page_in_.update(app.look, dt);
    if (!open_) return;
    since_ += float(dt), held_ += float(dt), name_since_ += float(dt), record_since_ += float(dt);
    focus_ = follow(focus_, float(row_), dt, 22);
    strip_ += (float(disc_) - strip_) * (1 - std::exp(-16 * float(dt)));
    spin_speed_ += (1.1f - spin_speed_) * (1 - std::exp(-2.6f * float(dt)));
    spin_ = std::fmod(spin_ + spin_speed_ * float(dt), 6.2831853f);
    if (page_ == Name) name_.update(app, dt);
    if (waiting_file_ && !choosing_file())
        if (std::string file = take_chosen_file(); waiting_file_ = false, !file.empty()) {
            app.art.image_now(file), wear(app, file);
        }
    if (!app.input.dropped.empty() && (page_ == Pictures || page_ == FromGames)) {
        const fs::path file = std::exchange(app.input.dropped, {});
        app.art.image_now(file), wear(app, file);
    }
    if (!app.input.dropped.empty() && page_ == Rows)
        now().cover = std::exchange(app.input.dropped, {}), app.art.image_now(now().cover), app.mixer.sfx("ok"), slide_out(), changed(app);
    for (Glide& g : at_) g.dx = follow(g.dx, 0, dt, 14), g.dy = follow(g.dy, 0, dt, 14), g.pop += float(dt);
    if (page_ == Pick) {
        picker_.update(app, dt);
    } else if (page_ == FromGames) {
        games_.update(app, dt);
    } else if (page_ == List || page_ == Pictures) grid_.update(pick_, dt);
}

void CollectionEdit::draw(App& app, Canvas& c, int hints_right, int hints_bottom) {
    if (!is_seen()) return;
    std::vector<Hint> hints;
    const std::vector<Hint> back{{Act::Back, tr("fechar", "close")}};
    if (page_ == Name) hints = name_.hints(app, tr("voltar", "back"));
    else if (page_ == List && pick_ > 0) {
        hints = {{Act::Edit, tr("remover", "remove")}};
        if (count() > 1) hints.push_back({Act::NextPage, tr("mover", "move")});
        hints.push_back({Act::Back, tr("voltar", "back")});
    } else if (page_ == List) hints = {{Act::Ok, tr("pôr jogos", "put games")}, {Act::Back, tr("voltar", "back")}};
    else if (page_ == Pick) {
        const int game = picker_.chosen();
        hints = picker_.hints(app, game >= 0 && in_it(app.library.games()[size_t(game)].path) >= 0 ? tr("tirar", "take out") : tr("pôr", "put"));
    } else if (page_ == Pictures) hints = {{Act::Ok, pick_ == kGames ? tr("dos jogos", "from the games") : pick_ == kComputer ? tr("importar", "import") : tr("usar", "use")}, for_ == ForIcon ? back[0] : Hint{Act::Back, tr("voltar", "back")}};
    else if (page_ == FromGames) hints = games_.hints(app, tr("usar", "use"));
    else if (row_ == Discs) hints = {{Act::Left, tr("trocar", "change")}, back[0]};
    else if (row_ == Remove) hints = {{Act::Ok, removing_ ? tr("apagar de vez", "delete for good") : tr("apagar", "delete")}, back[0]};
    else if (row_ == Vinyl) hints = {{Act::Left, tr("trocar", "change")}, back[0]};
    else if (row_ == Title) hints = {{Act::Ok, tr("renomear", "rename")}, back[0]};
    else hints = {{Act::Ok, tr("escolher", "select")}, back[0]};
    auto inside = [&](Canvas& on, const Rect& body) {
        if (page_ == List) return draw_list(app, on, whole_of(body));
        if (page_ == Pick) {
            return picker_.draw(app, on, whole_of(body), [&](const Game& g) { const int place = in_it(g.path); return place < 0 ? std::string() : std::to_string(place + 1); });
        }
        if (page_ == Pictures && for_ == ForIcon) return draw_icon_stage(app, on, stage_of(body)), draw_pictures(app, on, right_of(body));
        if (page_ == Pictures) return draw_pictures(app, on, whole_of(body));
        if (page_ == FromGames) {
            const bool icon = for_ == ForIcon;
            if (icon) draw_icon_stage(app, on, stage_of(body));
            return games_.draw(app, on, icon ? right_of(body) : whole_of(body), [&](const fs::path& f) { return std::string(f == worn() ? MediaGrid::kWorn : ""); },
                               "", icon ? MediaGrid::Small : MediaGrid::Large);
        }
        if (page_ == Name)
            return name_.draw(app, on, whole_of(body), tr("nome do disco", "name of the disc"), tr("como se chama este disco?", "what is this disc called?"), name_since_);
        draw_stage(app, on, stage_of(body));
        draw_rows(app, on, right_of(body));
    };
    if (!in_panel(app)) return draw_popup(app, c, layer_, popup_of(app, c.w(), c.h()), out_, open_, std::move(hints), inside);
    if (!open_) return;
    const Rect body = body_of(app);
    app.spots.over(c, body.grown(10));
    if (body.y < panel_.y || body.bottom() > panel_.bottom()) draw_panel(app, c, body.grown(10), true);
    inside(c, body);
    draw_hints(app, c, hints, hints_right, hints_bottom);
}

void CollectionEdit::draw_icon_stage(App& app, Canvas& c, const Rect& stage) {
    const Theme& t = app.theme();
    c.fill_round(stage, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));
    const bool narrow = stage.h < 80;
    const int box = narrow ? stage.h - 12 : std::min(stage.w - 20, stage.h - 36);
    const int most = std::max(cells_w_, cells_h_), unit = std::max(6, (box - (most - 1) * 2) / most);
    const int tw = cells_w_ * unit + (cells_w_ - 1) * 2, th = cells_h_ * unit + (cells_h_ - 1) * 2;
    const int lift = int(std::lround(std::sin(float(app.time) * 1.8f)));
    const Rect tile = narrow ? Rect{stage.x + 6 + (box - tw) / 2, stage.y + 6 + (box - th) / 2 + lift, tw, th}
                             : Rect{stage.cx() - tw / 2, stage.y + (stage.h - 18 - th) / 2 + lift, tw, th};
    const int radius = std::min(app.look.tile(), unit / 3);
    const fs::path shown = page_ == FromGames || pick_ < kAdds ? icon_ : pictures_[size_t(pick_ - kAdds)];
    if (shown.empty()) kinds_.draw(app, c, KindCards::kCollection, tile, radius, 0, false);
    else tiles_.draw(app, c, -1, "", tile, radius, 1, shown);
    const std::string size = std::to_string(cells_w_) + "x" + std::to_string(cells_h_);
    const int sw = Canvas::text_width(size) + 10, sx = narrow ? stage.x + 6 + box + 10 : stage.cx() - sw / 2, sy = narrow ? stage.y + 10 : stage.bottom() - 16;
    c.fill_round({sx, sy, sw, 10}, t.panel_light, 4), c.text(sx + 5, sy + 3, size, t.dim);
}

void CollectionEdit::draw_stage(App& app, Canvas& c, const Rect& stage) {
    const Theme& t = app.theme();
    c.fill_round(stage, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));
    const bool narrow = stage.h < 80;
    const int side = narrow ? stage.h - 14 : std::min(stage.w * 62 / 100, stage.h - 44);
    const int lift = int(std::lround(std::sin(float(app.time) * 1.8f)));
    const int x = narrow ? stage.x + 8 : stage.x + (stage.w - side - side * 3 / 10) / 2, y = narrow ? stage.y + 7 : stage.y + (stage.h - 16 - side) / 2 + lift;
    const Rect sleeve{x, y, side, side};
    const Disc& d = now();
    const float out = ease_back(std::clamp(record_since_ / 0.65f, 0.f, 1.f), app.look.bounce);
    const int r = side * 47 / 100;
    draw_turning(c, sleeves_.record(app, d, r), sleeve.cx() + int(std::lround(out * float(side) * 0.3f)), sleeve.cy(), spin_, 1);
    draw_sleeve(app, c, sleeves_.disc(app, d, side - 4), d.vinyl, sleeve, 1, 0, true);
    const std::string title = d.title.empty() ? tr("disco", "disc") : d.title;
    if (narrow) c.text(sleeve.right() + side * 3 / 10 + 10, stage.cy() - 2, ellipsis(title, stage.right() - sleeve.right() - side * 3 / 10 - 16), t.text);
    else c.text_center(stage.cx(), stage.bottom() - 14, ellipsis(title, stage.w - 10), t.text);
}

void CollectionEdit::draw_strip(App& app, Canvas& c, const Rect& at) {
    const Theme& t = app.theme();
    const int n = int(collection_.discs.size()), side = at.h - 6, step = side + 5, room = at.w - 12;
    const int fits = std::max(1, (room + 5) / step);
    const float first = std::clamp(strip_ - float(fits) + 1.5f, 0.f, float(std::max(0, n - fits)));
    const Rect was = c.clip();
    c.set_clip(intersect(was, at.grown(-2)));
    Rect lit{};
    for (int i = 0; i < n; ++i) {
        const Rect place{at.x + 6 + int(std::lround((float(i) - first) * float(step))), at.y + 3, side, side};
        if (place.right() < at.x || place.x > at.right()) continue;
        app.spots.add(c, place, nullptr, [this, i](App& app) { choose(app, i); });
        const bool chosen = i == disc_;
        const Rect r = chosen ? place : place.grown(-3);
        draw_sleeve(app, c, sleeves_.disc(app, collection_.discs[size_t(i)], side - 4), collection_.discs[size_t(i)].vinyl, r, chosen ? 1 : 0.55f, chosen ? 0 : 0.34f, false);
        if (chosen) lit = r;
    }
    c.set_clip(was);
    if (lit.w > 0 && row_ == Discs) draw_focus(app, c, lit, std::min(app.look.tile(), 3), 1);
    else if (lit.w > 0) c.fill({lit.x + 2, lit.bottom() + 1, lit.w - 4, 1}, t.dim);
}

void CollectionEdit::draw_rows(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    rows_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) { on.text(r.x + 2, r.y, tr("coleção", "collection"), t.text, Font::Big); });
    const int top = r.y + 16, pitch = std::max(14, (r.bottom() - top + 3) / kRows);
    static const char* const kNames[][2] = {{"discos", "discs"}, {"nome", "name"}, {"capa", "cover"}, {"vinil", "vinyl"}, {"jogos", "games"}, {"apagar disco", "delete disc"}};
    for (int i = 0; i < kRows; ++i) {
        const Rect at{r.x, top + i * pitch, r.w, pitch - 3};
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            app.spots.pick(on, at, row_, i, [this](App&) { held_ = 0, removing_ = false; });
            const int mid = at.y + at.h / 2, text_y = at.y + (at.h - 5) / 2;
            on.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
            if (i == Discs) return draw_strip(app, on, at);
            const Color ink = i == Remove ? notice_color(NoticeKind::Alert) : t.text;
            const char* name = tr(kNames[i][0], kNames[i][1]);
            if (i == Remove) {
                if (removing_) on.fill_round(at.grown(-1), see_through(notice_color(NoticeKind::Alert), 0.14f), 4);
                on.mask(mask::trash, 7, at.x + 9, at.y + (at.h - 7) / 2, ink);
                draw_fitted(app, on, at.x + 21, text_y, at.w - 27, removing_ ? tr("aperte de novo para apagar", "press again to delete") : name, ink);
                return;
            }
            const int room = at.w - 15, label_w = std::min(Canvas::text_width(name), room / 2), right = at.right() - 6, w = std::min(118, room - label_w - 8);
            draw_fitted(app, on, at.x + 9, text_y, label_w, name, ink);
            if (i == Vinyl) {
                const int gap = std::min(12, std::max(7, (at.w - label_w - 24) / kVinylCount)), x0 = right - (kVinylCount - 1) * gap - 4;
                for (int v = 0; v < kVinylCount; ++v) {
                    const bool chosen = v == now().vinyl, lit = chosen && i == row_;
                    const int vx = x0 + v * gap, rr = chosen ? 5 : 3 + (gap >= 10);
                    if (chosen) on.circle(vx, mid, rr + 2, lit ? app.look.accent : t.panel_light), on.circle(vx, mid, rr + 1, mix(t.panel, t.back, 0.2f));
                    app.spots.add(on, {vx - gap / 2, at.y, gap, at.h}, nullptr, [way = v - now().vinyl](App& app) {
                        for (int k = 0; k < std::abs(way); ++k) Spots::press(app, way < 0 ? Act::Left : Act::Right);
                    });
                    const Color base = rgb(kVinyls[size_t(v)].record);
                    on.circle(vx, mid, rr, mix(base, brand::cream, 0.3f)), on.circle(vx, mid, rr - 1, base);
                    if (rr > 3) on.circle(vx, mid, rr - 3, mix(base, brand::cream, 0.12f)), on.circle(vx, mid, rr - 4, base);
                    on.fill({vx, mid, 1, 1}, mix(base, brand::cream, 0.5f));
                }
                return;
            }
            const std::string v = value(app, Row(i));
            const bool asks = i == Games && count() == 0;
            draw_fitted(app, on, right - std::min(w, Canvas::text_width(v)), text_y, w, v, asks ? app.look.accent : t.dim, i == row_ ? held_ : -1);
        });
    }
    if (row_ != Discs)
        draw_focus(app, c, {r.x, top + int(std::lround(focus_ * float(pitch))), r.w, pitch - 3}, 5, rows_in_.seen(row_in(row_)));
}

void CollectionEdit::draw_pictures(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int n = int(pictures_.size());
    page_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) {
        on.text(r.x + 2, r.y, for_ == ForIcon ? tr("ícone", "icon") : tr("capa", "cover"), t.text, Font::Big);
        if (for_ != ForIcon) return;  // Icons have no label.
        const char* note = tr("sem detalhe", "no detail");
        on.text(r.right() - 2 - Canvas::text_width(note, Font::Thin), r.y + 3, note, t.dim, Font::Thin);
    });
    const int first = for_ == ForCover && !now().games.empty() ? game_of(app, now().games[0]) : -1;
    auto cell = [&](int i, const Rect& at, float near) {
        if (i == kGames) return draw_add(app, c, tiles_, at, mask::pad, tr("jogos", "games"), i == pick_);
        if (i == kComputer) return draw_add(app, c, tiles_, at, mask::picture, tr("importar", "import"), i == pick_);
        if (i == kAdds && for_ == ForIcon) kinds_.draw(app, c, KindCards::kCollection, at, 4, 0, false);
        else if (i == kAdds) tiles_.draw(app, c, first, "", at, 4, near);
        else tiles_.draw(app, c, -1, "", at, 4, near, pictures_[size_t(i - kAdds)]);
    };
    grid_.draw(app, c, {r.x, r.y + kListTop, r.w, r.h - kListTop}, n + kAdds, pick_, for_ == ForIcon ? MediaGrid::Small : MediaGrid::Large, 10, [this](App&, int i) { pick_ = i; }, cell,
               [&](int i) { return std::string(i >= kAdds && pictures_[size_t(i - kAdds)] == worn() ? MediaGrid::kWorn : ""); });
}

void CollectionEdit::draw_list(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int n = count();
    page_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) {
        on.text(r.x + 2, r.y, tr("jogos", "games"), t.text, Font::Big);
        const std::string most = std::to_string(n) + "/" + std::to_string(kMost);
        on.text(r.right() - 2 - Canvas::text_width(most), r.y + 3, most, t.dim);
    });
    auto cell = [&](int i, const Rect& place, float near) {
        if (i == 0) return draw_add(app, c, tiles_, place, mask::pad, tr("jogos", "games"), i == pick_);
        const int k = i - 1;
        const Glide& g = at_[size_t(k)];
        const float pop = 1 + 0.2f * std::max(0.f, 1 - g.pop / 0.4f);
        const int s = int(std::lround(float(place.w) * pop));
        const Rect at{place.x + int(std::lround(g.dx)) + (place.w - s) / 2, place.y + int(std::lround(g.dy)) + (place.h - s) / 2, s, s};
        const int game = game_of(app, now().games[size_t(k)]);
        tiles_.draw(app, c, game, game < 0 ? now().games[size_t(k)].stem().string() : app.library.games()[size_t(game)].name, at, 4, near);
        const std::string number = std::to_string(k + 1);
        c.fill_round({at.x + 2, at.y + 2, Canvas::text_width(number) + 5, 10}, see_through(brand::ink, 0.7f), 3);
        c.text(at.x + 5, at.y + 5, number, brand::cream);
    };
    grid_.draw(app, c, {r.x, r.y + kListTop, r.w, r.h - kListTop}, n + 1, pick_, MediaGrid::Large, 10, [this](App&, int i) { pick_ = i; }, cell);
}

}  // namespace catui
