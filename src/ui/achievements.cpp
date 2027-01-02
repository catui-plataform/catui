// The achievements of the games in the library, in two pages: the games, then those of the chosen one.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <tuple>

#include "library/achievements.hpp"
#include "ui/entrance.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr int kBoardRow = 27;
constexpr int kRow = 40, kRowH = 36, kCell = 29, kGap = 5;
constexpr int kHead = 24, kGameHead = 32, kDetail = 34;
constexpr int kBar = 10;  // Room for the scroll bar at the right of a list.
constexpr float kRests = 0.25f;  // Before the achievements of a game are asked for.

class AchievementsScreen final : public Screen {
public:
    const char* name() const override { return "achievements"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool typing() const override { return search_.focused; }
    bool busy() const override { return search_.focused; }
    bool goes_back() const override { return search_.focused || !search_.query.empty() || inside_; }
    bool views() const override { return inside_; }
    Json place() const override { return Json(Json::Object{{"screen", "achievements"}, {"game", focused_.string()}}); }

    // With a game it opens on its page.
    AchievementsScreen(App& app, const fs::path& focus) : focused_(focus), opens_(!focus.empty()) { app.achievements.refresh(), fill(app), scroll_ = float(at_); }

    void reload(App& app) override { fill(app); }

    void act(App& app, Act a) override {
        opens_ = false;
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
        if (inside_) return act_grid(app, a);
        if (a == Act::Ok) return enter(app), app.mixer.sfx("ok");
        const int n = int(shown_.size()), page = list_columns_ * int(rows_seen_);
        int to = at_;
        if (a == Act::Left && at_ % list_columns_) --to;
        else if (a == Act::Right && at_ % list_columns_ < list_columns_ - 1) ++to;
        else if (a == Act::Up) to -= list_columns_;
        else if (a == Act::Down) to = below(at_, n, list_columns_);
        else if (a == Act::PrevPage || a == Act::NextPage) to = std::clamp(at_ + (a == Act::NextPage ? page : -page), 0, n - 1);
        if (to >= 0 && to < n && to != at_) focus(app, to), app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        held_ += float(dt), rested_ += float(dt);
        if (changes_ != app.achievements.changes() + app.library.changes()) fill(app);
        if (search_.update(app, dt)) filter(app);
        if (!shown_.empty() && (inside_ || rested_ >= kRests || !app.visible)) app.achievements.want(chosen(app));
        // Not for each one passed by.
        if (const AchievementSet* set = rowed() && inside_ && !cells_.empty() && held_ >= kRests ? app.achievements.set(chosen(app)) : nullptr)
            app.achievements.want_board(set->boards[size_t(cells_[size_t(cell_)])].id);
        const float scroll = scroll_, grid = grid_scroll_;
        const int line = at_ / list_columns_, row = cell_ / columns_;
        // Moves only if the row isn't all visible. seen counts the part of a row at the end too.
        auto show = [](float at, int row, float seen, int rows) { return std::min(std::clamp(at, std::max(0.f, float(row + 1) - seen), float(row)), std::max(0.f, float(rows) - seen)); };
        scroll_ = follow(scroll_, roll_.to(at_, show(scroll_, line, rows_seen_, (int(shown_.size()) + list_columns_ - 1) / list_columns_)), dt, 16);
        grid_scroll_ = follow(grid_scroll_, grid_roll_.to(cell_, show(grid_scroll_, row, cells_seen_, (int(cells_.size()) + columns_ - 1) / columns_)), dt, 16);
        const float lit = part_lit_;
        part_lit_ = follow(part_lit_, float(part_), dt, 16);
        moves_ = scroll != scroll_ || grid != grid_scroll_ || lit != part_lit_;
    }

    void draw(App& app, Canvas& c) override {
        const int side = c.w() < 440 || c.h() < 320 ? 8 : 16, top = c.h() < 320 ? 6 : 12, high = hints_height(app);
        narrow_ = c.w() < 440;
        const Rect foot{side + 8, c.h() - (c.h() < 320 ? 2 : 6) - high, c.w() - 2 * side - 16, high};
        const Rect head{side, top, c.w() - 2 * side, inside_ ? kGameHead : kHead}, main{side, head.bottom() + 4, head.w, foot.y - 2 - head.bottom() - 4};
        // At rest everything is kept but what is in focus.
        if (entrance_.done() && !moves_ && !search_.focused && !shown_.empty() && (!inside_ || app.achievements.set(chosen(app)))) {
            auto hash = [](const std::string& s) { return int(std::hash<std::string>{}(s)); };
            const Still::Key key{c.w(), c.h(), app.settings.dark, app.look.version, hash(app.settings.tint), portuguese(), app.input.using_gamepad(), app.input.touching(), hash(app.input.prompt(Act::Ok)),
                                 app.player_bubble.above(), at_, cell_, inside_, part_, int(show_), app.achievement_rules().hardcore, int(shown_.size()), hash(search_.query), int(changes_), int(app.achievements.badges()), int(app.art.arrived()), int(app.art.chosen()),
                                 int(scroll_ * kRow), int(grid_scroll_ * 256)};
            auto page = [&](Part part) { inside_ ? draw_game(app, c, main, part) : draw_list(app, c, main, part); };
            app.spots.still(back_, back_spots_, c, key, [&] { draw_pattern(app, c), draw_head(app, c, head), page(Part::Still), draw_foot(app, c, hints(app), foot); });
            page(Part::Live);
            return draw_opening(app, c, entrance_.time());
        }
        draw_pattern(app, c);
        entrance_.piece(c, {0, 0, c.w(), main.y - 2}, turn::player, [&](Canvas& on) { draw_head(app, on, head); });
        if (search_.on_screen(app)) draw_panel(app, c, main), search_.draw_typing(app, c, main.grown(-12), tr("digite o nome do jogo", "type the name of the game"));
        else entrance_.piece(c, main.grown(14), turn::panel, [&](Canvas& on) { shown_.empty() ? draw_nothing(app, on, main) : inside_ ? draw_game(app, on, main) : draw_list(app, on, main); });
        entrance_.piece(c, foot.grown(8), turn::actions, [&](Canvas& on) { draw_foot(app, on, hints(app), foot, !search_.focused); });
        draw_opening(app, c, entrance_.time());
    }

private:
    enum class Show { All, Missing, Won, Boards, Count };
    enum class Part { All, Still, Live };

    const Game& chosen(App& app) const { return app.library.games()[size_t(shown_[size_t(at_)])]; }

    void focus(App& app, int to) { at_ = to, held_ = rested_ = 0, focused_ = chosen(app).path; }
    void enter(App& app) { inside_ = true, opens_ = false, held_ = 0, show_ = Show::All, part_ = 0, part_lit_ = 0, top(), pick(app); }
    void leave(App& app) { inside_ = false, held_ = 0, app.mixer.sfx("back"); }
    // The main set and its subsets, each with its own count.
    int parts(App& app) const {
        const AchievementSet* set = app.achievements.set(chosen(app));
        return set ? int(set->parts.size()) : 0;
    }
    AchievementCount count_of(App& app) const {
        const AchievementSet* set = app.achievements.set(chosen(app));
        return set && part_ ? set->count(part_) : app.achievements.count(chosen(app)).value_or(AchievementCount{});
    }
    static std::string part_name(const AchievementSet::Part& p) { return p.title.empty() ? tr("principal", "main") : p.title; }
    bool boards(const AchievementSet* set) const { return set && std::any_of(set->boards.begin(), set->boards.end(), [&](const Leaderboard& b) { return b.part == part_; }); }
    void top() { cell_ = 0, grid_scroll_ = 0, grid_roll_.reset(); }
    // The place under `from`, or the last one if that row is shorter.
    static int below(int from, int n, int columns) { return from + columns < n || from / columns == (n - 1) / columns ? from + columns : n - 1; }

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
        const float scroll = scroll_, held = held_, rested = rested_;
        const bool inside = inside_ || opens_;
        filter(app);
        const auto it = std::find_if(shown_.begin(), shown_.end(), [&](int i) { return games[size_t(i)].path == was; });
        if (it == shown_.end()) return void(focused_ = opens_ ? was : focused_);  // It may come later.
        focus(app, int(it - shown_.begin())), scroll_ = scroll, held_ = held, rested_ = rested;
        if (inside && opens_) enter(app);
        else if (inside) inside_ = true, pick(app);
    }

