// Home screen: pages of tiles arranged by the player (HomeLayout). ProfilePage is a variant with a
// single page below the profile header, which is view-only until it's edited.
#include <algorithm>
#include <array>
#include <cmath>

#include "library/home_layout.hpp"
#include "ui/achievements_tile.hpp"
#include "ui/add_home.hpp"
#include "ui/collection_edit.hpp"
#include "ui/media_edit.hpp"
#include "ui/shelf.hpp"
#include "ui/casino.hpp"
#include "ui/badge.hpp"
#include "ui/bubble.hpp"
#include "ui/friends_playing.hpp"
#include "ui/game_edit.hpp"
#include "ui/tiles.hpp"
#include "ui/profile_edit.hpp"
#include "ui/words.hpp"

namespace catui {
namespace {

constexpr int kColumns = HomeLayout::kColumns, kRows = HomeLayout::kRows, kGap = 5;
// Pages side by side (Settings::home_peek): the gap between their panels, and what is left for the ones beside.
constexpr int kBeside = 8, kPeek = 44;

class Home : public Screen {
public:
    const char* name() const override { return "home"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool player() const override { return true; }
    bool busy() const override {
        return launching_.running() || game_edit_.is_open() || add_home_.is_open() || media_edit_.is_open() || collection_edit_.is_open() || shelf_.is_open() || words_edit_.is_open() ||
               moving_ || edit_.is_open();
    }
    bool goes_back() const override { return busy(); }
    bool views() const override { return game_edit_.is_open() || media_edit_.is_open(); }
    bool typing() const override { return game_edit_.typing() || add_home_.typing() || media_edit_.typing() || collection_edit_.typing() || words_edit_.is_open(); }
    Json place() const override { return Json(Json::Object{{"screen", "home"}, {"page", page_}, {"x", at_.x}, {"y", at_.y}}); }
    Home(App& app, const fs::path& focus, const Json& place = {}, bool page = false) : layout_(page) {
        reload(app);
        if (int t = focus.empty() ? -1 : layout_.find(focus); t >= 0) focus_on(t);
        else if (place.has("page")) {
            page_ = std::clamp(int(place["page"].as_int()), 0, layout_.pages() - 1);
            at_ = {std::clamp(int(place["x"].as_int()), 0, kColumns - 1), std::clamp(int(place["y"].as_int()), 0, kRows - 1)};
        }
        slide_ = float(page_);
    }

    void act(App& app, Act a) override {
        if (launching_.running()) return;
        scene_.drop();
        if (game_edit_.is_open()) return game_edit_.act(app, a);
        if (add_home_.is_open()) return add_home_.act(app, a);
        if (media_edit_.is_open()) return media_edit_.act(app, a);
        if (words_edit_.is_open()) return words_edit_.act(app, a);
        if (collection_edit_.is_open()) return collection_edit_.act(app, a);
        if (shelf_.is_open()) return shelf_.act(app, a);
        if (moving_) return act_moving(app, a);
        if (Menu* open = open_menu()) {
            if (a != Act::Menu && a != Act::Back && !(a == Act::Edit && open == &edit_)) {
                open->act(app, a);
                if (edit_.index() != kRemoveItem) removing_ = false;
                return;
            }
            if (a == Act::Back && open->back()) return app.mixer.sfx("back");
            open->close();
            if (open == &edit_) layout_.save();
            if (a != Act::Menu || open != &edit_) return app.mixer.sfx("back");
        }
        // after a press outside the tiles the first button only brings the focus back
        if (away_ && ((a >= Act::Up && a <= Act::Right) || a == Act::Ok || a == Act::Edit)) return away_ = false, app.mixer.sfx("nav");
        const int tile = focused();
        // Some TV remotes have no menu button, or the system keeps it.
        if (a == Act::Menu || (a == Act::Back && app.input.remote())) app.dock.open(app);
        else if (a == Act::PrevPage || a == Act::NextPage) turn(app, a == Act::NextPage ? 1 : -1, at_.y);
        else if (a >= Act::Up && a <= Act::Right) go(app, a);
        else if (a == Act::Edit && tile >= 0) open_edit(app);
        else if (a == Act::Ok && tile < 0) open_add(app);
        else if (a == Act::Ok) choose(app, tile);
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        if (social()) friends_.update(app, dt);
        pull(app);
        if (!pulling_) slide_ += (float(page_) - slide_) * (1 - std::exp(-14 * float(dt)));
        if (!pulling_ && std::fabs(slide_ - float(page_)) < 0.002f) slide_ = float(page_);
        fade(glow_, lights(), dt, lights() ? 9 : 16), fade(left_.glow, false, dt, 16), fade(room_.amount, !away_, dt, 9);
        for (Glide& g : glide_) g.x = follow(g.x, 0, dt, 18), g.y = follow(g.y, 0, dt, 18), g.w = follow(g.w, 0, dt, 18), g.h = follow(g.h, 0, dt, 18);
        light_x_ = lit_set_ ? follow(light_x_, float(focus_rect().right()), dt, 22) : float(focus_rect().right());
        if (const Rect f = focus_rect(); !lit_set_ || moving_) lit_ = {float(f.x), float(f.y), float(f.w), float(f.h)}, lit_set_ = unit_ > 0 && !away_;  // it comes back in place, without gliding from the last tile
        else lit_ = {follow(lit_.x, float(f.x), dt, 22), follow(lit_.y, float(f.y), dt, 22), follow(lit_.w, float(f.w), dt, 22), follow(lit_.h, float(f.h), dt, 22)};
        cross_edge(app, dt);
        const int tile = focused();
        come_closer(near_, arranging() && lights() ? tile : -1, dt);
        room_.update(app, game_of(app, tile), dt);
        const bool named = arranging() && lights() && tile >= 0 && !is_words(tile) && !is_divider(tile) && !open_menu() && !launching_.running() && !game_edit_.is_seen() && !add_home_.is_seen() && !media_edit_.is_seen() &&
                           !collection_edit_.is_seen() && !shelf_.is_seen();
        bubble_.update(app, named ? ellipsis(name_of(app, layout_.tiles()[size_t(tile)]), 190) : "", focus_rect().moved(0, moving_ ? -6 : 0), dt);
        bubble_.slide(slid(page_));
        edit_.update(dt), add_home_.update(app, dt), game_edit_.update(app, dt), media_edit_.update(app, dt), words_edit_.update(app, dt), collection_edit_.update(app, dt);
        shelf_.update(app, dt);
        pages_away_ = std::clamp(pages_away_ + float(dt) / (shelf_.is_open() ? 0.18f : -0.32f), 0.f, 1.f);
        if (back_to_shelf_ >= 0 && !collection_edit_.is_open()) {
            const int tile = std::exchange(back_to_shelf_, -1);
            if (tile < int(layout_.tiles().size()) && is_collection(tile)) open_shelf(app, tile, collection_edit_.disc(), true);
        }
        if (game_edit_.take_changed()) tiles_.clear(), scene_.drop();
        // Keep it clear of the button hints.
        const int floor = hints_bottom_ > 0 ? hints_bottom_ - hints_height(app) : app.canvas.h();
        if (edit_.is_seen()) edit_.aim(glided(focused(), focus_rect()).moved(slid(page_), 0), app.canvas.w(), floor, dt, clock_rect(app, app.canvas.w() - margin(app.canvas)).bottom() + 2);
        if (app.visible && !launching_.running() && app.library.make_covers()) tiles_.clear(), scene_.drop();
        if (art_changes_ != app.library.art_changes()) art_changes_ = app.library.art_changes(), tiles_.clear(), scene_.drop();
        if (arrived_ != app.art.arrived()) arrived_ = app.art.arrived(), scene_.drop();
        arrival_.update(app, dt);
        launching_.update(app, dt);
        if (std::any_of(layout_.tiles().begin(), layout_.tiles().end(), [](const Tile& t) { return t.is_achievements(); }) && earned_.update(app)) scene_.drop();
        for (int i = 0; i < int(casinos_.size()); ++i)
            if (is_casino(i)) casinos_[size_t(i)].update(app, dt, i == tile && !away_ && !open_menu() && !launching_.running() ? i : -1, won(app));
    }

    // The pages beside this one, so turning to them doesn't wait for their images.
    void prepare(App& app) {
        const std::array now{page_, unit_, int(app.art.loaded()), int(app.art.chosen())};
        if (!entrance_.done() || slide_ != float(page_) || now == prepared_) return;
        prepared_ = now;
        for (int p = std::max(0, page_ - 1); p <= std::min(layout_.pages() - 1, page_ + 1); ++p)
            for (const Spot& s : spots(p))
                if (s.tile >= 0)
                    if (const Tile& t = layout_.tiles()[size_t(s.tile)]; !t.is_media()) tiles_.prepare(app, t.game, rect(s.at), t.art, t.crop);
    }

    void draw(App& app, Canvas& c) override {
        draw_home(app, c);
        prepare(app);
        add_home_.draw(app, c);
        game_edit_.draw(app, c);
        media_edit_.draw(app, c);
        words_edit_.draw(app, c);
        shelf_.draw(app, c, panel_, hints_right_, hints_bottom_);
        collection_edit_.draw(app, c, hints_right_, hints_bottom_);
    }

    void reload(App& app) override {
        layout_.load(app.library);
        for (int p = 0; p < layout_.pages(); ++p)
            for (const Spot& s : spots((page_ + p) % layout_.pages()))
                if (s.tile >= 0) {
                    const Tile& t = layout_.tiles()[size_t(s.tile)];
                    for (const fs::path& f : t.media.files)
                        if (is_picture(f)) app.art.ahead(f);
                    if (t.is_media()) continue;
                    app.art.ahead(t.game >= 0 ? app.library.games()[size_t(t.game)].wears(t.art) : t.picture());
                }
        still();
        tiles_.clear(), scene_.drop(), prepared_ = {};
        page_ = std::min(page_, layout_.pages() - 1);
    }

protected:
    // Customized by ProfilePage. arranging: tiles can be focused and empty cells are visible.
    virtual bool arranging() const { return true; }
    virtual bool social() const { return true; }  // Shows who is playing each game.
    virtual void choose(App& app, int tile) {
        if (is_media(tile)) open_media(app, tile);
        else if (is_words(tile)) open_words(app, tile);
        else if (is_divider(tile)) open_edit(app);
        else if (is_collection(tile)) open_shelf(app, tile);
        else if (is_achievements(tile)) open_achievements(app);
        else if (is_casino(tile)) casinos_[size_t(tile)].act(app, Act::Ok, tile, won(app));
        else
            launching_.start(app, game_of(app, tile), focus_rect(), std::min(app.look.tile(), unit_ / 3), layout_.tiles()[size_t(tile)].art, layout_.tiles()[size_t(tile)].crop), scene_.drop();
    }
    virtual Still::Key room_key(App& app, const Canvas& c, int light) { return room_.key(app, c, panel_, light); }
    virtual void draw_room(App& app, Canvas& c, int light) {
        room_.draw(app, c, panel_, light, entrance_, !peeks_);
        if (peeks_) each_page(c, [&](int, int dx) {
            const Rect panel = panel_.moved(dx, 0);
            entrance_.piece(c, panel.grown(14), turn::panel, [&](Canvas& on) { draw_panel(app, on, panel); });
        });
    }
    void light_backdrop(App& app, const Canvas& c) override { settle(app, c), room_.light_waves(app, {int(lit_.x), int(lit_.y), int(lit_.w), int(lit_.h)}, entrance_); }
    virtual void draw_around(App& app, Canvas& c) {
        const int right = c.w() - margin(c);
        entrance_.piece(c, clock_rect(app, right).grown(14), turn::clock, [&](Canvas& on) { draw_clock(app, on, right); });
        draw_foot(app, c, c.h() - 18);
        // When the dock is open, the app draws the player bubble instead. Skip it during the
        // opening animation, so it isn't blurred twice.
        const bool here = !app.dock.is_seen();
        if (here && launching_.running()) app.player_bubble.draw(app, c);
        launching_.draw(app, c);
        draw_opening(app, c, entrance_.time());
        if (here && !launching_.running()) app.player_bubble.draw(app, c);
    }

    struct Spot {  // tile is -1 for an empty cell.
        Cells at;
        int tile;
    };

    void still() {
        glide_.assign(layout_.tiles().size(), Glide{});
        near_.assign(layout_.tiles().size(), 0.f);
        // keep the images, or tiles flash after a rescan
        showing_.resize(layout_.tiles().size());
        for (MediaShown& s : showing_) s.owner_of.clear();
        // Machines keep their state when other tiles change.
        casinos_.resize(layout_.tiles().size());
    }
    bool is_still() const {
        return slide_ == float(page_) && room_.amount == float(!away_) && only_focus_moves(near_, focused()) && !launching_.running() &&
               std::all_of(glide_.begin(), glide_.end(), [](const Glide& g) { return g.still(); });
    }
    int focused() const { return layout_.at(page_, at_.x, at_.y); }
    Cells focus_cells() const { return focused() < 0 ? Cells{at_.x, at_.y} : layout_.tiles()[size_t(focused())].at; }
    void focus_on(int tile) {
        const Tile& t = layout_.tiles()[size_t(tile)];
        page_ = t.page, at_ = {t.at.x, t.at.y};
    }
    std::vector<Spot> spots(int page) const {
        std::vector<Spot> out;
        for (size_t i = 0; i < layout_.tiles().size(); ++i)
            if (layout_.tiles()[i].page == page) out.push_back({layout_.tiles()[i].at, int(i)});
        const size_t tiles = out.size();
        for (int y = 0; y < kRows; ++y)
            for (int x = 0; x < kColumns; ++x) {
                Cells one{x, y};
                if (std::none_of(out.begin(), out.begin() + long(tiles), [&](const Spot& s) { return s.at.touches(one); })) out.push_back({one, -1});
            }
        return out;
    }

    virtual bool arrange(const Canvas& c) {
        // With a large interface scale, use some of the space around the panel, or the tiles would shrink.
        const int missing = std::max(0, Screen::kLines - c.h());
        const int around = c.w() < 440 ? 6 : missing > 20 || peeks_ ? 12 : 18;
        int unit = std::min((c.w() - 2 * around - (c.w() < 440 ? 8 : peeks_ ? 2 * kPeek : 40) + kGap) / kColumns, (c.h() - 160 + missing * 3 / 10 + kGap) / kRows) - kGap;
        unit = std::clamp(unit, 8, 110);
        return put_grid(c.w() / 2, c.h() / 2, unit, around);
    }
    bool put_grid(int cx, int cy, int unit, int around) {
        int w = kColumns * (unit + kGap) - kGap, h = kRows * (unit + kGap) - kGap;
        Rect grid{cx - w / 2, cy - h / 2, w, h};
        bool changed = unit != unit_ || grid.x != grid_.x || grid.y != grid_.y;
        unit_ = unit, grid_ = grid;
        panel_ = grid_.grown(around);
        if (changed) tiles_.clear();
        return changed;
    }
    Rect rect(const Cells& c) const {
        int s = unit_ + kGap;
        return {grid_.x + c.x * s, grid_.y + c.y * s, c.w * s - kGap, c.h * s - kGap};
    }
    Rect focus_rect() const { return rect(focus_cells()); }
    Rect glided(int tile, const Rect& r) const {
        if (tile < 0) return r;
        const Glide& g = glide_[size_t(tile)];
        const int x = int(std::lround(g.x)), y = int(std::lround(g.y));
        return {r.x + x, r.y + y, r.w + int(std::lround(g.w)), r.h + int(std::lround(g.h))};
    }
    Rect landing(int& radius) const override { return radius = -1, unit_ && focused() >= 0 ? focus_rect() : Rect{}; }
    // follow() is for pixels, and would skip the end of a fade.
    static void fade(float& now, bool on, double dt, float speed) {
        const float to = on ? 1.f : 0.f, next = to + (now - to) * std::exp(-speed * float(dt));
        now = catui::still() || std::fabs(next - to) < 0.01f ? to : next;
    }
    bool lights() const { return !pulling_ && !away_; }  // The focus is seen.
    int pitch() const { return panel_.w + (peeks_ ? kBeside : 0); }
    int slid(int page) const { return int(std::lround((float(page) - slide_) * float(pitch()))); }
    // Calls draw(page, dx) for every page that is seen.
    template <class Draw>
    void each_page(const Canvas& c, Draw draw) const {
        for (int p = std::max(0, int(std::floor(slide_)) - 1); p <= std::min(layout_.pages() - 1, int(std::ceil(slide_)) + 1); ++p) {
            const int dx = slid(p);
            if (peeks_ ? panel_.right() + dx > 0 && panel_.x + dx < c.w() : std::abs(dx) < panel_.w) draw(p, dx);
        }
    }
    void clip_pages(Canvas& c) const {
        if (!peeks_) c.set_clip(panel_.grown(-2));
    }

    // The page follows a finger, and turns when it is let go far enough.
    void pull(App& app) {
        if (!pulling_) return;
        const bool first = page_ == 0 && pull_ > 0, last = page_ == layout_.pages() - 1 && pull_ < 0;
        slide_ = float(page_) - pull_ / float(pitch()) * (first || last ? 0.25f : 1.f);
        if (app.input.mouse.down) return;
        const int way = pull_ <= -kPull ? 1 : pull_ >= kPull ? -1 : 0;
        pulling_ = false;
        if (way) turn(app, way, at_.y);
    }

    void turn(App& app, int way, int row) {
        const int to = page_ + way;
        if (to < 0 || to >= layout_.pages()) return;
        left_ = {focus_rect(), page_, glow_}, glow_ = 0;
        page_ = to, lit_.x -= float(way * pitch()), bubble_.shift(float(-way * pitch()));
        at_ = {way > 0 ? 0 : kColumns - 1, row};
        if (int t = focused(); t >= 0) at_ = {layout_.tiles()[size_t(t)].at.x, layout_.tiles()[size_t(t)].at.y};
        app.mixer.sfx("page");
    }

    void go(App& app, Act a) {
        const Cells from = focus_cells();
        const bool across = a == Act::Left || a == Act::Right;
        const int way = a == Act::Right || a == Act::Down ? 1 : -1;
        int score = 1 << 30;
        Cells best;
        for (const Spot& s : spots(page_)) {
            const Cells& to = s.at;
            int gap = across ? (way > 0 ? to.x - from.x - from.w : from.x - to.x - to.w) : (way > 0 ? to.y - from.y - from.h : from.y - to.y - to.h);
            int lo = across ? std::max(to.y, from.y) : std::max(to.x, from.x);
            int hi = across ? std::min(to.y + to.h, from.y + from.h) : std::min(to.x + to.w, from.x + from.w);
            if (gap < 0 || hi <= lo) continue;
            int side = across ? std::abs(2 * to.y + to.h - 2 * from.y - from.h) : std::abs(2 * to.x + to.w - 2 * from.x - from.w);
            if (int d = gap * 20 + side; d < score) score = d, best = to;
        }
        if (score < 1 << 30) {
            at_ = {best.x, best.y};
            app.mixer.sfx("nav");
        } else if (across) turn(app, way, from.y);
    }

    // Changes the layout, animating the tiles that moved.
    template <class Change>
    bool arranged(App& app, int tile, Change change) {
        const std::vector<Tile> before = layout_.tiles();
        if (!change()) return app.mixer.sfx("back"), false;
        for (size_t i = 0; i < before.size(); ++i) {
            const Tile& now = layout_.tiles()[i];
            if (now.page != before[i].page) glide_[i] = Glide{};
            else {
                glide_[i].x += float((before[i].at.x - now.at.x) * (unit_ + kGap));
                glide_[i].y += float((before[i].at.y - now.at.y) * (unit_ + kGap));
                glide_[i].w += float((before[i].at.w - now.at.w) * (unit_ + kGap));
                glide_[i].h += float((before[i].at.h - now.at.h) * (unit_ + kGap));
            }
        }
        focus_on(tile);
        app.mixer.sfx("nav");
        return true;
    }

    void move_to(App& app, const Cells& to) {
        const int tile = focused();
        if (focus_cells().touches(to)) return;
        scene_.drop();
        arranged(app, tile, [&] {
            bool moved = false;
            for (int step = 0; step < kColumns + kRows; ++step) {
                const Cells at = layout_.tiles()[size_t(tile)].at;
                const int dx = to.x < at.x ? -1 : to.x >= at.x + at.w ? 1 : 0, dy = to.y < at.y ? -1 : to.y >= at.y + at.h ? 1 : 0;
                if ((!dx || !layout_.move(tile, dx, 0)) && (!dy || !layout_.move(tile, 0, dy))) break;
                moved = true;
            }
            return moved;
        });
    }

    // The tile then follows the pointer, through the areas of the cells (add_spots).
    void pick_up(App& app, const Cells& at) {
        edit_.close();
        at_ = {at.x, at.y}, moving_ = true, edge_way_ = 0;
        scene_.drop();
        app.mixer.sfx("open");
    }

    // Dragging a tile past the side of the grid and waiting there takes it to the next page.
    void cross_edge(App& app, double dt) {
        const int x = int(app.mouse().x), way = !moving_ || !app.spots.lifted() ? 0 : x < grid_.x ? -1 : x >= grid_.right() ? 1 : 0;
        if (way != std::exchange(edge_way_, way)) edge_ = 0;
        if (!way || (edge_ += float(dt)) < kEdgeWait) return;
        scene_.drop();
        // Only try once if there is no room.
        edge_ = arranged(app, focused(), [&] { return layout_.to_page(focused(), way); }) ? 0 : -1e9f;
    }

    void act_moving(App& app, Act a) {
        const int tile = focused();
        if (a == Act::Ok || a == Act::Edit || a == Act::Back || a == Act::Menu) {
            moving_ = false;
            layout_.save();
            app.mixer.sfx(a == Act::Back || a == Act::Menu ? "back" : "ok");
        } else if (a == Act::PrevPage || a == Act::NextPage) {
            arranged(app, tile, [&] { return layout_.to_page(tile, a == Act::NextPage ? 1 : -1); });
        } else if (a >= Act::Up && a <= Act::Right) {
            const int dx = a == Act::Right ? 1 : a == Act::Left ? -1 : 0, dy = a == Act::Down ? 1 : a == Act::Up ? -1 : 0;
            const Cells at = focus_cells();
            const bool edge = (dx > 0 && at.x + at.w == kColumns) || (dx < 0 && at.x == 0);
            arranged(app, tile, [&] { return edge ? layout_.to_page(tile, dx) : layout_.move(tile, dx, dy); });
        }
    }

    static constexpr int kRemoveItem = 3;  // Index of "remove" in the edit menu.

    void open_edit(App& app) {
        App* a = &app;
        const int tile = focused();
        before_ = layout_.tiles();
        removing_ = false;
        edit_.items = {
            {tr("editar", "edit"), [this, a, tile] {
                edit_.close(), layout_.save();
                const Tile& t = layout_.tiles()[size_t(tile)];
                if (t.is_media()) return open_media(*a, tile);
                if (t.is_words()) return open_words(*a, tile);
                if (t.is_collection()) return open_icon(*a, tile);
                if (t.is_casino()) return;
                if (t.is_achievements()) return open_achievements(*a);
                game_edit_.open(*a, t.game, t.path, name_of(*a, t), t.at.w, t.at.h, [this, tile](const fs::path& art, const Crop& crop) {
                    layout_.set_art(tile, art, crop), layout_.save();
                }, t.art, t.crop, t.detail, [this, tile](Detail d) { layout_.set_detail(tile, d), layout_.save(), still(); });
            }, nullptr, mask::pencil},
            {tr("mover", "move"), [this] { edit_.close(), moving_ = true; }, nullptr, mask::move},
            {tr("tamanho", "size"), nullptr, [this] { Cells c = focus_cells(); return std::to_string(c.w) + "x" + std::to_string(c.h); },
                mask::resize},
            {tr("remover", "remove"), [this, tile] {
                if (!removing_) return void(removing_ = true);
                edit_.close();
                layout_.remove(tile);
                glide_.erase(glide_.begin() + tile), near_.erase(near_.begin() + tile), showing_.erase(showing_.begin() + tile);
                casinos_.erase(casinos_.begin() + tile);
                layout_.save();
            }, [this] { return std::string(removing_ ? tr("certeza?", "sure?") : ""); }, mask::trash, true},
        };
        const Tile& chosen = layout_.tiles()[size_t(tile)];
        const bool counted = chosen.is_divider();
        Menu::Sizes sizes;
        if (chosen.is_words()) sizes.columns = 4;
        sizes.counted = counted;
        // A cell of the grid as a size. Read each time, since a divider can be turned.
        auto size_of = [this, tile, counted](std::array<int, 2> cell) {
            const int length = (cell[1] - 1) * 3 + cell[0];
            return !counted ? cell : layout_.tiles()[size_t(tile)].upright ? std::array{1, length} : std::array{length, 1};
        };
        sizes.now = [this, counted] {
            const Cells c = focus_cells();
            const int last = std::max(c.w, c.h) - 1;
            return counted ? std::array{last % 3 + 1, last / 3 + 1} : std::array{c.w, c.h};
        };
        sizes.state = [this, tile, size_of](std::array<int, 2> cell) {
            const auto all = layout_.sizes(tile);
            if (std::find(all.begin(), all.end(), size_of(cell)) == all.end()) return Menu::Sizes::None;
            return layout_.fitting(tile, size_of(cell), before_) ? Menu::Sizes::Free : Menu::Sizes::NoRoom;
        };
        sizes.set = [this, a, tile, size_of](std::array<int, 2> cell) { arranged(*a, tile, [&] { return layout_.resize_to(tile, size_of(cell), before_); }); };
        edit_.items[2].sizes = std::make_shared<const Menu::Sizes>(std::move(sizes));
        if (counted)
            edit_.items[0] = {tr("virar", "turn"), [this, a, tile] { arranged(*a, tile, [&] { return layout_.turn(tile); }), layout_.save(); }, nullptr, mask::undo};
        app.mixer.sfx("open");
        edit_.open();
    }

    Casino::Play won(App& app) {
        return [this, a = &app](int game, const Rect& cell) {
            const Game& g = a->library.games()[size_t(game)];
            launching_.start(*a, &g, cell, std::max(1, cell.w / 7), a->art.worn(ArtPlace::Library, g.path), a->art.crop(ArtPlace::Library, g.path)), scene_.drop();
        };
    }

    void open_add(App& app) {
        const Cells to = at_;
        const int page = page_;
        add_home_.open(app, [this, a = &app, to, page](int game) {
            if (!layout_.put(a->library, game, page, to.x, to.y)) return;
            still();
            layout_.save();
        }, [this, a = &app, to, page](Tile::Kind kind) {
            if (kind == Tile::Kind::Casino) {
                if (!layout_.put_casino(page, to.x, to.y)) return a->alert(tr("não há espaço", "there is no room"));
                return still(), layout_.save(), focus_on(int(layout_.tiles().size()) - 1), a->mixer.sfx("ok");
            }
            if (kind == Tile::Kind::Divider) {
                if (!layout_.put_divider(page, to.x, to.y)) return;
                return still(), layout_.save(), focus_on(int(layout_.tiles().size()) - 1), a->mixer.sfx("ok");
            }
            if (kind == Tile::Kind::Achievements) {
                if (!layout_.put_achievements(page, to.x, to.y)) return;
                return still(), layout_.save(), focus_on(int(layout_.tiles().size()) - 1), a->mixer.sfx("ok");
            }
            if (kind == Tile::Kind::Words) {
                if (!layout_.put_words(page, to.x, to.y)) return;
                const int tile = int(layout_.tiles().size()) - 1;
                still(), layout_.save(), focus_on(tile);
                return open_words(*a, tile);
            }
            const bool media = kind == Tile::Kind::Media;
            if (!(media ? layout_.put_media({}, page, to.x, to.y) : layout_.put_collection({}, page, to.x, to.y))) return a->alert(tr("não há espaço", "there is no room"));
            still();
            layout_.save();
            const int tile = int(layout_.tiles().size()) - 1;
            if (media) open_media(*a, tile);
            else open_shelf(*a, tile);
        }, !layout_.many());
    }

    void open_collection(App& app, int tile, int disc) {
        back_to_shelf_ = tile;
        collection_edit_.open(app, layout_.tiles()[size_t(tile)].collection, disc, panel_, [this, tile](const Collection& c) {
            layout_.set_collection(tile, c), layout_.save();
            tiles_.clear(), still(), scene_.drop();
        });
    }
    void open_icon(App& app, int tile) {
        const Tile& t = layout_.tiles()[size_t(tile)];
        collection_edit_.open_icon(app, t.collection, t.art, t.at.w, t.at.h, [this, tile](const fs::path& art) {
            layout_.set_art(tile, art), layout_.save();
            tiles_.clear(), still(), scene_.drop();
        });
    }

    void open_shelf(App& app, int tile, int disc = 0, bool back = false) {
        App* a = &app;
        shelf_.open(app, layout_.tiles()[size_t(tile)].collection, [this, a](int game, const Rect& cover) {
            const Game& g = a->library.games()[size_t(game)];
            launching_.start(*a, &g, cover, std::min(a->look.tile(), cover.w / 8), a->art.worn(ArtPlace::Library, g.path)), scene_.drop();
        }, [this, a, tile](int disc) { shelf_.aside(), open_collection(*a, tile, disc); }, disc, back);
    }

    static int index_of(App& app, const fs::path& path) {  // Returns -1 if it's not in the library.
        const auto& games = app.library.games();
        for (size_t i = 0; i < games.size(); ++i)
            if (games[i].path == path) return int(i);
        return -1;
    }

    void open_media(App& app, int tile) {
        const Tile& t = layout_.tiles()[size_t(tile)];
        media_edit_.open(app, t.media, t.detail, t.at.w, t.at.h, [this, tile](const Media& media, Detail detail) {
            layout_.set_media(tile, media), layout_.set_detail(tile, detail), layout_.save();
        });
    }

    void open_achievements(App& app) {
        const Game* g = earned_.game(app);
        app.mixer.sfx("ok"), app.show(make_achievements(app, g ? g->path : fs::path()));
    }

    void open_words(App& app, int tile) {
        words_edit_.open(app, layout_.tiles()[size_t(tile)].words, [this, tile](const std::string& words) { layout_.set_words(tile, words), layout_.save(), scene_.drop(); });
    }

    Menu* open_menu() { return edit_.is_open() ? &edit_ : nullptr; }

    static std::string name_of(App& app, const Tile& t) {
        if (t.is_media()) {
            if (t.media.files.empty()) return tr("mídia", "media");
            double since;
            float gone;
            return media_name(t.media.files, size_t(t.media.slide(app.time, since, gone)));
        }
        if (t.is_casino()) return tr("tigrinho", "casino");
        if (t.is_words()) return tr("texto", "text");
        if (t.is_achievements()) return tr("conquistas", "achievements");
        if (t.is_divider()) return tr("separador", "divider");
        if (t.is_collection()) return t.collection.discs.size() == 1 && !t.collection.discs[0].title.empty() ? t.collection.discs[0].title : tr("coleção", "collection");
        return t.game < 0 ? (t.name.empty() ? missing_name(t.path) : t.name) : app.library.games()[size_t(t.game)].name;
    }
    bool is_media(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_media(); }
    bool is_collection(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_collection(); }
    bool is_words(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_words(); }
    bool is_divider(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_divider(); }
    bool is_achievements(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_achievements(); }
    bool is_casino(int tile) const { return tile >= 0 && layout_.tiles()[size_t(tile)].is_casino(); }
    // Has to be drawn every frame, so it's not part of the cached scene.
    bool alive(int tile) const { return is_media(tile) || is_casino(tile) || (tile >= 0 && moves(layout_.tiles()[size_t(tile)].game < 0 ? layout_.tiles()[size_t(tile)].picture() : layout_.tiles()[size_t(tile)].art)); }

    static const Game* game_of(App& app, const Tile& t) { return t.game < 0 ? nullptr : &app.library.games()[size_t(t.game)]; }
    const Game* game_of(App& app, int tile) const { return tile < 0 ? nullptr : game_of(app, layout_.tiles()[size_t(tile)]); }

    bool in_focus(const Spot& s, int page, int dx) const { return arranging() && page == page_ && std::abs(dx) < 40 && s.at.touches(focus_cells()); }
    // Updates the grid for the size of the canvas. Animations start over from the new positions.
    void settle(App& app, const Canvas& c) {
        peeks_ = app.settings.home_peek && layout_.pages() > 1 && c.w() >= 440;
        if (!arrange(c)) return;
        const Rect f = focus_rect();
        light_x_ = float(f.right()), bubble_.put(f, c.w()), lit_set_ = false;
        lit_ = {float(f.x), float(f.y), float(f.w), float(f.h)};
    }
    void draw_home(App& app, Canvas& c) {
        settle(app, c);
        const int light = int(light_x_) - unit_;
        const Rect panel = panel_;
        // Cache the background and the static tiles.
        scene_.draw(c, entrance_.done() && is_still() ? room_key(app, c, light) : Still::Key{}, [&] {
            draw_room(app, c, light);
            clip_pages(c);
            each_page(c, [&](int p, int dx) {
                for (const Spot& s : spots(p))
                    if (!alive(s.tile) && !in_focus(s, p, dx)) draw_spot(app, c, s, rect(s.at).moved(dx, 0), false);
            });
            c.reset_clip();
        });
        if (arranging() && !open_menu() && !launching_.running()) {
            if (moving_) app.spots.wheel(c, c.bounds(), Act::PrevPage, Act::NextPage);
            else
                app.spots.pan(c, c.bounds(), [this](App& app, float dx, float) {
                    if (!app.input.mouse.down) return;
                    if (!std::exchange(pulling_, true)) pull_ = 0;
                    pull_ += dx;
                }, Act::PrevPage, Act::NextPage);
            if (std::abs(slid(page_)) < 40) add_spots(app, c);
        }
        draw_media_tiles(app, c);
        if (int dx = slid(page_); std::abs(dx) >= 40) {
            clip_pages(c);
            draw_lit(app, c, focus_rect().moved(dx, 0), std::min(app.look.tile(), unit_ / 3));
            c.reset_clip();
        }
        if (int dx = slid(page_); std::abs(dx) < 40 && arranging()) {
            draw_spot(app, c, {focus_cells(), focused()}, focus_rect().moved(dx, moving_ ? -6 : 0), true);
        }
        if (left_.glow > 0.02f && !launching_.running()) {
            clip_pages(c);
            draw_focus(app, c, left_.at.moved(slid(left_.page), 0), std::min(app.look.tile(), unit_ / 3), left_.glow);
            c.reset_clip();
        }
        if (!launching_.running()) draw_fetching(app, c);
        if (!launching_.running() && social()) draw_friends(app, c);
        if (edit_.is_seen() && std::abs(slid(page_)) < 40 && arranging()) edit_.draw_beside(app, c, glided(focused(), focus_rect().moved(slid(page_), 0)));
        {
            if (slid(page_) && !peeks_) c.set_clip({panel.x + 2, 0, panel.w - 4, c.h()});
            bubble_.draw(app, c);
            c.reset_clip();
        }
        draw_around(app, c);
    }

    void add_spots(App& app, Canvas& c) {
        if (moving_) {
            for (int i = 0; i < kColumns * kRows; ++i) {
                const Cells to{i % kColumns, i / kColumns};
                const bool here = focus_cells().touches(to);
                // A finger has no hover to choose the place first, so only a tap on the tile itself confirms.
                app.spots.add(c, rect(to).grown(kGap / 2 + 1), [this, to](App& app) { move_to(app, to); }, [here](App& app) {
                    if (here || !app.input.mouse.touch) Spots::press(app, Act::Ok);
                });
                if (here) app.spots.lift([](App&) {}, [this](App&) { layout_.save(); });
            }
            return;
        }
        if (!busy()) app.spots.add(c, c.bounds(), nullptr, [this](App& app) {
            if (!std::exchange(away_, true)) app.mixer.sfx("back");
        });
        if (peeks_) each_page(c, [&](int p, int dx) {
            if (p != page_) app.spots.add(c, panel_.moved(dx, 0), nullptr, [this, way = p - page_](App& app) { turn(app, way, at_.y); });
        });
        for (const Spot& s : spots(page_)) {
            const bool here = !away_ && focus_cells().touches(s.at);
            app.spots.add(c, rect(s.at).grown(kGap / 2), [this, to = s.at](App& app) {
                if (!std::exchange(away_, false) && focus_cells().touches(to)) return;
                at_ = {to.x, to.y}, scene_.drop(), app.mixer.sfx("nav");
            // an empty cell takes two taps, the first one only moves the focus
            }, s.tile < 0 && !here ? Spots::Do([](App&) {}) : nullptr);
            if (s.tile < 0) continue;
            if (is_casino(s.tile) && casinos_[size_t(s.tile)].holds()) {
                app.spots.holds();
                continue;
            }
            app.spots.right([](App& app) { Spots::press(app, Act::Edit); });
            app.spots.lift([this, to = s.at](App& app) { pick_up(app, to); }, [this](App& app) {
                if (moving_) act_moving(app, Act::Ok);
            });
        }
    }

    // Drawn on top of the cached scene, since animations change every frame.
    void draw_media_tiles(App& app, Canvas& c) {
        clip_pages(c);
        each_page(c, [&](int p, int dx) {
            for (const Spot& s : spots(p))
                if (alive(s.tile) && !in_focus(s, p, dx)) draw_spot(app, c, s, rect(s.at).moved(dx, 0), false);
        });
        c.reset_clip();
    }

    // Shows a loading ring while the media of a game are being downloaded, then fades to the new
    // image (Arrival).
    void draw_fetching(App& app, Canvas& c) {
        const Game* g = app.library.fetching();
        clip_pages(c);
        bool kept = false;
        each_page(c, [&](int p, int dx) {
            for (const Spot& s : spots(p)) {
                if (s.tile < 0) continue;
                const Tile& t = layout_.tiles()[size_t(s.tile)];
                const bool on = p == page_ && s.tile == focused() && std::abs(dx) < 40;
                const Rect r = on ? focus_rect().moved(dx, moving_ ? -6 : 0) : rect(s.at).moved(dx, 0);
                if (t.art.empty() && arrival_.fading(t.path)) arrival_.draw(c, r);
                if (!g || t.path != g->path || !g->wears(t.art).empty()) continue;
                if (!kept) arrival_.keep(c, t.path, r, std::min(app.look.tile(), unit_ / 3)), kept = true;
                draw_loading(app, c, r.cx(), r.cy() - (r.h > 60 ? 6 : 0), std::min(11, std::min(r.w, r.h) / 2 - 4));
            }
        });
        c.reset_clip();
    }

    // Drawn after all the tiles, since the pictures go past the corner of theirs.
    void draw_friends(App& app, Canvas& c) {
        clip_pages(c);
        each_page(c, [&](int p, int dx) {
            for (int i = 0; i < int(layout_.tiles().size()); ++i) {
                const Tile& t = layout_.tiles()[size_t(i)];
                if (t.page != p || t.game < 0 || !friends_.shows(t.game)) continue;
                const Rect r = glided(i, rect(t.at)).moved(dx, moving_ && i == focused() ? -6 : 0);
                entrance_.piece(c, r.grown(14), turn::tile(t.at.x, t.at.y), [&](Canvas& to) { friends_.draw(app, to, t.game, r, tiny()); });
            }
        });
        c.reset_clip();
    }
    bool tiny() const { return unit_ < 40; }

    void draw_spot(App& app, Canvas& c, const Spot& s, const Rect& r, bool on) {
        if (launching_.running()) return draw_scattered(app, c, s, r, on);
        if (s.tile < 0 && !arranging()) return;
        entrance_.piece(c, r.grown(14), turn::tile(s.at.x, s.at.y), [&](Canvas& to) { draw_tile(app, to, s, r, on); });
    }
    // Launch animation: the other tiles move away and fade out. Based on play_launch_scatter in
    // home_icons_grid.gd.
    void draw_scattered(App& app, Canvas& c, const Spot& s, const Rect& r, bool on) {
        auto in = [](float t) { t = std::clamp(t, 0.f, 1.f); return t * t * t; };
        const float t = launching_.time();
        float size, alpha, dx = 0, dy = 0;
        if (on) size = 1 - 0.08f * in(t / 0.2f), alpha = 1 - in((t - 0.04f) / 0.16f);
        else {
            const Rect from = focus_rect();
            float x = float(r.cx() - from.cx()), y = float(r.cy() - from.cy()), far = std::hypot(x, y);
            if (far < 1) x = 0, y = -1, far = 1;
            // LAUNCH_SCATTER_DISTANCE
            const float by = 85 * (1 + std::min(0.45f, far / 425)) * in(t / 0.4f) / far;
            dx = x * by, dy = y * by, size = 1 - 0.16f * in(t / 0.36f), alpha = 1 - in((t - 0.035f) / 0.32f);
        }
        if (alpha <= 0) return;
        const Rect to = r.moved(int(std::lround(dx)), int(std::lround(dy))), room = to.grown(14);
        apart_.layer_of(c, room);
        draw_tile(app, apart_, s, to, on);
        if (social() && s.tile >= 0) friends_.draw(app, apart_, layout_.tiles()[size_t(s.tile)].game, to, tiny());
        c.stretch(apart_, room, size, size, 0, alpha);
    }
    void draw_tile(App& app, Canvas& c, const Spot& s, Rect r, bool on, bool on_its_way = true) {
        const Theme& t = app.theme();
        const int radius = std::min(app.look.tile(), unit_ / 3);
        if (s.tile >= 0 && on_its_way) {
            const Rect own = r, at = glided(s.tile, r);
            // Resizing. Draw it at its final size and scale it, so covers aren't generated for
            // every size.
            if (at.w != own.w || at.h != own.h) {
                const Rect from{at.cx() - own.w / 2, at.cy() - own.h / 2, own.w, own.h}, room = from.grown(12);
                grown_.layer_of(c, room);
                draw_tile(app, grown_, s, from, on, false);
                return c.stretch(grown_, room, float(at.w) / float(own.w), float(at.h) / float(own.h), 0, 1);
            }
            r = at;
        }
        const Tile* tile = s.tile < 0 ? nullptr : &layout_.tiles()[size_t(s.tile)];
        const Detail detail = tile ? detail_shown(tile->detail, tile->at.w) : Detail::Off;
        if (tile && tile->is_media() && tile->media.files.empty()) kinds_.draw(app, c, KindCards::kMedia, r, radius, 0, false);
        else if (tile && tile->is_media()) tiles_.draw_media(app, c, showing_[size_t(s.tile)], tile->media, r, radius, near_[size_t(s.tile)], detail);
        else if (tile && tile->is_divider()) draw_divider(app, c, r, tile->upright);
        else if (tile && tile->is_words()) draw_words(app, c, r, tile->words, radius, on);
        else if (tile && tile->is_casino()) casinos_[size_t(s.tile)].draw(app, c, r, radius, s.tile);
        else if (tile && tile->is_achievements()) {
            if (!earned_.draw(app, c, r, radius)) kinds_.draw(app, c, KindCards::kAchievements, r, radius, 0, false);
        } else if (tile && tile->is_collection()) {
            if (tile->art.empty()) kinds_.draw(app, c, KindCards::kCollection, r, radius, 0, false);
            else tiles_.draw(app, c, -1, name_of(app, *tile), r, radius, near_[size_t(s.tile)], tile->art, tile->crop);
        } else if (tile) {
            tiles_.draw(app, c, tile->game, name_of(app, *tile), r, radius, near_[size_t(s.tile)], tile->game < 0 ? tile->picture() : tile->art, tile->crop);
            tiles_.draw_detail(app, c, r, radius, detail, tile->game < 0 ? Tiles::kNoMark : tile->game, name_of(app, *tile), 1, 0, 0, tile->game < 0 ? tile->picture() : fs::path());
        }
        else tiles_.draw_empty(app, c, r, radius);
        if (on) draw_lit(app, c, r, radius);
        if (!tile) {
            const Color plus = mix(mix(t.panel_light, t.back, 0.2f), t.text, on ? glow_ : 0);
            c.fill({r.cx() - 4, r.cy() - 1, 9, 2}, plus);
            c.fill({r.cx() - 1, r.cy() - 4, 2, 9}, plus);
        }
    }

    void draw_lit(App& app, Canvas& c, const Rect& r, int radius) {
        if (glow_ < 0.98f) return draw_focus(app, c, r, radius, glow_);
        const Rect f = focus_rect();
        const Rect lit{r.x + int(std::lround(lit_.x)) - f.x, r.y + int(std::lround(lit_.y)) - f.y, int(std::lround(lit_.w)), int(std::lround(lit_.h))};
        if (!lit_set_) return draw_focus(app, c, r, radius, 1);
        draw_focus_gliding(app, c, lit_layer_, lit, r, radius);
    }

    // Of the clock and of the hints, on both sides.
    int margin(const Canvas& c) const { return c.w() < 560 ? std::min(panel_.x, 6) : c.h() < Screen::kLines ? std::min(panel_.x, 24) : panel_.x; }

    // Positions only depend on the window size and the widest possible hints, so nothing moves when
    // the focus changes.
    void draw_foot(App& app, Canvas& c, int bottom) {
        const std::vector<Hint> menu{{Act::Menu, "menu"}}, add{{Act::Ok, tr("adicionar", "add")}}, done{{Act::Ok, tr("pronto", "done")}},
            play{{Act::Ok, tr("jogar", "play")}, {Act::Edit, tr("editar", "edit")}}, set{{Act::Ok, tr("editar", "edit")}, {Act::Edit, tr("opções", "options")}},
            options{{Act::Ok, tr("opções", "options")}}, look{{Act::Ok, tr("abrir", "open")}, {Act::Edit, tr("opções", "options")}}, choose{{Act::Ok, "ok"}, {Act::Back, tr("voltar", "back")}};
        const int n = layout_.pages(), key = key_width(app, Act::NextPage) + 3;
        const std::string where = std::to_string(page_ + 1) + "/" + std::to_string(n);
        const int w = (n <= 12 ? n * 9 - 4 : Canvas::text_width(std::to_string(n) + "/" + std::to_string(n))) + 16;
        const int widest = std::max({hints_width(app, play), hints_width(app, set), hints_width(app, choose), hints_width(app, add), hints_width(app, done)});
        const int from = margin(c), to = std::max(c.w() - from, std::min(widest, c.w()) - 1);
        const bool above = c.w() / 2 + w / 2 + key > to - widest;
        const bool apart = from + hints_width(app, menu) + 4 > to - widest;

        if (above) bottom += 6;
        // Without room beside it, the other hints go above the pages. The menu button stays in its corner.
        const int actions = bottom - (apart ? hints_height(app) + 29 : 0);
        Rect r{(c.w() - w) / 2, bottom - 21 - (above ? 26 : 0), w, 17};
        auto pages = [&](Canvas& on) {
            draw_key(app, on, Act::PrevPage, r.x - key, r.y + 2);
            draw_key(app, on, Act::NextPage, r.right() + 3, r.y + 2);
            draw_panel(app, on, r);
            if (n > 12) return on.text_center(r.cx(), r.y + 6, where, app.theme().text);
            for (int i = 0; i < n; ++i) {
                const bool under = i != page_ && app.spots.add(on, {r.x + 6 + i * 9, r.y, 9, r.h}, nullptr, [this, i](App& app) {
                    if (!busy()) turn(app, i - page_, at_.y);
                });
                on.fill_round({r.x + 8 + i * 9, r.y + 6, 5, 5}, i == page_ ? app.look.accent : under ? app.theme().dim : app.theme().panel_light, 2);
            }
        };
        const float gone = shelf_.is_open() ? ease_out(pages_away_) : 1 - ease_back(1 - pages_away_, app.look.bounce);
        if (pages_away_ <= 0) entrance_.piece(c, r.grown(key + 14), turn::pages, pages);
        else if (pages_away_ < 1) {
            const Rect room = r.grown(key + 14);
            apart_.layer_of(c, room);
            pages(apart_);
            c.stretch(apart_, room, 1 - 0.12f * gone, 1 - 0.12f * gone, 10 * gone, 1 - std::clamp(gone, 0.f, 1.f));
        }

        if (!moving_) draw_hints(app, c, menu, from + hints_width(app, menu), bottom, entrance_, turn::menu);
        if (!game_edit_.is_open() && !add_home_.is_open() && !media_edit_.is_open() && !words_edit_.is_open() && !collection_edit_.is_open() &&
                 !shelf_.is_open() && !away_)
            draw_hints(app, c, moving_ ? done : edit_.is_open() ? choose : focused() < 0 ? add : is_divider(focused()) ? options : is_media(focused()) || is_words(focused()) ? set : is_collection(focused()) || is_achievements(focused()) ? look
                               : is_casino(focused()) ? casinos_[size_t(focused())].hints() : play, to, actions, entrance_, turn::actions);
        hints_right_ = to, hints_bottom_ = actions;
    }
    HomeLayout layout_;
    Menu edit_;
    AddHome add_home_;
    MediaEdit media_edit_;
    WordsEdit words_edit_;
    CollectionEdit collection_edit_;
    Shelf shelf_;
    KindCards kinds_;
    std::vector<Casino> casinos_;
    AchievementsTile earned_;
    int hints_right_ = 0, hints_bottom_ = 0;
    int back_to_shelf_ = -1;  // Tile whose shelf is reopened after closing the editor.
    GameEdit game_edit_;
    Room room_;
    Tiles tiles_;
    unsigned art_changes_ = 0, arrived_ = 0;
    Arrival arrival_;
    Still scene_;
    Launching launching_;
    Canvas apart_;
    float pages_away_ = 0;
    struct Glide {  // Offset from the final position and size, in pixels.
        float x = 0, y = 0, w = 0, h = 0;
        bool still() const { return x == 0 && y == 0 && w == 0 && h == 0; }
    };
    std::vector<Glide> glide_;
    Canvas grown_;
    std::vector<float> near_;
    std::vector<MediaShown> showing_;
    std::vector<Tile> before_;
    Rect grid_, panel_;
    struct { float x = 0, y = 0, w = 0, h = 0; } lit_;
    bool lit_set_ = false;  // If false, the focus jumps to its position without an animation.
    Canvas lit_layer_;
    Cells at_;
    int unit_ = 0, page_ = 0;
    std::array<int, 4> prepared_{};  // What `prepare` was last called for.
    float slide_ = 0, light_x_ = 0;
    static constexpr float kPull = 36;
    bool peeks_ = false, pulling_ = false;
    bool away_ = false;  // Nothing has the focus, after a press outside the tiles.
    // The focus fades when the page is moved. left_ is the one of the page that is leaving.
    float glow_ = 1;
    struct { Rect at; int page = 0; float glow = 0; } left_;
    float pull_ = 0;  // How far a finger moved the page, in pixels.
    Entrance entrance_;
    Bubble bubble_;
    FriendsPlaying friends_;
    bool moving_ = false, removing_ = false;
    static constexpr float kEdgeWait = 0.7f;
    int edge_way_ = 0;
    float edge_ = 0;  // Seconds at the edge.
};

// Profile page: a header (ProfileHead) and one page of tiles. View-only until the player presses
// Edit, and then it works like the home.
class ProfilePage final : public Home {
public:
    const char* name() const override { return "profile"; }
    bool player() const override { return false; }
    bool busy() const override { return Home::busy() || me_.is_open(); }
    bool goes_back() const override { return arranging_ || busy(); }
    bool typing() const override { return Home::typing() || me_.typing(); }
    explicit ProfilePage(App& app) : Home(app, {}, {}, true) { own_.load(); }
    Json place() const override { return {}; }

