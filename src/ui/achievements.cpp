// The achievements of the games in the library: the games on one side, those of the focused one on the
// other. On a narrow window each is a page.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <tuple>

#include "library/achievements.hpp"
#include "ui/cover_row.hpp"
#include "ui/entrance.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr int kBoardRow = 27;
constexpr int kRow = 36, kRowH = 33, kCell = 29, kGap = 5;
constexpr int kTop = 46, kBanner = 72, kDetail = 40;
constexpr float kRests = 0.25f;  // Before the achievements of a game are asked for.

class AchievementsScreen final : public Screen {
public:
    const char* name() const override { return "achievements"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool typing() const override { return search_.focused; }
    bool busy() const override { return search_.focused; }
    bool goes_back() const override { return search_.focused || !search_.query.empty() || inside_; }
    bool views() const override { return true; }
    Json place() const override { return Json(Json::Object{{"screen", "achievements"}, {"game", focused_.string()}}); }

    AchievementsScreen(App& app, const fs::path& focus) : focused_(focus) { app.achievements.refresh(), fill(app), scroll_ = float(at_), lit_ = float(at_); }

    void reload(App& app) override { fill(app); }

    void act(App& app, Act a) override {
        if (search_.focused) {
            if (search_.act(app, a)) filter(app);
            return;
        }
        if (a == Act::Menu) return app.dock.open(app);
        if (!app.achievements.in()) {
            if (a == Act::Ok) app.mixer.sfx("ok"), app.open_settings("system", "retroachievements");
            return;
        }
        if (a == Act::Back) {
            if (inside_) return leave(app);
            if (!search_.query.empty()) return search_.clear(), filter(app), app.mixer.sfx("back");
            return app.input.remote() ? app.dock.open(app) : void();
        }
        if (a == Act::Notices) return inside_ = false, search_.focus(app);
        if (shown_.empty()) return;
        if (a == Act::View) {
            const AchievementSet* set = app.achievements.set(chosen(app));
            show_ = Show((int(show_) + 1) % int(Show::Count));
            if (show_ == Show::Boards && (!set || set->boards.empty())) show_ = Show::All;
            return cell_ = 0, grid_scroll_ = 0, grid_roll_.reset(), pick(app), app.mixer.sfx("page");
        }
        if (a == Act::Edit) return Launching::go(app, &chosen(app));
        if (inside_) return act_grid(app, a);
        if (a == Act::Ok || a == Act::Right) {
            if (cells_.empty()) return;
            return inside_ = true, held_ = 0, app.mixer.sfx(a == Act::Ok ? "ok" : "nav");
        }
        const int step = a == Act::Up ? -1 : a == Act::Down ? 1 : a == Act::PrevPage ? -rows_seen_ : a == Act::NextPage ? rows_seen_ : 0;
        if (const int to = std::clamp(at_ + step, 0, int(shown_.size()) - 1); to != at_) focus(app, to), app.mixer.sfx(std::abs(step) > 1 ? "page" : "nav");
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        held_ += float(dt), rested_ += float(dt);
        if (changes_ != app.achievements.changes() + app.library.changes()) fill(app);
        if (search_.update(app, dt)) filter(app);
        if (!shown_.empty() && (rested_ >= kRests || !app.visible)) app.achievements.want(chosen(app));
        // Not for each one passed by.
        if (const AchievementSet* set = rowed() && inside_ && held_ >= kRests ? app.achievements.set(chosen(app)) : nullptr)
            app.achievements.want_board(set->boards[size_t(cells_[size_t(cell_)])].id);
        const float scroll = scroll_, lit = lit_, grid = grid_scroll_;
        scroll_ = follow(scroll_, roll_.to(at_, std::clamp(scroll_, float(at_ - rows_seen_ + 1), float(at_))), dt, 16);
        lit_ = follow(lit_, float(at_), dt, 26);
        const int row = cell_ / std::max(1, columns_);
        grid_scroll_ = follow(grid_scroll_, grid_roll_.to(cell_, std::clamp(grid_scroll_, float(row - cells_seen_ + 1), float(row))), dt, 16);
        moves_ = scroll != scroll_ || lit != lit_ || grid != grid_scroll_;
    }

    void draw(App& app, Canvas& c) override {
        const int side = c.w() < 440 ? 8 : 16, high = hints_height(app);
        const Rect foot{side, c.h() - 12 - high, c.w() - 2 * side, high}, all{side, kTop, c.w() - 2 * side, foot.y - 7 - kTop};
        narrow_ = all.w < 420;
        const int list = narrow_ ? all.w : 206;
        const Rect left{all.x, all.y, list, all.h}, right = narrow_ ? all : Rect{all.x + list + 8, all.y, all.w - list - 8, all.h};
        // At rest everything is kept but the focused row, its achievement and the light of the focus.
        if (entrance_.done() && !moves_ && !search_.focused && !shown_.empty() && app.achievements.set(chosen(app))) {
            auto hash = [](const std::string& s) { return int(std::hash<std::string>{}(s)); };
            const Still::Key key{c.w(), c.h(), app.settings.dark, app.look.version, hash(app.settings.tint), portuguese(), app.input.using_gamepad(), app.input.touching(), hash(app.input.prompt(Act::Ok)),
                                 app.player_bubble.above(), at_, cell_, inside_, int(show_), app.achievement_rules().hardcore, int(shown_.size()), hash(search_.query), int(changes_), int(app.achievements.badges()), int(app.art.arrived()), int(app.art.chosen()),
                                 int(scroll_ * kRow), int(grid_scroll_ * 256)};
            auto parts = [&](Canvas& on, Part part) {
                if (!narrow_ || !inside_) draw_list(app, on, left, part);
                if (!narrow_ || inside_) draw_game(app, on, right, part);
            };
            app.spots.still(back_, back_spots_, c, key, [&] { draw_pattern(app, c), draw_head(app, c, all), parts(c, Part::Still), draw_panel(app, c, foot), draw_foot(app, c, hints(app), foot); });
            parts(c, Part::Live);
            return draw_opening(app, c, entrance_.time());
        }
        draw_pattern(app, c);
        entrance_.piece(c, {0, 0, c.w(), kTop - 2}, turn::player, [&](Canvas& on) { draw_head(app, on, all); });
        if (search_.on_screen(app)) draw_panel(app, c, all), search_.draw_typing(app, c, all.grown(-12), tr("digite o nome do jogo", "type the name of the game"));
        else if (shown_.empty()) entrance_.piece(c, all.grown(14), turn::panel, [&](Canvas& on) { draw_nothing(app, on, all); });
        else {
            if (!narrow_ || !inside_) entrance_.piece(c, left.grown(14), turn::panel, [&](Canvas& on) { draw_list(app, on, left); });
            if (!narrow_ || inside_) entrance_.piece(c, right.grown(14), turn::pages, [&](Canvas& on) { draw_game(app, on, right); });
        }
        entrance_.piece(c, foot.grown(8), turn::actions, [&](Canvas& on) { draw_panel(app, on, foot), draw_foot(app, on, hints(app), foot, !search_.focused); });
        draw_opening(app, c, entrance_.time());
    }

private:
    enum class Show { All, Missing, Won, Boards, Count };
    enum class Part { All, Still, Live };

    const Game& chosen(App& app) const { return app.library.games()[size_t(shown_[size_t(at_)])]; }

    void focus(App& app, int to) { at_ = to, held_ = rested_ = 0, cell_ = 0, grid_scroll_ = 0, grid_roll_.reset(), focused_ = chosen(app).path, pick(app); }
    void leave(App& app) { inside_ = false, held_ = 0, app.mixer.sfx("back"); }

    // The ones being played first, by the last time.
    void fill(App& app) {
        changes_ = app.achievements.changes() + app.library.changes();
        const std::vector<Game>& games = app.library.games();
        std::vector<std::tuple<bool, int64_t, int>> order;
        for (int i = 0; i < int(games.size()); ++i)
            if (const auto count = app.achievements.count(games[size_t(i)])) order.push_back({count->won == 0, -app.play_log.of(games[size_t(i)]).last, i});
        std::sort(order.begin(), order.end());
        games_.clear();
        for (const auto& [_, when, i] : order) games_.push_back(i);
        const fs::path was = focused_;
        const int cell = cell_;
        const float scroll = scroll_, lit = lit_;
        filter(app);
        for (int i = 0; i < int(shown_.size()); ++i)
            if (games[size_t(shown_[size_t(i)])].path == was) at_ = i, focused_ = was, scroll_ = scroll, lit_ = lit, pick(app), cell_ = std::clamp(cell, 0, std::max(0, int(cells_.size()) - 1));
        if (cells_.empty()) inside_ = false;
    }

    void filter(App& app) {
        const std::string want = search_key(search_.query);
        shown_.clear();
        for (const int i : games_)
            if (search_key(app.library.games()[size_t(i)].name).find(want) != std::string::npos) shown_.push_back(i);
        at_ = 0, scroll_ = lit_ = 0, roll_.reset();
        if (shown_.empty()) cells_.clear(), inside_ = false;
        else focus(app, 0);
    }

    // The achievements shown, by their place in the set.
    void pick(App& app) {
        cells_.clear();
        const AchievementSet* set = app.achievements.set(chosen(app));
        if (show_ == Show::Boards && set && set->boards.empty()) show_ = Show::All;  // Of another game.
        for (int i = 0; set && show_ == Show::Boards && i < int(set->boards.size()); ++i) cells_.push_back(i);
        for (int i = 0; set && show_ != Show::Boards && i < int(set->all.size()); ++i)
            if (show_ == Show::All || set->all[size_t(i)].won == (show_ == Show::Won)) cells_.push_back(i);
        cell_ = std::clamp(cell_, 0, std::max(0, int(cells_.size()) - 1));
        if (cells_.empty()) inside_ = false;
    }

    void act_grid(App& app, Act a) {
        const int n = int(cells_.size()), column = cell_ % columns_;
        int to = cell_;
        if (a == Act::Left) {
            if (column == 0) return narrow_ ? void() : (inside_ = false, held_ = 0, app.mixer.sfx("nav"));
            to = cell_ - 1;
        } else if (a == Act::Right && column < columns_ - 1) to = cell_ + 1;
        else if (a == Act::Up) to = cell_ - columns_;
        // Down from above the last row, if it's shorter.
        else if (a == Act::Down) to = cell_ + columns_ < n || cell_ / columns_ == (n - 1) / columns_ ? cell_ + columns_ : n - 1;
        else if (a == Act::PrevPage || a == Act::NextPage) to = std::clamp(cell_ + (a == Act::NextPage ? 1 : -1) * columns_ * cells_seen_, 0, n - 1);
        if (to >= 0 && to < n && to != cell_) cell_ = to, held_ = 0, app.mixer.sfx("nav");
    }

    std::vector<Hint> hints(App& app) const {
        if (search_.focused) return search_.hints(app);
        if (!app.achievements.in()) return {{Act::Ok, tr("conectar", "connect")}};
        if (games_.empty()) return {};
        std::vector<Hint> out{{Act::Notices, tr("pesquisar", "search")}};
        if (shown_.empty()) return out;
        const Hint play{Act::Edit, tr("jogar", "play")}, view{Act::View, tr("filtrar", "filter")};
        if (inside_) return {view, play, {Act::Back, tr("voltar", "back")}};
        return {{Act::Ok, tr("abrir", "open")}, play, view, out[0]};
    }

    void draw_head(App& app, Canvas& c, const Rect& all) {
        const Theme& t = app.theme();
        const int up = app.player_bubble.above(), y = 12 - up;
        const bool in = app.achievements.in(), one = narrow_ && inside_;
        const std::string title = one ? chosen(app).name : tr("conquistas", "achievements");
        const std::string under = one ? chosen(app).system->name : std::to_string(games_.size()) + (games_.size() == 1 ? tr(" jogo", " game") : tr(" jogos", " games"));
        const std::string points = std::to_string(app.achievements.points()) + " pts";
        const int account = in ? narrow_ ? Canvas::text_width(points) + 18 : 196 : 0;
        const int most = all.w - (account ? account + 8 : 0) - 18;
        const Rect bar{all.x, y, 18 + std::min(most, std::max(Canvas::text_width(title), in ? Canvas::text_width(under) : 0)), 26};
        draw_panel(app, c, bar);
        c.text(bar.x + 9, bar.y + (in ? 6 : 11), ellipsis(title, most), t.text);
        if (in) c.text(bar.x + 9, bar.y + 15, ellipsis(under, most), t.dim);
        if (!in) return;
        const Rect mine{all.right() - account, y, account, 26};
        draw_panel(app, c, mine);
        if (narrow_) return c.text(mine.x + 9, mine.y + 11, points, trophy_color(app));
        draw_mask(c, mask::trophy, mine.x + 12, mine.y + 13, 1, trophy_color(app));
        const int room = mine.w - 23 - 9 - Canvas::text_width(points) - 8;
        c.text(mine.x + 23, mine.y + 6, "retroachievements", t.dim), c.text(mine.x + 23, mine.y + 15, ellipsis(app.achievements.name(), room), t.text);
        c.text(mine.right() - 9 - Canvas::text_width(points), mine.y + 15, points, trophy_color(app));
    }

    void draw_nothing(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        if (app.achievements.in()) {
            if (games_.empty() && app.achievements.busy()) return draw_loading(app, c, r.cx(), r.cy(), 9);
            return c.text_center(r.cx(), r.cy() - 2, games_.empty() ? tr("nenhum jogo com conquistas", "no games with achievements") : tr("nenhum jogo com esse nome", "no game by that name"), t.dim);
        }
        int y = r.cy() - 20;
        const std::vector<std::string> lines = wrap(tr("você precisa conectar o retroachievements", "you need to connect retroachievements"), r.w - 24);
        y -= 10 * (int(lines.size()) - 1);
        for (const std::string& line : lines) c.text_center(r.cx(), y, line, t.text), y += 10;
        const Rect b{r.cx() - 50, r.cy() - 2, 100, 20};
        draw_button(app, c, b, tr("conectar", "connect"), true), draw_focus(app, c, b.grown(2), app.look.key() + 2);
        app.spots.button(c, b, Act::Ok);
    }

    void draw_list(App& app, Canvas& c, const Rect& r, Part part = Part::All) {
        const Theme& t = app.theme();
        const bool live = part == Part::Live;
        if (!live) draw_panel(app, c, r);
        const Rect inside = r.grown(-2), rows{r.x + 8, r.y + 8, r.w - 16, r.h - 16};
        const int n = int(shown_.size());
        rows_seen_ = std::max(1, (rows.h + kRow - kRowH) / kRow);
        if (!live) roll_.area(app, c, rows, kRow, float(n * kRow - rows.h) / kRow, scroll_);
        if (!live) melt_.keep(c, inside);
        const Rect was = c.clip();
        c.set_clip(intersect(was, inside));
        for (int i = live ? at_ : std::max(0, int(scroll_)); i < (live ? at_ + 1 : n); ++i) {
            if (part == Part::Still && i == at_) continue;
            const Rect row{rows.x, rows.y + int(std::lround((float(i) - scroll_) * kRow)), rows.w, kRowH};
            if (row.y > inside.bottom()) break;
            const int index = shown_[size_t(i)];
            const Game& g = app.library.games()[size_t(index)];
            int at = at_;
            app.spots.pick(c, row, at, i, [this, i](App& app) { inside_ = false, focus(app, i); });
            const bool on = i == at_;
            c.fill_round(row, see_through(t.text, on ? 0.12f : 0.045f), 5);
            tiles_.draw(app, c, index, g.name, {row.x + 4, row.y + 4, 25, 25}, 4, 0, app.art.worn(ArtPlace::Library, g.path), app.art.crop(ArtPlace::Library, g.path));
            const AchievementCount count = app.achievements.count(g).value_or(AchievementCount{});
            const bool whole = count.whole();
            const std::string number = std::to_string(count.won) + "/" + std::to_string(count.of);
            const int width = Canvas::text_width(number), x = row.x + 36;
            draw_fitted(app, c, x, row.y + 6, row.right() - 6 - x, g.name, on ? t.text : mix(t.text, t.dim, 0.35f), on && !inside_ ? held_ : -1);
            draw_bar(app, c, {x, row.y + 21, row.right() - 62 - x, 3}, float(count.won) / float(std::max(1, count.of)), whole ? trophy_color(app) : app.look.accent);
            c.text(row.right() - 6 - width, row.y + 20, number, whole ? trophy_color(app) : t.dim);
            if (whole) draw_mask(c, mask::trophy, row.right() - 16 - width, row.y + 22, 1, trophy_color(app));
        }
        if (part != Part::Still && !inside_ && !search_.focused) draw_focus(app, c, {rows.x, rows.y + int(std::lround((lit_ - scroll_) * kRow)), rows.w, kRowH}, 5);
        c.set_clip(was);
        if (live) return;
        const int above = int(scroll_ * kRow), below = std::max(0, n * kRow - (kRow - kRowH) - rows.h - above);
        melt_.draw(c, above, below);
    }

    void draw_game(App& app, Canvas& c, const Rect& r, Part part = Part::All) {
        const Theme& t = app.theme();
        const Game& g = chosen(app);
        const AchievementSet* set = app.achievements.set(g);
        const Rect banner{r.x + 6, r.y + 6, r.w - 12, kBanner}, detail{r.x + 6, r.bottom() - 6 - kDetail, r.w - 12, kDetail}, grid{r.x + 10, banner.bottom() + 9, r.w - 20, detail.y - 7 - banner.bottom() - 9};
        if (part == Part::Live) {
            if (cells_.empty()) return;
            if (inside_) draw_focus(app, c, cell_at(grid, cell_).grown(rowed() ? 0 : 2), rowed() ? 5 : 6);
            if (rowed()) return draw_board(app, c, set->boards[size_t(cells_[size_t(cell_)])], detail);
            return draw_detail(app, c, set->all[size_t(cells_[size_t(cell_)])], detail);
        }
        draw_panel(app, c, r);
        const AchievementCount count = app.achievements.count(g).value_or(AchievementCount{});
        draw_banner(app, c, g, banner);
        const int room = banner.w - 20;
        const Font font = Canvas::text_width(g.name, Font::Big) <= room ? Font::Big : Font::Small;
        c.text(banner.x + 10, banner.y + (font == Font::Big ? 10 : 13), ellipsis(g.name, room, font), t.text, font);
        int x = banner.x + 10;
        x += draw_tag(c, x, banner.y + 27, g.system->tag, rgb(g.system->color)) + 5;
        const bool hard = app.achievement_rules().hardcore;
        x += draw_tag(c, x, banner.y + 27, hard ? "hardcore" : "casual", hard ? rgb(0xd99a10) : rgb(0x7f8ba0)) + 5;
        if (show_ != Show::All) draw_tag(c, x, banner.y + 27, show_ == Show::Boards ? tr("placares", "leaderboards") : show_ == Show::Won ? tr("ganhas", "earned") : tr("faltam", "missing"), app.look.accent);
        const std::string number = std::to_string(count.won) + "/" + std::to_string(count.of);
        const float earned = float(count.won) / float(std::max(1, count.of));
        c.text(banner.x + 10, banner.y + 46, number, trophy_color(app), Font::Big);
        std::string about = std::to_string(int(std::lround(earned * 100))) + "%";
        if (set && !set->all.empty()) about += "  //  " + std::to_string(set->points_won()) + tr(" de ", " of ") + std::to_string(set->points()) + " pts";
        const int from = banner.x + 18 + Canvas::text_width(number, Font::Big);
        c.text(from, banner.y + 51, ellipsis(about, banner.right() - 10 - from), t.text);
        draw_bar(app, c, {banner.x + 10, banner.y + 62, banner.w - 20, 4}, earned, trophy_color(app));

        if (cells_.empty()) {
            if (!set) return draw_loading(app, c, grid.cx(), (grid.y + detail.bottom()) / 2, 9);
            return c.text_center(grid.cx(), (grid.y + detail.bottom()) / 2, show_ == Show::Won ? tr("nenhuma ganha ainda", "none earned yet") : tr("nenhuma falta", "none missing"), t.dim);
        }
        draw_grid(app, c, *set, grid, part == Part::All);
        if (part != Part::All) return;
        if (rowed()) draw_board(app, c, set->boards[size_t(cells_[size_t(cell_)])], detail);
        else draw_detail(app, c, set->all[size_t(cells_[size_t(cell_)])], detail);
    }

    void draw_banner(App& app, Canvas& c, const Game& g, const Rect& r) {
        const Theme& t = app.theme();
        const auto art = g.banner.empty() ? nullptr : app.art.image(g.banner, kBannerPicture);
        if (art) {
            if (small_of_ != g.path || small_.w != r.w) small_ = cover_fit(*art, r.w, r.h, CoverRow::kBannerCrop), small_of_ = g.path;
            c.fine(art, small_, r, 5, 1, 0, 0, 1, CoverRow::kBannerCrop);
        } else c.fill_round(r, mix(t.panel, rgb(g.system->color), 0.3f), 5);
        const std::vector<int> key{r.w, r.h, app.settings.dark, int(t.back)};
        if (veil_of_ != key) {
            veil_of_ = key, veil_ = Image(r.w, r.h);
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x)
                    if (in_round(x, y, r.w, r.h, 5)) veil_.at(x, y) = see_through(t.back, std::clamp(0.9f - 0.9f * float(x) / float(r.w) + 0.35f * float(y) / float(r.h), 0.f, 0.92f));
        }
        c.blend(veil_, r.x, r.y);
    }