    void filter(App& app) {
        const std::string want = search_key(search_.query);
        shown_.clear();
        for (const int i : games_)
            if (search_key(app.library.games()[size_t(i)].name).find(want) != std::string::npos) shown_.push_back(i);
        at_ = 0, scroll_ = 0, inside_ = false, roll_.reset();
        if (!shown_.empty()) focus(app, 0);
    }

    // The achievements shown, by their place in the set.
    void pick(App& app) {
        cells_.clear();
        const AchievementSet* set = app.achievements.set(chosen(app));
        part_ = std::clamp(part_, 0, std::max(0, parts(app) - 1));
        if (show_ == Show::Boards && set && !boards(set)) show_ = Show::All;  // Of another game.
        for (int i = 0; set && show_ == Show::Boards && i < int(set->boards.size()); ++i)
            if (set->boards[size_t(i)].part == part_) cells_.push_back(i);
        for (int i = 0; set && show_ != Show::Boards && i < int(set->all.size()); ++i)
            if (set->all[size_t(i)].part == part_ && (show_ == Show::All || set->all[size_t(i)].won == (show_ == Show::Won))) cells_.push_back(i);
        cell_ = std::clamp(cell_, 0, std::max(0, int(cells_.size()) - 1));
    }

    void act_grid(App& app, Act a) {
        if (a == Act::View) {
            const AchievementSet* set = app.achievements.set(chosen(app));
            show_ = Show((int(show_) + 1) % int(Show::Count));
            if (show_ == Show::Boards && !boards(set)) show_ = Show::All;
            return top(), pick(app), app.mixer.sfx("page");
        }
        if (const int all = parts(app); all > 1 && (a == Act::PrevPage || a == Act::NextPage)) {
            const int to = std::clamp(part_ + (a == Act::NextPage ? 1 : -1), 0, all - 1);
            return to == part_ ? void() : (part_ = to, held_ = 0, top(), pick(app), app.mixer.sfx("page"));
        }
        const int n = int(cells_.size()), column = cell_ % columns_;
        int to = cell_;
        if (a == Act::Left && column) --to;
        else if (a == Act::Right && column < columns_ - 1) ++to;
        else if (a == Act::Up) to -= columns_;
        else if (a == Act::Down) to = below(cell_, n, columns_);
        else if (a == Act::PrevPage || a == Act::NextPage) to = std::clamp(cell_ + (a == Act::NextPage ? 1 : -1) * columns_ * int(cells_seen_), 0, std::max(0, n - 1));
        if (to >= 0 && to < n && to != cell_) cell_ = to, held_ = 0, app.mixer.sfx("nav");
    }