    void act(App& app, Act a) override {
        scene_.drop();
        if (me_.is_open()) return me_.act(app, a);
        if (arranging_) {
            if (a != Act::Back || Home::busy()) return Home::act(app, a);
            arranging_ = false, layout_.save();
            return app.mixer.sfx("back");
        }
        if (a == Act::Menu) app.dock.open(app);
        else if (a == Act::Ok) me_.open(app, own_);
        else if (a == Act::Edit) arranging_ = true, lit_set_ = false, app.mixer.sfx("open");
    }
    void update(App& app, double dt) override { Home::update(app, dt), me_.update(app, dt); }
    void draw(App& app, Canvas& c) override { Home::draw(app, c), me_.draw(app, c); }
    bool views() const override { return Home::views() || me_.edits_song(); }
    bool takes_areas() const override { return me_.edits_song(); }
    const char* music() const override { return me_.composing() ? "" : Home::music(); }
    const Tune* tune() const override {
        const Tune* song = me_.is_open() ? me_.tune() : &own_.song;
        return song && !song->empty() ? song : nullptr;
    }

private:
    static constexpr int kTop = 12, kApart = 8, kHead = 100;
    static int foot(App& app) { return popup_foot(app) + 4; }
    bool arranging() const override { return arranging_; }
    bool social() const override { return false; }
    void choose(App& app, int) override { open_edit(app); }
    bool arrange(const Canvas& c) override {
        const int around = c.w() < 440 ? 6 : 10, high = c.h() - kTop - kHead - kApart - kFoot;
        const int unit = std::clamp(std::min((c.w() - 32 - 2 * around + kGap) / kColumns, (high - 2 * around + kGap) / kRows) - kGap, 8, 110);
        const int tall = kRows * (unit + kGap) - kGap + 2 * around;
        const bool other = put_grid(c.w() / 2, kTop + kHead + kApart + tall / 2, unit, around);
        head_ = {panel_.x, kTop, panel_.w, kHead};
        return other;
    }
    Still::Key room_key(App& app, const Canvas& c, int) override {
        Still::Key key = rest_key(app, c);
        for (const int v : {me_.changes(), int(app.settings.status), int(app.player_bubble.shown_xp() * 4), badges_width(app.account.tags), arranging_ ? 1 : 0}) key.push_back(v);
        return key;
    }
    void light_backdrop(App&, const Canvas&) override {}
    void draw_room(App& app, Canvas& c, int) override {
        draw_pattern(app, c);
        color_.draw(app, c, c.bounds(), own_.color);
        entrance_.piece(c, head_.grown(14), turn::player, [&](Canvas& on) { who_.draw(app, on, head_, own_, me_.changes()); });
        entrance_.piece(c, panel_.grown(14), turn::panel, [&](Canvas& on) { draw_panel(app, on, panel_); });
    }
    void draw_around(App& app, Canvas& c) override {
        entrance_.piece(c, head_.grown(14), turn::player, [&](Canvas& on) { who_.draw_over(app, on, own_); });
        entrance_.piece(c, {0, c.h() - foot(app), c.w(), foot(app)}, turn::actions, [&](Canvas& on) {
            const int top = on.h() - foot(app);
            on.fill({panel_.x, top, panel_.w, 1}, tinted(own_.color, app.theme().panel_light, 0.2f));
            if (Home::busy() && !moving_ && !edit_.is_open()) return;
            const std::vector<Hint> now = moving_            ? std::vector<Hint>{{Act::Ok, tr("pronto", "done")}}
                                          : edit_.is_open() ? std::vector<Hint>{{Act::Ok, "ok"}, {Act::Back, tr("voltar", "back")}}
                                          : !arranging_     ? std::vector<Hint>{{Act::Ok, tr("editar perfil", "edit profile")}, {Act::Edit, tr("arrumar", "arrange")}}
                                          : focused() < 0   ? std::vector<Hint>{{Act::Ok, tr("adicionar", "add")}, {Act::Back, tr("pronto", "done")}}
                                                            : std::vector<Hint>{{Act::Ok, tr("opções", "options")}, {Act::Back, tr("pronto", "done")}};
            catui::draw_foot(app, on, now, {panel_.x - 8, top + 1, panel_.w + 14, foot(app) - 1}, !moving_ && !edit_.is_open());
        });
        if (!arranging_ && !busy()) app.spots.add(c, head_, nullptr), app.spots.add(c, panel_, nullptr, [](App& app) { Spots::press(app, Act::Edit); });
        if (!arranging_ && layout_.tiles().empty())
            entrance_.piece(c, panel_, turn::panel, [&](Canvas& on) { on.text_center(panel_.cx(), panel_.cy() - 2, tr("nada por aqui ainda", "nothing here yet"), app.theme().dim); });
        draw_opening(app, c, entrance_.time());
    }

    static constexpr int kFoot = 38;
    bool arranging_ = false;
    PageLook own_;
    PageColor color_;
    ProfileHead who_;
    ProfileEdit me_;
    Rect head_;
};

}  // namespace

std::unique_ptr<Screen> make_home(App& app, const fs::path& focus, const Json& place) { return std::make_unique<Home>(app, focus, place); }
std::unique_ptr<Screen> make_profile_page(App& app) { return std::make_unique<ProfilePage>(app); }

}  // namespace catui