    bool rowed() const { return show_ == Show::Boards; }
    Rect cell_at(const Rect& grid, int i) const {
        if (rowed()) return {grid.x, grid.y + int(std::lround((float(i) - grid_scroll_) * kBoardRow)), grid.w, kBoardRow - 3};
        const int side = (grid.w - kGap * (columns_ - 1)) / columns_, pitch = side + kGap;
        return {grid.x + i % columns_ * pitch, grid.y + int(std::lround((float(i / columns_) - grid_scroll_) * float(pitch))), side, side};
    }
    void draw_grid(App& app, Canvas& c, const AchievementSet& set, const Rect& r, bool lit) {
        const int n = int(cells_.size());
        columns_ = rowed() ? 1 : std::max(1, (r.w + kGap) / (kCell + kGap));
        const int pitch = rowed() ? kBoardRow : (r.w - kGap * (columns_ - 1)) / columns_ + kGap, rows = (n + columns_ - 1) / columns_;
        cells_seen_ = std::max(1, (r.h + kGap) / pitch);
        grid_roll_.area(app, c, r, float(pitch), float(rows * pitch - kGap - r.h) / float(pitch), grid_scroll_);
        const Rect inside = r.grown(4);
        grid_melt_.keep(c, inside);
        const Rect was = c.clip();
        c.set_clip(intersect(was, inside));
        for (int i = std::max(0, int(grid_scroll_)) * columns_; i < n; ++i) {
            const Rect at = cell_at(r, i);
            if (at.y > inside.bottom()) break;
            int now = inside_ ? cell_ : -1;
            app.spots.pick(c, at, now, i, [this, i](App&) { inside_ = true, cell_ = i, held_ = 0; });
            if (rowed()) {
                const Leaderboard& b = set.boards[size_t(cells_[size_t(i)])];
                c.fill_round(at, see_through(app.theme().text, i == cell_ && inside_ ? 0.12f : 0.045f), 5);
                c.text(at.x + 8, at.y + 5, ellipsis(b.title, at.w - 16), app.theme().text), c.text(at.x + 8, at.y + 14, ellipsis(b.text, at.w - 16, Font::Thin), app.theme().dim, Font::Thin);
            } else draw_badge(app, c, at, set.all[size_t(cells_[size_t(i)])]);
            if (lit && i == cell_ && inside_) draw_focus(app, c, at.grown(rowed() ? 0 : 2), rowed() ? 5 : 6);
        }
        c.set_clip(was);
        const int above = int(grid_scroll_ * float(pitch)), below = std::max(0, rows * pitch - kGap - r.h - above);
        grid_melt_.draw(c, above, below);
    }