    std::vector<Hint> hints(App& app) const {
        if (search_.focused) return search_.hints(app);
        if (!app.achievements.in()) return {{Act::Ok, tr("conectar", "connect")}};
        if (games_.empty()) return {};
        std::vector<Hint> out{{Act::Notices, tr("pesquisar", "search")}};
        if (shown_.empty()) return out;
        const Hint view{Act::View, tr("filtrar", "filter")};
        if (inside_) return {view, {Act::Back, tr("voltar", "back")}};
        return {{Act::Ok, tr("abrir", "open")}, out[0]};
    }

    void draw_head(App& app, Canvas& c, const Rect& at) {
        const Theme& t = app.theme();
        const Rect r = at.moved(0, -app.player_bubble.above());
        draw_panel(app, c, r);
        if (inside_) return draw_game_head(app, c, r);
        const std::string title = tr("conquistas", "achievements"), points = std::to_string(app.achievements.points()) + " pts";
        const int mid = r.y + 10, x = r.x + 10 + Canvas::text_width(title) + 12;
        c.text(r.x + 10, mid, title, t.text);
        if (!app.achievements.in()) return;
        const int right = r.right() - 10 - Canvas::text_width(points);
        c.text(right, mid, points, trophy_color(app));
        if (search_.focused || !search_.query.empty()) {
            const int key = key_width(app, Act::Notices), from = std::max(x, narrow_ ? x : right - 12 - 220);
            return search_.draw(app, c, {from, r.y + 3, key, 18}, {from + key + 5, r.y + 3, right - 12 - from - key - 5, 18}, shown_.size(), Act::Notices);
        }
        const std::string count = std::to_string(games_.size()) + (games_.size() == 1 ? tr(" jogo", " game") : tr(" jogos", " games"));
        if (x + Canvas::text_width(count) < right - 8) c.text(x, mid, count, t.dim);
    }