    // The best of a leaderboard and the player's own.
    void draw_board(App& app, Canvas& c, const Leaderboard& b, const Rect& r) {
        const Theme& t = app.theme();
        c.fill_round(r, see_through(t.text, 0.06f), 5);
        draw_place_icon(app, c, {r.x + 7, r.y + 7, 26, 26}, rgb(0xffc61a), icon::cup);
        const int x = r.x + 42, right = r.right() - 8;
        draw_fitted(app, c, x, r.y + 7, right - x, b.title, t.text, inside_ ? held_ : -1);
        const BoardTop* top = inside_ ? app.achievements.board(b.id) : nullptr;
        if (!top) return c.text(x, r.y + 20, inside_ ? "..." : "", t.dim);
        auto line = [&](int y, const std::string& name, const std::optional<BoardTop::Entry>& e, Color ink) {
            const std::string score = e ? e->score : "-", place = e ? std::to_string(e->rank) + "." : "";
            c.text(x, y, place, t.dim), c.text(right - Canvas::text_width(score), y, score, ink);
            const int from = x + (place.empty() ? 0 : std::max(22, Canvas::text_width(place) + 6));
            c.text(from, y, ellipsis(name, right - Canvas::text_width(score) - 8 - from), ink);
        };
        line(r.y + 18, top->best ? top->best->name : tr("ninguém ainda", "nobody yet"), top->best, t.text);
        line(r.y + 29, tr("você", "you"), top->mine, top->mine ? trophy_color(app) : t.dim);
    }

    void draw_detail(App& app, Canvas& c, const Achievement& a, const Rect& r) {
        const Theme& t = app.theme();
        c.fill_round(r, see_through(t.text, 0.06f), 5);
        draw_badge(app, c, {r.x + 5, r.y + 5, 30, 30}, a);
        const int x = r.x + 42;
        char rare[16];
        std::snprintf(rare, sizeof rare, "%.1f%%", double(a.rarity));
        if (portuguese()) std::replace(rare, rare + std::strlen(rare), '.', ',');
        const std::string points = std::to_string(a.points) + " pts", have = rare + std::string(tr(" tem", " have it"));
        const float held = inside_ ? held_ : -1;
        const int side = std::max(Canvas::text_width(points), narrow_ ? 0 : Canvas::text_width(have)) + 16;
        c.text(r.right() - 8 - Canvas::text_width(points), r.y + 7, points, trophy_color(app));
        if (!narrow_) c.text(r.right() - 8 - Canvas::text_width(have), r.y + 18, have, t.dim);
        draw_fitted(app, c, x, r.y + 7, r.right() - side - x, a.title, t.text, held);
        draw_fitted(app, c, x, r.y + 17, r.right() - (narrow_ ? 8 : side) - x, a.text, t.dim, held, Font::Thin);
        if (a.won || !a.of) return c.text(x, r.y + 29, a.won ? a.hardcore ? tr("ganha no hardcore", "earned in hardcore") : tr("ganha", "earned") : narrow_ ? have : "", a.won ? trophy_color(app) : t.dim);
        draw_bar(app, c, {x, r.y + 30, narrow_ ? 50 : 90, 3}, float(a.now) / float(a.of), app.look.accent);
        c.text(x + (narrow_ ? 56 : 96), r.y + 29, a.of == 100 ? std::to_string(a.now) + "%" : std::to_string(a.now) + "/" + std::to_string(a.of), t.dim);
    }

    Entrance entrance_;
    SearchField search_;
    Tiles tiles_;
    EdgeMelt melt_, grid_melt_;
    ListRoll roll_, grid_roll_;
    Show show_ = Show::All;
    std::vector<int> games_, shown_;  // Indexes in the library. shown_: after the search.
    std::vector<int> cells_;
    fs::path focused_;
    unsigned changes_ = 0;
    int at_ = 0, cell_ = 0, columns_ = 1, rows_seen_ = 1, cells_seen_ = 1;
    float scroll_ = 0, lit_ = 0, grid_scroll_ = 0, held_ = 0, rested_ = 0;
    bool inside_ = false, narrow_ = false, moves_ = false;  // inside_: the focus is on an achievement.
    Still back_;
    Spots::Kept back_spots_;
    Image small_, veil_;
    fs::path small_of_;
    std::vector<int> veil_of_;
};

}  // namespace

std::unique_ptr<Screen> make_achievements(App& app, const fs::path& focus) { return std::make_unique<AchievementsScreen>(app, focus); }

}  // namespace catui