    void draw_game_head(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const int index = shown_[size_t(at_)];
        const Game& g = chosen(app);
        const AchievementSet* set = app.achievements.set(g);
        const AchievementCount count = count_of(app);
        tiles_.draw(app, c, index, g.name, {r.x + 4, r.y + 4, 24, 24}, 4, 0, app.art.worn(ArtPlace::Library, g.path), app.art.crop(ArtPlace::Library, g.path));
        const std::string number = std::to_string(count.won) + "/" + std::to_string(count.of);
        const float earned = float(count.won) / float(std::max(1, count.of));
        int right = r.right() - 10;
        if (!narrow_) {  // The console over the points.
            const bool hard = app.achievement_rules().hardcore, known = set && !set->all.empty();
            const std::string mine = known ? std::to_string(set->points_won(part_)) : "", all = known ? "/" + std::to_string(set->points(part_)) + " pts" : "";
            const int tag = tag_width(g.system->tag), mode = hard ? tag_width("hardcore") + 4 : 0, points = Canvas::text_width(mine + all);
            draw_tag(c, right - tag, r.y + 6, g.system->tag, rgb(g.system->color));
            if (hard) draw_tag(c, right - tag - mode, r.y + 6, "hardcore", rgb(0xd99a10));
            c.text(right - points, r.y + 20, mine, trophy_color(app)), c.text(right - Canvas::text_width(all), r.y + 20, all, t.dim);
            right -= std::max({tag + mode, points, 70}) + 12;
            c.fill({right, r.y + 7, 1, r.h - 14}, mix(t.panel, t.text, 0.16f));
            right -= 12;
        }
        const Font font = narrow_ ? Font::Small : Font::Big;
        right -= Canvas::text_width(number, font);
        c.text(right, narrow_ ? r.y + 7 : r.y + 11, number, trophy_color(app), font);
        const int x = r.x + 36, name_to = right - 12;
        const std::string show = show_ == Show::All ? "" : show_ == Show::Boards ? tr("placares", "leaderboards") : show_ == Show::Won ? tr("ganhas", "earned") : tr("faltam", "missing");
        const std::string name = ellipsis(g.name, name_to - x - (show.empty() ? 0 : tag_width(show) + 8));
        c.text(x, r.y + 7, name, t.text);
        if (!show.empty()) draw_tag(c, x + Canvas::text_width(name) + 8, r.y + 5, show, app.look.accent);
        draw_bar(app, c, {x, r.y + 20, (narrow_ ? r.right() - 10 : name_to) - x, 3}, earned, trophy_color(app));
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

    // at: how far it was scrolled, of: everything in the list, both in pixels.
    static void draw_scroll(App& app, Canvas& c, const Rect& seen, float at, int of) {
        if (of <= seen.h) return;
        const Theme& t = app.theme();
        const Rect bar{seen.right() + kBar - 4, seen.y, 3, seen.h};
        const int h = std::max(12, bar.h * seen.h / of);
        c.fill_round(bar, mix(t.panel, t.text, 0.1f), 1);
        c.fill_round({bar.x, bar.y + int(std::lround(std::clamp(at / float(of - seen.h), 0.f, 1.f) * float(bar.h - h))), bar.w, h}, mix(t.panel, t.text, 0.55f), 1);
    }

    void draw_list(App& app, Canvas& c, const Rect& r, Part part = Part::All) {
        const Theme& t = app.theme();
        const bool live = part == Part::Live;
        const int n = int(shown_.size());
        list_columns_ = std::clamp((r.w - 16 - kBar + 8) / 248, 1, 3);
        const int lines = (n + list_columns_ - 1) / list_columns_, all = lines * kRow - (kRow - kRowH);
        const Rect rows{r.x + 8, r.y + 8, r.w - 16 - (all > r.h - 16 ? kBar : 0), r.h - 16}, inside{r.x + 2, r.y + 2, rows.right() + 4 - r.x - 2, r.h - 4};
        const int w = (rows.w - 8 * (list_columns_ - 1)) / list_columns_;
        rows_seen_ = std::max(1.f, float(rows.h + kRow - kRowH) / kRow);
        if (!live) {
            draw_panel(app, c, r);
            draw_scroll(app, c, rows, scroll_ * kRow, all);
            roll_.area(app, c, rows, kRow, float(all - rows.h) / kRow, scroll_);
            melt_.keep(c, inside);
        }
        const Rect was = c.clip();
        c.set_clip(intersect(was, inside));
        for (int i = live ? at_ : std::max(0, int(scroll_)) * list_columns_; i < (live ? at_ + 1 : n); ++i) {
            if (part == Part::Still && i == at_) continue;
            const Rect row{rows.x + i % list_columns_ * (w + 8), rows.y + int(std::lround((float(i / list_columns_) - scroll_) * kRow)), w, kRowH};
            if (row.y > inside.bottom()) break;
            const int index = shown_[size_t(i)];
            const Game& g = app.library.games()[size_t(index)];
            app.spots.add(c, row, [this, i](App& app) {
                if (i != at_) focus(app, i), app.mixer.sfx("nav");
            });
            const bool on = i == at_;
            c.fill_round(row, see_through(t.text, on ? 0.12f : 0.045f), 5);
            tiles_.draw(app, c, index, g.name, {row.x + 4, row.y + 4, 28, 28}, 4, 0, app.art.worn(ArtPlace::Library, g.path), app.art.crop(ArtPlace::Library, g.path));
            const AchievementCount count = app.achievements.count(g).value_or(AchievementCount{});
            const bool whole = count.whole();
            const std::string number = std::to_string(count.won) + "/" + std::to_string(count.of);
            const int width = Canvas::text_width(number), x = row.x + 40;
            draw_fitted(app, c, x, row.y + 8, row.right() - 8 - x, g.name, on ? t.text : mix(t.text, t.dim, 0.35f), on ? held_ : -1);
            draw_bar(app, c, {x, row.y + 23, row.right() - 64 - x, 3}, float(count.won) / float(std::max(1, count.of)), whole ? trophy_color(app) : app.look.accent);
            c.text(row.right() - 8 - width, row.y + 22, number, whole ? trophy_color(app) : t.dim);
            if (whole) draw_mask(c, mask::trophy, row.right() - 18 - width, row.y + 24, 1, trophy_color(app));
            if (on && !search_.focused) draw_focus(app, c, row, 5);
        }
        c.set_clip(was);
        if (live) return;
        const int above = int(scroll_ * kRow);
        melt_.draw(c, above, std::max(0, all - rows.h - above));
    }

    void draw_game(App& app, Canvas& c, const Rect& r, Part part = Part::All) {
        const AchievementSet* set = app.achievements.set(chosen(app));
        const Rect detail{r.x + 6, r.bottom() - 6 - kDetail, r.w - 12, kDetail};
        const int all = parts(app), tabs = all > 1 ? kPageTabs + 8 : 0;
        Rect grid{r.x + 10, r.y + 9 + tabs, r.w - 20 - kBar, detail.y - 6 - r.y - 9 - tabs};
        columns_ = rowed() ? 1 : std::max(1, (grid.w + kGap) / (kCell + kGap));
        if ((int(cells_.size()) + columns_ - 1) / columns_ * pitch() - kGap <= grid.h) grid.w += kBar;  // No scroll bar.
        if (part != Part::Live) {
            draw_panel(app, c, r);
            if (!set) return draw_loading(app, c, r.cx(), r.cy(), 9);
            if (tabs) {
                std::vector<PageTab> names;
                for (int i = 0; i < all; ++i) {
                    const AchievementCount n = set->count(i);
                    names.push_back({i ? mask::layers : mask::trophy, part_name(set->parts[size_t(i)]) + (n.of ? " " + std::to_string(n.won) + "/" + std::to_string(n.of) : "")});
                }
                draw_page_tabs(app, c, {r.x + 8, r.y + 7, std::min(r.w - 16, 60 + 190 * all), kPageTabs}, names, part_, part_lit_);
            }
            if (cells_.empty()) return c.text_center(r.cx(), r.cy() - 2, show_ == Show::Won ? tr("nenhuma ganha ainda", "none earned yet") : tr("nenhuma falta", "none missing"), app.theme().dim);
            draw_grid(app, c, *set, grid);
        }
        if (part == Part::Still || cells_.empty()) return;
        const int chosen = cells_[size_t(cell_)];
        const Rect was = c.clip(), at = cell_at(grid, cell_);
        c.set_clip(intersect(was, grid.grown(4)));
        draw_focus(app, c, at.grown(rowed() ? 0 : 2), rowed() ? 5 : 6);
        c.set_clip(was);
        rowed() ? draw_board(app, c, set->boards[size_t(chosen)], detail) : draw_detail(app, c, set->all[size_t(chosen)], detail);
    }

    bool rowed() const { return show_ == Show::Boards; }
    int pitch() const { return rowed() ? kBoardRow : kCell + kGap; }
    Rect cell_at(const Rect& grid, int i) const {
        if (rowed()) return {grid.x, grid.y + int(std::lround((float(i) - grid_scroll_) * kBoardRow)), grid.w, kBoardRow - 3};
        const int apart = columns_ > 1 ? (i % columns_ * (grid.w - kCell) + (columns_ - 1) / 2) / (columns_ - 1) : 0;  // Reaching both sides.
        return {grid.x + apart, grid.y + int(std::lround((float(i / columns_) - grid_scroll_) * float(kCell + kGap))), kCell, kCell};
    }
    void draw_grid(App& app, Canvas& c, const AchievementSet& set, const Rect& r) {
        const int n = int(cells_.size());
        const int pitch = this->pitch(), rows = (n + columns_ - 1) / columns_;
        cells_seen_ = std::max(1.f, float(r.h + kGap) / float(pitch));
        draw_scroll(app, c, r, grid_scroll_ * float(pitch), rows * pitch - kGap);
        grid_roll_.area(app, c, r, float(pitch), float(rows * pitch - kGap - r.h) / float(pitch), grid_scroll_);
        const Rect inside = r.grown(4);
        grid_melt_.keep(c, inside);
        const Rect was = c.clip();
        c.set_clip(intersect(was, inside));
        for (int i = std::max(0, int(grid_scroll_)) * columns_; i < n; ++i) {
            const Rect at = cell_at(r, i);
            if (at.y > inside.bottom()) break;
            app.spots.add(c, at, [this, i](App& app) {
                if (i != cell_) cell_ = i, held_ = 0, app.mixer.sfx("nav");
            });
            if (rowed()) {
                const Leaderboard& b = set.boards[size_t(cells_[size_t(i)])];
                c.fill_round(at, see_through(app.theme().text, i == cell_ ? 0.12f : 0.045f), 5);
                c.text(at.x + 8, at.y + 5, ellipsis(b.title, at.w - 16), app.theme().text), c.text(at.x + 8, at.y + 14, ellipsis(b.text, at.w - 16, Font::Thin), app.theme().dim, Font::Thin);
            } else draw_badge(app, c, at, set.all[size_t(cells_[size_t(i)])]);
        }
        c.set_clip(was);
        const int above = int(grid_scroll_ * float(pitch)), below = std::max(0, rows * pitch - kGap - r.h - above);
        grid_melt_.draw(c, above, below);
    }

    // The best of a leaderboard and the player's own.
    void draw_board(App& app, Canvas& c, const Leaderboard& b, const Rect& r) {
        const Theme& t = app.theme();
        c.fill_round(r, see_through(t.text, 0.06f), 5);
        draw_place_icon(app, c, {r.x + 4, r.y + 4, 26, 26}, rgb(0xffc61a), icon::cup);
        const int x = r.x + 38, right = r.right() - 8;
        const BoardTop* top = app.achievements.board(b.id);
        if (!top) return c.text(x, r.y + 14, "...", t.dim);
        auto line = [&](int y, const std::string& name, const std::optional<BoardTop::Entry>& e, Color ink) {
            const std::string score = e ? e->score : "-", place = e ? std::to_string(e->rank) + "." : "";
            c.text(x, y, place, t.dim), c.text(right - Canvas::text_width(score), y, score, ink);
            const int from = x + (place.empty() ? 0 : std::max(22, Canvas::text_width(place) + 6));
            c.text(from, y, ellipsis(name, right - Canvas::text_width(score) - 8 - from), ink);
        };
        line(r.y + 8, top->best ? top->best->name : tr("ninguém ainda", "nobody yet"), top->best, t.text);
        line(r.y + 20, tr("você", "you"), top->mine, top->mine ? trophy_color(app) : t.dim);
    }

    void draw_detail(App& app, Canvas& c, const Achievement& a, const Rect& r) {
        const Theme& t = app.theme();
        c.fill_round(r, see_through(t.text, 0.06f), 5);
        draw_badge(app, c, {r.x + 4, r.y + 4, 26, 26}, a);
        const int x = r.x + 38, right = r.right() - 8;
        char rare[16];
        std::snprintf(rare, sizeof rare, "%.1f%%", double(a.rarity));
        if (portuguese()) std::replace(rare, rare + std::strlen(rare), '.', ',');
        const bool going = !a.won && a.of;
        const std::string points = std::to_string(a.points) + " pts", have = rare + std::string(tr(" tem", " have it"));
        const std::string part = !going ? "" : a.of == 100 ? std::to_string(a.now) + "%" : std::to_string(a.now) + "/" + std::to_string(a.of);
        c.text(right - Canvas::text_width(points), r.y + 8, points, trophy_color(app));
        if (!narrow_) c.text(right - Canvas::text_width(have), r.y + 20, have, t.dim);
        int to = right - std::max(Canvas::text_width(points), narrow_ ? 0 : Canvas::text_width(have)) - 14;
        if (going) {
            const int w = std::max(narrow_ ? 0 : 70, Canvas::text_width(part));
            c.text(to - Canvas::text_width(part), r.y + 8, part, t.text);
            if (!narrow_) draw_bar(app, c, {to - w, r.y + 21, w, 3}, float(a.now) / float(a.of), app.look.accent);
            to -= w + 14;
        }
        draw_fitted(app, c, x, r.y + 8, to - x, a.title, t.text, held_), draw_fitted(app, c, x, r.y + 20, (narrow_ ? right : to) - x, a.text, t.dim, held_, Font::Thin);
    }

    Entrance entrance_;
    SearchField search_;
    Tiles tiles_;
    EdgeMelt melt_, grid_melt_;
    ListRoll roll_, grid_roll_;
    Show show_ = Show::All;
    int part_ = 0;  // The set shown, in AchievementSet::parts.
    float part_lit_ = 0;
    std::vector<int> games_, shown_;  // Indexes in the library. shown_: after the search.
    std::vector<int> cells_;
    fs::path focused_;
    unsigned changes_ = 0;
    int at_ = 0, cell_ = 0, columns_ = 1, list_columns_ = 1;
    float rows_seen_ = 1, cells_seen_ = 1;
    float scroll_ = 0, grid_scroll_ = 0, held_ = 0, rested_ = 0;
    bool inside_ = false, narrow_ = false, moves_ = false;  // inside_: the page of a game.
    bool opens_ = false;  // The page of focused_ has to be opened once it's known.
    Still back_;
    Spots::Kept back_spots_;
};

}  // namespace

std::unique_ptr<Screen> make_achievements(App& app, const fs::path& focus) { return std::make_unique<AchievementsScreen>(app, focus); }

}  // namespace catui
