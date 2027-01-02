// Library screen, with games in a hexagonal grid or a list. Layout and timing come from
// library_surface.gd and library_game_item.gd in the Godot version, at half the size, since those
// were for a 1280x720 window.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <numbers>
#include <thread>

#include "library/saves.hpp"
#include "ui/cover_row.hpp"
#include "ui/game_edit.hpp"
#include "ui/tiles.hpp"

namespace catui {
namespace {

struct Vec {
    float x = 0, y = 0;
    Vec operator+(Vec o) const { return {x + o.x, y + o.y}; }
    Vec operator-(Vec o) const { return {x - o.x, y - o.y}; }
    Vec operator*(float k) const { return {x * k, y * k}; }
    float length() const { return std::hypot(x, y); }
};
Vec lerp(Vec a, Vec b, float t) { return a + (b - a) * t; }
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float smooth(float from, float to, float v) {
    const float t = std::clamp((v - from) / (to - from), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Easing curves used by Godot's tweens.
float back_out(float t) {
    constexpr float c1 = 1.70158f, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3.f) + c1 * std::pow(t - 1, 2.f);
}
float cubic_out(float t) { return 1 - std::pow(1 - t, 3.f); }
float quint_in_out(float t) { return t < 0.5f ? 16 * std::pow(t, 5.f) : 1 - std::pow(-2 * t + 2, 5.f) / 2; }
float sine_in_out(float t) { return -(std::cos(std::numbers::pi_v<float> * t) - 1) / 2; }
// Value at `time` seconds after the animation started. time can be negative.
float tween(float from, float to, float time, float length, float (*curve)(float)) {
    if (still()) return to;
    return time <= 0 ? from : time >= length ? to : lerp(from, to, curve(time / length));
}

constexpr float kOrb = 100, kRowRatio = 0.866f, kCompressStart = 115, kCompression = 0.24f;
constexpr float kEdgeScale = 0.68f, kFocusScale = 1.14f, kEdgeRatio = 0.7f, kEdgeMinAlpha = 0.64f, kFadeStart = 0.65f, kFadeEnd = 1.2f;
// The focused card of the list opens to kOpenH. The others are kCardSide narrower.
constexpr float kCardH = 42, kOpenH = 92, kCardGap = 6, kCardSide = 24, kCardRadius = 5;
constexpr float kListMargin = 52, kListMin = 170, kListMax = 640;
// Width of the facts at the right of a card: all of them, or without the last time. The name keeps at least kNameRoom.
constexpr float kAllFacts = 226, kTimeFacts = 125, kNameRoom = 120;
constexpr int kTimeColumn = 97, kDayColumn = 108;
constexpr int kWonColumn = 99, kWonShort = 66;  // Achievements. Short: only the icon and the number.
constexpr Crop kBannerCrop = CoverRow::kBannerCrop;
constexpr float kModeTime = 0.64f, kResponse = 13.5f, kPulse = 0.045f;
constexpr float kSpring = 280, kDamping = 26, kPunch = 9, kMaxSpeed = 900, kMaxStep = 0.05f, kBob = 1.8f, kBreathe = 0.014f;
constexpr float kScatter = 95, kArtFade = 0.48f;

constexpr int kPad = 10;  // Padding of cached images, for the shadow.
constexpr float kArtComes = 0.25f;  // A picture that was being read.

class LibraryScreen final : public Screen {
public:
    const char* name() const override { return "library"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool views() const override { return classic(); }
    bool busy() const override { return launching_.running() || game_edit_.is_open(); }
    bool typing() const override { return game_edit_.is_open() ? game_edit_.typing() : search_.focused; }
    bool goes_back() const override { return busy() || search_.focused; }
    Json place() const override { return Json(Json::Object{{"screen", "library"}, {"game", focus_path_.string()}}); }
    LibraryScreen(App& app, const fs::path& focus) : mode_(app.settings.library) {
        const std::vector<Game>& all = app.library.games();
        const auto game = std::find_if(all.begin(), all.end(), [&](const Game& g) { return !focus.empty() && g.path == focus; });
        if (game == all.end() || game->system != app.library_system) app.library_system = nullptr;
        focus_path_ = focus;
        reload(app);
        mix_ = listed() ? 1.f : 0.f;
        snap_ = true;
        if (!app.play_log.wants_saves() || app.library.scanning()) return;
        std::vector<Game> games = ready_saves(app.library);
        if (app.visible) older_ = std::async(std::launch::async, [games = std::move(games)] { return find_saves(games); });
        else app.play_log.take_saves(find_saves(games));
    }

    void make_keys(App& app) {  // Search keys: name, console and file name.
        keys_.clear();
        for (const Game& g : app.library.games())
            keys_.push_back(search_key(g.name) + " " + (g.system ? search_key(g.system->name) + " " + search_key(g.system->tag) : "") + " " + search_key(g.path.stem().string()));
    }

    void reload(App& app) override {
        for (const Game& g : app.library.games())
            app.art.ahead(g.wears(app.art.worn(ArtPlace::Library, g.path)));
        make_keys(app);
        // All kept by the number of a game, which is another one now. The player stays at the same game.
        const fs::path was = focus_path_;
        forget(), rooms_.clear(), art_of_ = art_from_ = -1;
        systems_ = {nullptr};
        for (const System& s : systems())
            if (std::any_of(app.library.games().begin(), app.library.games().end(), [&](const Game& g) { return g.system == &s; })) systems_.push_back(&s);
        const auto shown = std::find(systems_.begin(), systems_.end(), app.library_system);
        choose_system(app, shown == systems_.end() ? 0 : int(shown - systems_.begin()));
        for (size_t i = 0; !was.empty() && i < list_.size(); ++i)
            if (game_at(app, int(i)).path == was) at_ = int(i), set_art();
        row_.show(list_, at_);
    }
    void forget() { art_.clear(), pictures_.clear(), spheres_.clear(), fines_.clear(), lows_.clear(), blurs_.clear(), logos_.clear(), row_.forget(), back_.drop(); }

    void act(App& app, Act a) override {
        if (launching_.running()) return;
        if (game_edit_.is_open()) return game_edit_.act(app, a);
        if (search_.focused) {
            if (search_.act(app, a)) refilter(app);
            return;
        }
        if (a == Act::Notices && listed() && morph_ < 0) return search_.focus(app);
        const int count = int(list_.size());
        if (a == Act::Menu) return app.dock.open(app);
        if (a == Act::Edit && count) {
            const Game& g = game_at(app, at_);
            return game_edit_.open(app, list_[size_t(at_)], g.path, g.name, 1, 1);
        }
        if (a == Act::PrevPage || a == Act::NextPage) {
            if (systems_.size() < 2) return;
            const int n = int(systems_.size());
            choose_system(app, (system_ + (a == Act::NextPage ? 1 : n - 1)) % n);
            return app.mixer.sfx("page");
        }
        if (a == Act::View && classic()) return change_view(app);
        if (!count) return;
        if (a == Act::Ok) return activate(app);
        if (a < Act::Up || a > Act::Right) return;
        if (!classic()) {
            if ((a == Act::Left || a == Act::Right) && row_.step(a == Act::Left ? -1 : 1)) app.mixer.sfx("nav"), focus(row_.at());
            return;
        }
        const Vec way = a == Act::Up ? Vec{0, -1} : a == Act::Down ? Vec{0, 1} : a == Act::Left ? Vec{-1, 0} : Vec{1, 0};
        const int to = next(way);
        if (to == at_) return;
        impulse_ = impulse_ - way * kPunch;
        app.mixer.sfx("nav");
        focus(to);
    }

    void update(App& app, double dt) override {
        const float step = std::min(float(dt), kMaxStep);
        idle_ += step, open_ += float(dt), focused_ += float(dt), art_t_ += float(dt), title_t_ += float(dt);
        if (pressed_ >= 0) pressed_ += float(dt);
        if (scatter_ >= 0) scatter_ += float(dt);
        for (Orb& o : orbs_) {
            if (o.pop >= 0) o.pop += float(dt);
            if (o.ripple >= 0) o.ripple += float(dt);
            if (o.lit >= 0 && o.came) o.lit = still() ? 1 : std::min(1.f, o.lit + float(dt) / kArtComes);
        }
        if (older_.valid() && older_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) app.play_log.take_saves(older_.get());
        if (const unsigned facts = facts_changes(app); played_ != facts) {
            played_ = facts, art_.clear(), earning_.clear();
            for (const Game& g : app.library.games()) earning_.push_back(app.achievements.count(g).has_value());
        }
        if (morph_ >= 0 && still()) morph_ = kModeTime;
        if (morph_ >= 0) {
            morph_ += float(dt);
            const float v = std::min(1.f, morph_ / kModeTime);
            mix_ = lerp(mix_from_, list_view_ ? 1.f : 0.f, quint_in_out(v));
            pulse_ = std::sin(v * std::numbers::pi_v<float>) * kPulse;
            if (v >= 1) morph_ = -1, pulse_ = 0, camera_ = target();
        }
        panned_ += step;
        if (panned_ < 0.05f) speed_ = impulse_ = {};
        else if (morph_ >= 0 || still()) camera_ = target(), speed_ = impulse_ = {};
        else {
            const Vec force = (target() + impulse_ - camera_) * kSpring - speed_ * kDamping;
            speed_ = speed_ + force * step;
            if (const float s = speed_.length(); s > kMaxSpeed) speed_ = speed_ * (kMaxSpeed / s);
            camera_ = camera_ + speed_ * step;
            impulse_ = lerp(impulse_, {}, 1 - std::exp(-16 * step));
            if (impulse_.length() < 0.1f) impulse_ = {};
        }
        if (art_dirty_) set_art(), art_dirty_ = false;
        if (!classic()) row_.update(dt);
        else if (!snap_) place(still() ? 1 : 1 - std::exp(-kResponse * step));
        if (mode_ == LibraryMode::Accordion && !list_.empty() && focused_ >= 0.1f)
            if (const auto [logo, made] = logos_.try_emplace(list_[size_t(at_)]); made) logo->second.file = app.art.logo(game_at(app, at_));
        if (app.visible && !launching_.running() && app.library.make_covers()) forget(), rooms_.clear();
        focus_path_ = list_.empty() ? fs::path() : game_at(app, at_).path;
        for (auto it = fades_.begin(); it != fades_.end();) it = (it->second += float(dt)) >= kArtComes ? fades_.erase(it) : std::next(it);
        if (arrived_ != app.art.arrived()) {
            arrived_ = app.art.arrived();
            bool came = false;  // Banners are not kept, so they don't need this.
            for (const auto& [game, worn] : fines_)
                if (worn.waits && !app.art.awaits(worn.art)) fades_[worn.art.string()] = 0, came = true;
            if (came) forget();
        }
        if (art_changes_ != app.library.art_changes())
            art_changes_ = app.library.art_changes(), forget(), rooms_.clear(), make_keys(app);
        if (search_.update(app, dt)) refilter(app);
        launching_.update(app, dt);
        arrival_.update(app, dt);
        game_edit_.update(app, dt);
        hear(app);
        if (game_edit_.take_changed()) forget();
    }

    void draw(App& app, Canvas& c) override {
        if (dark_ != app.settings.dark || look_ != app.look.version) art_.clear(), dark_ = app.settings.dark, look_ = app.look.version;
        arrange(app, c);
        if (snap_ && classic()) camera_ = target(), place(1);
        snap_ = false;
        const bool scene = horizontal() && !list_.empty();
        if (scene) c.backdrop = row_.scene(app, c.w(), c.h());
        auto piece = [&](const Rect& r, float wait, float length, float rise, float alpha_length, float size, auto draw) {
            const float time = open_ - wait;
            if (time >= length && time >= alpha_length) return draw(c);
            layer_.layer_of(c, c.bounds());
            draw(layer_);
            c.stretch(layer_, r, tween(size, 1, time, length, cubic_out), tween(size, 1, time, length, cubic_out), tween(rise, 0, time, length, cubic_out),
                      tween(0, 1, time, alpha_length, cubic_out));
        };

        Still::Key key;
        if (open_ >= 0.45f && art_t_ >= kArtFade && title_t_ >= 0.22f && !game_edit_.is_seen() && (!scene || row_.scene_rests()))
            key = {c.w(), c.h(), app.settings.dark, app.look.version, art_of_, int(app.library.games().size()), system_, app.input.using_gamepad(), app.input.touching(), portuguese(),
                   // The title moves when the player bubble is shown.
                   listed(), search_.focused, app.player_bubble.above(), int(facts_changes(app)), int(list_.size())};
        std::vector<Hint> hints{{Act::Ok, tr("jogar", "play")}, {Act::Edit, tr("editar", "edit")}, {Act::View, tr("mudar visão", "change view")}};
        if (!classic()) hints.pop_back();
        if (listed()) hints.insert(hints.begin() + 2, {Act::Notices, tr("pesquisar", "search")});
        if (search_.focused) hints = search_.hints(app);
        // At rest the row is part of what is kept, except for what always moves.
        const bool whole = !key.empty() && row_rests(app);
        if (!key.empty() && !classic()) key.insert(key.end(), {whole, at_, int(app.art.arrived())});
        app.spots.still(back_, back_spots_, c, key, [&] {
        draw_pattern(app, c);
        if (horizontal()) {
            if (scene) veil_scene(app, c);
            if (app.library.games().empty()) draw_no_games(app, c, shell_);
        } else piece(shell_.grown(kPad), 0.03f, 0.36f, 10, 0.24f, 0.985f, [&](Canvas& on) {
            const Game* now = list_.empty() ? nullptr : &game_at(app, at_);
            on.fill_round(shell_, 0xff000000u | app.theme().back, app.look.panel());
            draw_panel(app, on, shell_);
            const float fade = sine_in_out(std::min(1.f, art_t_ / kArtFade));
            const Rect inside = shell_.grown(-1);
            on.set_clip(inside);
            if (fade < 1 && art_from_ >= 0) on.blend(room_art(app, art_from_), inside.x, inside.y, 1 - fade);
            if (now && art_of_ >= 0) on.blend(room_art(app, art_of_), inside.x, inside.y, fade);
            on.reset_clip();
            if (app.library.games().empty()) draw_no_games(app, on, shell_);
        });
        piece({0, 0, c.w(), shell_.y}, 0, 0.3f, -8, 0.2f, 1, [&](Canvas& on) { draw_header(app, on); });
        piece({0, shell_.bottom(), c.w(), c.h() - shell_.bottom()}, 0.1f, 0.32f, 9, 0.2f, 1,
              [&](Canvas& on) {
            if (game_edit_.is_open()) return;
            const Rect foot{shell_.x, c.h() - 12 - hints_height(app), shell_.w, hints_height(app)};
            draw_panel(app, on, foot), draw_foot(app, on, hints, foot, !search_.focused);
        });
        if (whole) draw_row(app, c);
        });

        if (classic()) draw_games(app, c);
        else if (!list_.empty()) {
            if (!whole) draw_row(app, c);
            if (!launching_.running() && !search_.on_screen(app)) row_.draw_focused(app, c, row_gone());
        }
        draw_search(app, c);

        launching_.draw(app, c);
        game_edit_.draw(app, c);
        draw_opening(app, c, open_);
    }

private:
    void draw_games(App& app, Canvas& c) {
        std::vector<int> order(list_.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            if ((a == at_) != (b == at_)) return b == at_;
            return orbs_[size_t(a)].scale < orbs_[size_t(b)].scale;
        });
        const float shell_alpha = tween(0, 1, open_ - 0.03f, 0.24f, cubic_out), shell_rise = tween(10, 0, open_ - 0.03f, 0.36f, cubic_out);
        order_ = std::move(order), batched_ = false;
        Rect games = shell_.grown(-2);  // List items scroll below the search field.
        const int under = int(std::lround(smooth(0.35f, 1, mix_) * float(search_row(app).bottom() + 5 - games.y)));
        games.y += under, games.h -= under;
        c.set_clip(games);
        if (morph_ < 0 && !launching_.running() && !search_.on_screen(app)) app.spots.pan(c, games, [this](App& app, float dx, float dy) { pan(app, {dx, dy}); });
        for (int i : order_) draw_game(app, c, i, shell_alpha, int(std::lround(shell_rise)));
        c.reset_clip();
    }

    bool classic() const { return mode_ == LibraryMode::Classic; }
    bool horizontal() const { return mode_ == LibraryMode::Horizontal; }
    bool listed() const { return !classic() || list_view_; }  // Everything but the orbs has a search.

    struct Orb {
        Vec at;
        float scale = 1, alpha = 1;
        float pop = -1, ripple = -1;  // Seconds since they started, or -1.
        Vec away;
        float open = 0;  // Card of the list, from 0 to 1.
        float lit = -1;  // Opacity of its banner, -1 until it's drawn.
        bool came = false;
        std::shared_ptr<const Image> banner;  // The large one, while it's open.
    };

    const Game& game_at(App& app, int i) const { return app.library.games()[size_t(list_[size_t(i)])]; }

    void choose_system(App& app, int to) {
        system_ = std::max(0, to), at_ = 0;
        app.library_system = systems_[size_t(system_)];
        list_.clear();
        for (size_t i = 0; i < app.library.games().size(); ++i)
            if ((!systems_[size_t(system_)] || app.library.games()[i].system == systems_[size_t(system_)]) && found(i)) list_.push_back(int(i));
        orbs_.assign(list_.size(), Orb{}), order_.clear();
        lay_out();
        snap_ = true, focused_ = 0, morph_ = -1, mix_ = listed() ? 1.f : 0.f, camera_ = speed_ = impulse_ = {};
        entry_ = open_;
        row_.show(list_, at_);
        set_art();
    }

    bool found(size_t game) const {
        if (search_.query.empty()) return true;
        std::string word;
        auto has = [&] { return word.empty() || keys_[game].find(search_key(word)) != std::string::npos; };
        for (char ch : search_.query + " ")
            if (ch != ' ') word += ch;
            else if (!has()) return false;
            else word.clear();
        return true;
    }
    // Applies the search, keeping the focused game if it still matches.
    void refilter(App& app) {
        const int was = list_.empty() ? -1 : list_[size_t(at_)];
        list_.clear();
        for (size_t i = 0; i < app.library.games().size(); ++i)
            if ((!systems_[size_t(system_)] || app.library.games()[i].system == systems_[size_t(system_)]) && found(i)) list_.push_back(int(i));
        at_ = std::max(0, int(std::find(list_.begin(), list_.end(), was) - list_.begin()));
        if (at_ >= int(list_.size())) at_ = 0;
        orbs_.assign(list_.size(), Orb{}), order_.clear();
        lay_out();
        snap_ = true, camera_ = speed_ = impulse_ = {};
        if (list_.empty() || list_[size_t(at_)] != was) focused_ = 0, title_t_ = 0;
        row_.show(list_, at_);
        set_art();
    }

    Rect search_row(App& app) const {
        (void)app;
        const int w = int(std::max(kListMin, list_w_));
        return {shell_.x + (shell_.w - w) / 2, shell_.y + 7, w, 18};
    }
    bool searches() const { return search_.focused || !search_.query.empty(); }
    void draw_search(App& app, Canvas& c) {
        const float seen = smooth(0.35f, 1, mix_);
        if (seen <= 0 || (horizontal() && !searches())) return;
        if (search_.on_screen(app)) {
            draw_panel(app, c, shell_, true);
            return search_.draw_typing(app, c, shell_.grown(-12));
        }
        const Rect row = search_row(app);
        const int key = key_width(app, Act::Notices);
        const Rect button{row.x, row.y, key, row.h}, field{button.right() + 5, row.y, row.w - key - 5, row.h};
        if (seen >= 1) search_.draw(app, c, button, field, list_.size(), Act::Notices);
        else {
            layer_.layer_of(c, c.bounds());
            search_.draw(app, layer_, button, field, list_.size(), Act::Notices);
            c.blend(layer_.image(), 0, int(std::lround((seen - 1) * 6)), seen);
        }
        if (list_.empty() && !app.library.games().empty())
            c.text_center(shell_.cx(), shell_.cy() - 2, tr("nenhum jogo com esse nome", "no game by that name"), see_through(app.theme().dim, seen));
    }

    // Position of each game in both views: a hexagonal spiral and a list.
    void lay_out() {
        honey_.assign(list_.size(), {}), rows_.assign(list_.size(), {});
        std::vector<std::pair<int, int>> cells{{0, 0}};
        const std::pair<int, int> ways[] = {{0, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 0}, {1, -1}};
        for (int radius = 1; cells.size() < list_.size(); ++radius) {
            std::pair<int, int> at{radius, 0};
            for (auto [dq, dr] : ways)
                for (int s = 0; s < radius && cells.size() < list_.size(); ++s) cells.push_back(at), at.first += dq, at.second += dr;
        }
        for (size_t i = 0; i < list_.size(); ++i) {
            honey_[i] = {kOrb * (float(cells[i].first) + float(cells[i].second) * 0.5f), kOrb * kRowRatio * float(cells[i].second)};
            rows_[i] = {0, float(i) * (kCardH + kCardGap)};
        }
    }

    void arrange(App& app, const Canvas& c) {
        const int edge = c.w() < 440 ? 8 : 16;
        shell_ = {edge, 46, c.w() - 2 * edge, std::max(60, c.h() - 46 - 17 - hints_height(app))};
        list_w_ = std::clamp(float(shell_.w) - kListMargin, kListMin, kListMax);
    }
    Vec middle() const { return {float(shell_.x) + float(shell_.w) / 2, float(shell_.y) + float(shell_.h) / 2}; }
    Vec model(int i) const { return lerp(honey_[size_t(i)], rows_[size_t(i)], mix_); }
    Vec target() const { return list_.empty() ? Vec{} : model(at_) * -1; }

    Vec squeeze(Vec v) const {  // Compress distances, so more games fit on the screen.
        const float d = v.length();
        if (d <= kCompressStart) return v;
        return v * ((kCompressStart + (d - kCompressStart) * (1 - kCompression)) / d);
    }

    // Moves the games towards their target. A response of 1 is immediate.
    void place(float response) {
        const Vec middle = this->middle();
        const float edge = std::max(kOrb, std::min(float(shell_.w), float(shell_.h)) * kEdgeRatio);
        for (int i = 0; i < int(list_.size()); ++i) {
            Orb& o = orbs_[size_t(i)];
            const float aside = float((i > at_) - (i < at_)) * (kOpenH - kCardH) / 2;  // Makes room for the open card.
            const Vec offset = camera_ + model(i) + Vec{0, aside * mix_}, visual = lerp(squeeze(offset), offset, mix_);
            const float still = (1 - mix_) * (catui::still() ? 0.f : 1.f), phase = float(i) * 1.618f + honey_[size_t(i)].x * 0.014f + honey_[size_t(i)].y * 0.018f;
            const Vec drift = Vec{std::sin(idle_ * 0.75f) * 1.6f, std::cos(idle_ * 0.55f) * 1.2f} * still;
            const Vec bob = Vec{std::cos(idle_ * 0.95f + phase * 0.75f) * 1.1f, std::sin(idle_ * 1.25f + phase) * 1.7f + std::sin(idle_ * 0.55f + phase * 1.3f) * 0.75f} *
                            (still * kBob / 1.7f);
            const Vec to = middle + visual + drift + bob;
            // Use the position without the floating motion, or the size would flicker.
            const float far = visual.length() / edge;
            float honey = lerp(1, kEdgeScale, smooth(0.08f, 1, std::min(far, 1.f)));
            if (i == at_) honey *= kFocusScale;
            float scale = lerp(honey, 1, mix_);
            if (i == at_ && !catui::still()) scale *= (1 + pulse_) * (1 + std::sin(idle_ * 2.6f) * kBreathe * (1 - mix_));
            const float edge_alpha = lerp(1, kEdgeMinAlpha, smooth(kFadeStart, kFadeEnd, far));
            o.at = lerp(o.at, to, response);
            o.scale = lerp(o.scale, scale, response);
            o.alpha = lerp(o.alpha, lerp(edge_alpha, 1, mix_), response);
            const float open = i == at_ ? 1.f : 0.f;
            o.open = lerp(o.open, open, response);
            if (std::fabs(o.open - open) < 0.004f) o.open = open;
            if (o.open <= 0) o.banner = nullptr;
        }
    }

    // Moves the games with the finger and focuses the one in the middle.
    void pan(App& app, Vec by) {
        if (list_.empty()) return;
        panned_ = 0, camera_ = camera_ + Vec{mix_ < 0.5f ? by.x : 0, by.y};
        auto from_middle = [&](int i) { return camera_ + model(i); };
        int best = at_;
        for (int i = 0; i < int(list_.size()); ++i)
            if (from_middle(i).length() < from_middle(best).length()) best = i;
        const Vec off = from_middle(best);
        if (const float most = mix_ < 0.5f ? kOrb * 0.7f : kCardH; off.length() > most) camera_ = camera_ - off * (1 - most / off.length());
        if (best != at_) app.mixer.sfx("nav"), focus(best);
    }

    // Closest game in a direction. In the grid it only considers its neighbors.
    int next(Vec way) const {
        if (mix_ > 0.6f) {
            if (std::fabs(way.y) < std::fabs(way.x) * 0.72f) return at_;
            return std::clamp(at_ + (way.y > 0 ? 1 : -1), 0, int(list_.size()) - 1);
        }
        int best = at_;
        float best_score = 1e9f;
        for (int i = 0; i < int(list_.size()); ++i) {
            const Vec d = honey_[size_t(i)] - honey_[size_t(at_)];
            const float distance = d.length();
            if (i == at_ || distance > kOrb * 1.35f) continue;
            const float along = (d.x * way.x + d.y * way.y) / distance;
            if (along < 0.42f) continue;
            if (const float score = distance * (1 + (1 - along) * 5); score < best_score) best_score = score, best = i;
        }
        return best;
    }

    // Plays the sound of the focused game after a delay, so moving quickly through the list is
    // silent.
    void hear(App& app) {
        const bool rests = !list_.empty() && focused_ >= kHear && app.visible && !busy() && !app.dock.is_open() && !search_.focused;
        const fs::path want = rests ? game_at(app, at_).path : fs::path();
        if (want == heard_) return;
        heard_ = want;
        const fs::path sound = want.empty() ? fs::path() : app.art.sound(SoundPlace::Hover, game_at(app, at_));
        app.mixer.bite(sound == kSilence ? "" : sound.string());
    }

    void focus(int to) {
        at_ = to, focused_ = 0, title_t_ = 0, art_dirty_ = true;
        if (!classic()) return row_.focus(to);
        Orb& chosen = orbs_[size_t(to)];
        chosen.pop = 0;
        if (mix_ < 0.5f) {
            int moved = 0;
            for (int i = 0; i < int(list_.size()) && moved < 6; ++i) {
                const Vec d = honey_[size_t(i)] - honey_[size_t(to)];
                if (i == to || d.length() >= kOrb * 1.55f) continue;
                orbs_[size_t(i)].ripple = 0, orbs_[size_t(i)].away = d * (1 / d.length());
                ++moved;
            }
        }
        art_dirty_ = true;
    }

    void change_view(App& app) {
        list_view_ = !list_view_;
        if (!list_view_ && !search_.query.empty()) search_.clear(), refilter(app);
        title_t_ = 0;
        art_.clear();  // The other view has other sizes.
        mix_from_ = mix_, morph_ = 0, speed_ = impulse_ = {};
        app.mixer.sfx("page");
    }

    void activate(App& app) {
        heard_.clear();
        if (const Game& g = game_at(app, at_); !classic()) {
            if (!horizontal() && g.banner.empty()) return Launching::go(app, &g);
            launching_.start(app, &g, row_.place(), CoverRow::kRound, horizontal() ? app.art.worn(ArtPlace::Library, g.path) : g.banner, horizontal() ? app.art.crop(ArtPlace::Library, g.path) : kBannerCrop);
            if (launching_.running()) scatter_ = 0;
            return;
        }
        // The list has no large image to animate, so go straight to the loading screen.
        if (list_view_ || morph_ >= 0) return Launching::go(app, &game_at(app, at_));
        const Rect from = rect_of(int(at_));
        launching_.start(app, &game_at(app, at_), from, std::min(from.w, from.h) / 2, app.art.worn(ArtPlace::Library, game_at(app, at_).path), app.art.crop(ArtPlace::Library, game_at(app, at_).path));
        pressed_ = 0;
        if (launching_.running()) scatter_ = 0;
    }

    void juice(int i, Vec& move, float& scale, float& alpha) const {
        const Orb& o = orbs_[size_t(i)];
        const bool chosen = i == at_;
        const int from_focus = std::abs(i - at_);
        const float entry = open_ - entry_ - std::min(0.13f, float(from_focus) * 0.026f);
        const float down = i < at_ ? 9.f : i > at_ ? -9.f : 0.f;
        move.y += tween(down, 0, entry, 0.3f, chosen ? back_out : cubic_out);
        scale *= chosen ? (entry < 0.28f ? tween(0.78f, 1.035f, entry, 0.28f, back_out) : tween(1.035f, 1, entry - 0.28f, 0.12f, cubic_out))
                        : tween(0.9f, 1, entry, 0.28f, cubic_out);
        if (o.pop >= 0) scale *= tween(lerp(1.1f, 1.015f, mix_), 1, o.pop, 0.26f, back_out);
        if (o.ripple >= 0) {
            const float k = tween(0, 1, o.ripple, 0.28f, cubic_out);
            move = move + o.away * (2.5f * (1 - k));
            scale *= lerp(0.96f, 1, k);
        }
        if (chosen && pressed_ >= 0)
            scale *= pressed_ < 0.07f ? tween(1, 0.91f, pressed_, 0.07f, back_out)
                     : pressed_ < 0.17f ? tween(0.91f, 1.035f, pressed_ - 0.07f, 0.1f, back_out)
                                        : tween(1.035f, 1, pressed_ - 0.17f, 0.12f, back_out);
        if (scatter_ >= 0) {
            if (chosen) {
                alpha *= 1 - tween(0, 1, scatter_, 0.18f, quint_in_out);
                scale *= tween(1, 0.92f, scatter_, 0.2f, quint_in_out);
            } else {
                Vec d = o.at - orbs_[size_t(at_)].at;
                if (d.length() < 1) d = {0, i < at_ ? -1.f : 1.f};
                const float far = 1 + std::min(0.55f, d.length() / 450);
                move = move + d * (kScatter * far / d.length() * tween(0, 1, scatter_, 0.42f, quint_in_out));
                scale *= tween(1, 0.86f, scatter_, 0.38f, quint_in_out);
                alpha *= 1 - tween(0, 1, scatter_ - 0.04f, 0.34f, quint_in_out);
            }
        }
    }

    float open_of(int i) const { return orbs_[size_t(i)].open; }
    Vec card_of(int i) const { return {std::max(kListMin, list_w_) - kCardSide * (1 - open_of(i)), lerp(kCardH, kOpenH, open_of(i))}; }
    // Fully open or closed and at its final size, so its picture can be kept.
    bool settled(int i, const Rect& r) const {
        const Vec card = card_of(i);
        return (open_of(i) <= 0 || open_of(i) >= 1) && r.w == int(std::lround(card.x)) && r.h == int(std::lround(card.y));
    }
    float scale_of(int i, const Rect& r) const { return float(r.h) / lerp(kOrb, card_of(i).y, mix_); }
    // The picture inside the card of a game, before the scale.
    float disc_side(int i) const { return lerp(kCardH - 10, std::min(kOpenH - 22, card_of(i).x / 4), open_of(i)); }
    float disc_left(int i) const { return lerp(5, 11, open_of(i)); }
    Rect disc_of(int i, const Rect& r, Vec squash = {1, 1}) const {
        const float k = scale_of(i, r), side = lerp(float(r.h), disc_side(i) * k, mix_);
        const float x = lerp(float(r.x) + float(r.w) / 2, float(r.x) + (disc_left(i) + disc_side(i) / 2) * k, mix_), y = float(r.y) + float(r.h) / 2;
        const int w = std::max(2, int(std::lround(side * squash.x))), h = std::max(2, int(std::lround(side * squash.y)));
        return {int(std::lround(x - float(w) / 2)), int(std::lround(y - float(h) / 2)), w, h};
    }
    Rect landing(int& radius) const override {
        if (!classic()) return radius = CoverRow::kRound, row_.place();
        // In the list there is no image to animate to when a game is closed.
        const Rect r = list_.empty() || size_t(at_) >= orbs_.size() || list_view_ ? Rect{} : rect_of(int(at_));
        radius = std::min(r.w, r.h) / 2;
        return r;
    }
    Rect rect_of(int i, Vec move = {}, float scale = 1) const {
        const Vec s = lerp({kOrb, kOrb}, card_of(i), mix_) * (orbs_[size_t(i)].scale * scale), at = orbs_[size_t(i)].at + move;
        const int w = std::max(2, int(std::lround(s.x))), h = std::max(2, int(std::lround(s.y)));
        return {int(std::lround(at.x - float(w) / 2)), int(std::lround(at.y - float(h) / 2)), w, h};
    }

    void draw_game(App& app, Canvas& c, int i, float shell_alpha, int rise) {
        Vec move{0, float(rise)};
        float scale = 1, alpha = orbs_[size_t(i)].alpha * shell_alpha;
        juice(i, move, scale, alpha);
        Rect r = rect_of(i, move, scale);
        if (alpha <= 0.01f || intersect(r.grown(kPad), shell_).w <= 0) return;
        if (morph_ < 0 && alpha > 0.3f && !launching_.running() && !search_.on_screen(app)) {
            auto to = [this, i](App& app) {
                if (search_.focused) search_.focused = false;
                if (i != at_) app.mixer.sfx("nav"), focus(i);
            };
            if (app.spots.pick_pressed(c, r, i, search_.focused ? -1 : at_, to) && i != at_) r = r.moved(0, -2);
            app.spots.right([to](App& app) { to(app), Spots::press(app, Act::Edit); });
        }
        const float k = scale_of(i, r);
        const bool chosen = i == at_, still = (mix_ <= 0 || mix_ >= 1) && (!chosen || focused_ >= 0.44f);
        if (mix_ > 0) draw_card(app, c, i, r, k, alpha, still && mix_ >= 1 && settled(i, r));
        // Fine images can't be cached, the canvas has no copy of them.
        if (still && !fine_of(app, i)) {
            const Rect disc = disc_of(i, r);
            c.blend(kept(i, disc, Part::Disc, [&](Canvas& on, const Rect& at) { draw_orb(app, on, i, at, 1, true); }), disc.x - kPad, disc.y - kPad, alpha);
        } else {
            const float t = focused_;
            Vec squash = t < 0.16f ? lerp(Vec{0.94f, 1.04f}, Vec{1.045f, 0.97f}, back_out(t / 0.16f))
                                   : lerp(Vec{1.045f, 0.97f}, Vec{1, 1}, sine_in_out(std::min(1.f, (t - 0.16f) / 0.28f)));
            if (!chosen) squash = {1, 1};
            draw_orb(app, c, i, disc_of(i, r, squash), alpha, still);
        }
        draw_fetching(app, c, i, r);
        if (chosen) draw_light(app, c, r, k, alpha);
    }
    void draw_fetching(App& app, Canvas& c, int i, const Rect& r) {
        const fs::path& path = game_at(app, i).path;
        const Game* g = app.library.fetching();
        const bool waits = g && g->path == path && !fine_of(app, i);
        if (!waits && !arrival_.fading(path)) return;
        const Rect art = disc_of(i, r);
        const int w = art.w;
        if (!waits) return arrival_.draw(c, art);
        arrival_.keep(c, path, art, w / 2);
        draw_loading(app, c, art.x + w / 2, art.y + w / 2, std::max(5, int(std::lround(float(w) * lerp(0.2f, 0.33f, mix_)))));
    }

    void draw_light(App& app, Canvas& c, const Rect& r, float k, float alpha) {
        const float t = focused_, out = std::round(lerp(0, 2, smooth(0.28f, 1, mix_)) * k), grow = tween(0.95f, 1, t, 0.22f, back_out);
        const float card = smooth(0.12f, 0.62f, mix_);
        const Rect disc = disc_of(at_, r);
        auto to = [&](float a, float b) { return int(std::lround(lerp(a, b, card))); };
        const Rect shape{to(float(disc.x), float(r.x)), to(float(disc.y), float(r.y)), to(float(disc.w), float(r.w)), to(float(disc.h), float(r.h))};
        Rect light = shape.grown(int(out));
        int w = int(float(light.w) * grow), h = int(float(light.h) * grow);
        // Limits the number of glow sizes during the view transition, since each one is generated
        // and cached.
        if (mix_ > 0 && mix_ < 1) w = (w + 4) / 8 * 8, h = (h + 2) / 4 * 4;
        light = {light.cx() - w / 2, light.cy() - h / 2, w, h};
        const float seen = tween(0, 1, t, 0.16f, cubic_out) * alpha;
        if (mix_ < 1) return draw_focus(app, c, light, radius(light, k), seen);
        const int whole_w = int(std::max(kListMin, list_w_)) + 4, whole_h = int(kOpenH) + 4;
        draw_focus_gliding(app, c, layer_, light, {light.cx() - whole_w / 2, light.cy() - whole_h / 2, whole_w, whole_h}, int(kCardRadius), seen);
    }

    int radius(const Rect& r, float k) const { return int(std::lround(lerp(float(std::min(r.w, r.h)) / 2, kCardRadius * k, mix_))); }

    Color body(App& app) const { return mix(app.theme().back, app.theme().panel, 0.55f); }
    static unsigned facts_changes(const App& app) { return app.play_log.changes() + app.cloud_saves.changes() + app.achievements.changes() + app.library.changes(); }
    bool earns(int i) const { return size_t(list_[size_t(i)]) < earning_.size() && earning_[size_t(list_[size_t(i)])]; }
    float facts_room(int i) const {
        const float room = card_of(i).x - disc_left(i) - disc_side(i) - 10 - kNameRoom;
        return room >= kAllFacts ? kAllFacts + (earns(i) && room >= kAllFacts + kWonShort ? kWonShort : 0) : room >= kTimeFacts ? kTimeFacts : 0;
    }
    // Part of the card with the banner, which fades into the rest (draw_face).
    Rect scene_of(int i, const Rect& r) const {
        const float open = open_of(i), facts = facts_room(i) / card_of(i).x;
        const float from = lerp(0.27f, 0.2f, open), to = lerp(facts > 0 ? 1.05f - facts : 1, 1, open);
        const int x = r.x + int(std::lround(float(r.w) * from));
        return {x, r.y, r.x + int(std::lround(float(r.w) * to)) - x, r.h};
    }

    void draw_card(App& app, Canvas& c, int i, const Rect& r, float k, float alpha, bool rests) {
        const float card = smooth(0.12f, 0.62f, mix_) * alpha;
        if (card <= 0) return;
        const int round = radius(r, k);
        const Rect scene = scene_of(i, r);
        const std::shared_ptr<const Image> banner = banner_of(app, i);
        const float lit = orbs_[size_t(i)].lit;
        if (rests && !banner && lit != 0) {
            const Image& whole = kept(i, r, Part::Card, [&](Canvas& on, const Rect& at) {
                on.fill_round(at, body(app), round), draw_blur(app, on, i, scene.moved(at.x - r.x, at.y - r.y), round, 1), draw_face(app, on, i, at, k, 1);
            });
            return c.blend(whole, r.x - kPad, r.y - kPad, card);
        }
        // The face is opaque outside the banner, so there is nothing to see below it.
        if (!rests || lit < 1 || card < 1) c.fill_round(r, see_through(body(app), card), round);
        if (banner) {
            auto [low, made] = lows_.try_emplace(list_[size_t(i)]);
            if (made) low->second = cover_fit(*banner, 128, 32, kBannerCrop);
            c.fine(banner, low->second, scene, round, 1, 0, 0, card * lit, kBannerCrop);
        } else if (lit != 0) draw_blur(app, c, i, scene, round, card);
        if (rests) return c.blend(kept(i, r, Part::Face, [&](Canvas& on, const Rect& at) { draw_face(app, on, i, at, k, 1); }), r.x - kPad, r.y - kPad, card);
        face_.resize(r.w, r.h), face_.clear(0);
        draw_face(app, face_, i, {0, 0, r.w, r.h}, k, smooth(0.6f, 1, mix_) / std::max(0.01f, smooth(0.12f, 0.62f, mix_)));
        c.blend(face_.image(), r.x, r.y, card);
    }

    // Null if there is none. Orb::lit is 0 while it's being read.
    std::shared_ptr<const Image> banner_of(App& app, int i) {
        const fs::path& file = game_at(app, i).banner;
        Orb& o = orbs_[size_t(i)];
        if (file.empty()) return nullptr;
        // Only once the focus rests, so moving quickly through the list doesn't load them all.
        if (!o.banner && i == at_ && (focused_ >= 0.2f || !app.visible)) o.banner = app.art.image(file, kBannerPicture);
        const std::shared_ptr<const Image> image = o.banner ? o.banner : app.art.image(file);
        o.came = image != nullptr;
        if (o.lit < 0) o.lit = image || !app.art.awaits(file) ? 1.f : 0.f;
        else if (!image && !app.art.awaits(file)) o.lit = 1;
        return image;
    }
    // The cover out of focus, for games without a banner.
    void draw_blur(App& app, Canvas& c, int i, const Rect& r, int round, float alpha) {
        auto [blur, made] = blurs_.try_emplace(list_[size_t(i)]);
        const Image& cover = game_at(app, i).cover;
        if (const auto fine = made ? worn(app, i).fine : nullptr; fine || (made && !cover.empty())) blur->second = cover_fit(fine ? *fine : cover, 20, 6);
        if (!blur->second.empty()) c.picture(blur->second, r, round, 1.1f, 0, 0, alpha);
    }

    // Everything over the banner. words: opacity of the text.
    void draw_face(App& app, Canvas& on, int i, const Rect& r, float k, float words) {
        const Theme& t = app.theme();
        const float open = open_of(i);
        const Color back = body(app);
        const int round = radius(r, k);
        const Rect scene = scene_of(i, r);
        const bool facts = facts_room(i) > 0;
        // Fades before the facts too, less as the card opens and the banner reaches its end.
        const float tail = std::min(0.34f, 2 * float(r.right() - scene.right()) / float(r.w));
        std::vector<uint32_t> seen(size_t(r.w), 0);  // Of the banner, by column.
        for (int x = std::max(0, scene.x - r.x); x < std::min(r.w, scene.right() - r.x); ++x) {
            const float at = (float(x + r.x - scene.x) + 0.5f) / float(scene.w);
            const float closed = smooth(0, 0.5f, at) * (facts ? 0.72f : 0.5f), whole = smooth(0, 0.55f, at) * 0.97f;
            seen[size_t(x)] = uint32_t(lerp(closed, whole, open) * (tail > 0 ? 1 - smooth(1 - tail, 1, at) : 1) * 255);
        }
        veil_ = Image(r.w, r.h);
        const Color rim = mix(mix(t.back, t.edge, 0.45f), t.edge, open);
        for (int y = 0; y < r.h; ++y) {
            // Darker at the top, behind the name of the open card.
            const uint32_t left = uint32_t((1 - 0.84f * open * std::pow(std::max(0.f, 1 - float(y) / (float(r.h) * 0.52f)), 0.8f)) * 256);
            const bool corner = y < round || y >= r.h - round;
            for (int x = 0; x < r.w; ++x) {
                if (corner && (x < round || x >= r.w - round) && !in_round(x, y, r.w, r.h, round)) continue;
                const bool edge = x == 0 || y == 0 || x == r.w - 1 || y == r.h - 1 || (corner && (x < round || x >= r.w - round) && on_rim(x, y, r.w, r.h, round));
                veil_.at(x, y) = edge ? rim : (back & 0xffffffu) | (255 - (seen[size_t(x)] * left >> 8)) << 24;
            }
        }
        on.blend(veil_, r.x, r.y);
        auto put = [&](float alpha, auto draw) {
            if (alpha <= 0) return;
            if (alpha >= 1) return draw(on);
            words_.resize(on.w(), on.h()), words_.clear(0);
            draw(words_);
            on.blend(words_.image(), 0, 0, alpha);
        };
        put(words * (1 - smooth(0, 0.45f, open)), [&](Canvas& c) { write_closed(app, c, i, r, k); });
        put(words * smooth(0.45f, 1, open), [&](Canvas& c) { write_open(app, c, i, r, k); });
    }

    struct Facts {
        bool ever;
        std::string time, day;
        CloudSaves::About save;
        std::string won = {};  // Achievements, empty if the game has none.
        bool whole = false;
    };
    Facts facts_of(App& app, int i) const {
        const Played p = app.play_log.of(game_at(app, i));
        CloudSaves::About save = app.cloud_saves.of(app, game_at(app, i));
        // A save says it was played, even where CATui didn't count the time.
        const int64_t last = std::max(p.last, save.time);
        const std::optional<AchievementCount> count = app.achievements.count(game_at(app, i));
        return {last > 0, p.seconds > 0 ? time_text(p.seconds) : "-", day_text(last), std::move(save),
                count ? std::to_string(count->won) + "/" + std::to_string(count->of) : "", count && count->whole()};
    }
    static const char* never() { return tr("nunca jogado", "never played"); }
    static const char* time_label() { return tr("jogado", "played"); }
    static const char* won_label() { return tr("conquistas", "achievements"); }
    static const char* day_label() { return tr("última vez", "last time"); }
    static Color time_ink() { return rgb(0x61de68); }
    static void draw_line(Canvas& c, int x, int y, Color color) { c.fill({x, y, 1, 14}, color); }

    void write_closed(App& app, Canvas& c, int i, const Rect& r, float k) {
        const Theme& t = app.theme();
        const Game& g = game_at(app, i);
        const Facts facts = facts_of(app, i);
        const int room = int(facts_room(i)), x = r.x + int(std::lround((disc_left(i) + disc_side(i) + 10) * k)), y = r.y + r.h / 2;
        const int right = r.right() - (room ? room + 8 : 10);
        c.text(x, y - 10, ellipsis(g.name, right - x), t.text);
        const int after = x + draw_tag(c, x, y + 1, g.system->tag, rgb(g.system->color)) + 6;
        if (!room) {
            const std::string text = facts.ever ? facts.time : never();
            if (after + Canvas::text_width(text) <= right) c.text(after, y + 3, text, t.dim);
            return;
        }
        const int from = r.right() - room - 8, top = y - 7;
        int at = from + 9;
        const int won = room > int(kAllFacts) ? kWonShort : 0;
        if (won) draw_mask(c, mask::trophy, at + 4, y, 1, trophy_color(app)), c.text(at + 13, y - 2, facts.won, facts.whole ? trophy_color(app) : t.text), at += won, draw_line(c, at - 9, top, t.edge);
        if (!facts.ever) return c.text_center(from + won + (room - won) / 2, y - 2, never(), t.dim);
        draw_stat(app, c, at, top, mask::clock, time_label(), facts.time, t.dim), at += kTimeColumn;
        if (room >= int(kAllFacts)) draw_line(c, at - 9, top, t.edge), draw_stat(app, c, at, top, mask::calendar, day_label(), facts.day, t.dim), at += kDayColumn;
        draw_line(c, at - 9, top, t.edge), draw_cloud(c, at - 2, top + 3, facts.save.state);
    }

    void write_open(App& app, Canvas& c, int i, const Rect& r, float k) {
        const Theme& t = app.theme();
        const Game& g = game_at(app, i);
        const Facts facts = facts_of(app, i);
        const int x = r.x + int(std::lround((disc_left(i) + disc_side(i) + 10) * k)), room = r.right() - 10 - x;
        int y = r.y + 14;
        auto name = [&](const std::string& line, Font font) {
            for (const auto& [dx, dy] : {std::pair{1, 1}, {0, 1}, {1, 0}}) c.text(x + dx, y + dy, line, body(app), font);
            c.text(x, y, line, t.text, font);
        };
        if (Canvas::text_width(g.name, Font::Big) <= room) name(g.name, Font::Big), y += 16;
        else {
            const std::vector<std::string> lines = wrap(g.name, room);
            for (size_t n = 0; n < std::min<size_t>(2, lines.size()); ++n, y += 9) name(n == 1 && lines.size() > 2 ? ellipsis(lines[1] + " " + lines[2], room) : lines[n], Font::Small);
            y += 1;
        }
        const int after = x + draw_tag(c, x, y, g.system->tag, rgb(g.system->color)) + 6;
        if (!draw_facts(app, c, x, r.bottom() - 8, room, facts)) draw_cloud(c, after, y, facts.save.state);
    }

    // The facts of a game over its art. Returns false if there is no room for the cloud.
    bool draw_facts(App& app, Canvas& c, int x, int bottom, int room, const Facts& facts) const {
        const Theme& t = app.theme();
        const Color glass = see_through(body(app), 0.8f);
        const int top = bottom - 19;
        if (!facts.ever) {
            const int text = Canvas::text_width(never()), won = facts.won.empty() ? 0 : 27 + Canvas::text_width(facts.won);
            c.fill_round({x, top, text + won + 16, 17}, glass, 4), c.text(x + 8, top + 6, never(), t.text);
            if (won) draw_mask(c, mask::trophy, x + text + 26, top + 8, 1, trophy_color(app)), c.text(x + text + 35, top + 6, facts.won, t.text);
            return true;
        }
        const std::string& save = facts.save.text;
        const int won = facts.won.empty() ? 0 : kWonColumn, words = 5 + std::max(Canvas::text_width(save), Canvas::text_width(tr("na nuvem", "in the cloud")));
        // With the achievements the columns get closer, and the cloud has no text.
        const bool tight = won && room < 8 + kTimeColumn + kDayColumn + won + kCloudW + words + 8;
        const int time = kTimeColumn - 4 * tight, day = kDayColumn - 7 * tight, all = 8 + time + day + won + kCloudW + (tight ? 0 : words) + 8;
        if (room >= all) {
            c.fill_round({x, top - 5, all, 24}, glass, 4);
            int at = x + 8;
            draw_stat(app, c, at, top, mask::clock, time_label(), facts.time, time_ink()), at += time;
            draw_line(c, at - 9, top, t.edge), draw_stat(app, c, at, top, mask::calendar, day_label(), facts.day, t.dim), at += day;
            if (won) draw_line(c, at - 9, top, t.edge), draw_stat(app, c, at, top, mask::trophy, won_label(), facts.won, trophy_color(app)), at += won;
            draw_line(c, at - 9, top, t.edge), draw_cloud(c, at, top + 3, facts.save.state);
            if (!tight) c.text(at + kCloudW + 5, top, "save", t.dim), c.text(at + kCloudW + 5, top + 9, save, t.text);
            return true;
        }
        // A narrow window: one line each.
        const int wide = 12 + std::max(Canvas::text_width(facts.time), Canvas::text_width(facts.day)) + 14, beside = won ? 19 + Canvas::text_width(facts.won) : 0;
        const bool both = beside && wide + beside <= room;
        c.fill_round({x, top - 5, wide + (both ? beside : 0), 26}, glass, 4);
        if (both) draw_mask(c, mask::trophy, x + wide + 2, top + 2, 1, trophy_color(app)), c.text(x + wide + 11, top, facts.won, t.text);
        draw_mask(c, mask::clock, x + 9, top + 2, 1, time_ink()), c.text(x + 18, top, facts.time, t.text);
        draw_mask(c, mask::calendar, x + 9, top + 13, 1, t.dim), c.text(x + 18, top + 11, facts.day, t.text);
        return false;
    }

    // Darkens the art behind the covers and the text, more at the top and the bottom.
    void veil_scene(App& app, Canvas& c) {
        for (int y = 0; y < c.h(); ++y) {
            const float at = float(y) / float(c.h());
            c.fill({0, y, c.w(), 1}, see_through(app.theme().back, std::min(0.9f, 0.40f + 0.38f * smooth(0.5f, 0.95f, at) + 0.25f * (1 - smooth(0, 0.3f, at)))));
        }
    }
    bool row_rests(App& app) const {
        return !classic() && !list_.empty() && row_.still_row() && row_gone() <= 0 && !launching_.running() && !searches() && !app.library.fetching();
    }
    float row_gone() const { return scatter_ >= 0 ? std::min(1.f, scatter_ / 0.25f) : 1 - tween(0, 1, open_ - entry_, 0.24f, cubic_out); }
    void draw_row(App& app, Canvas& c) {
        const int low = horizontal() ? searches() ? search_row(app).bottom() + 4 : shell_.y - 8 : search_row(app).bottom() + 6;
        const int high = horizontal() ? c.h() - 12 - hints_height(app) : shell_.bottom() - 15;
        constexpr int kText = 42;  // Below the covers.
        const int side = horizontal() ? std::max(40, std::min({(high - low) / 2, c.w() * 2 / 5, high - low - kText - 12})) : high - low - 4;
        const int top = horizontal() ? low + (high - low - side - kText) / 2 : low + 2;
        const Rect band = horizontal() ? Rect{0, top, c.w(), side} : Rect{shell_.x + 2, top, shell_.w - 4, side}, seen{band.x, top - 4, band.w, side + 8};
        if (!launching_.running() && !search_.on_screen(app))
            app.spots.pan(c, seen, [this](App& app, float dx, float) { if (row_.drag(dx)) app.mixer.sfx("nav"), focus(row_.at()); }, Act::Left, Act::Right);
        const float leaves = row_gone();
        std::function<void(App&, int)> pick;
        if (!launching_.running() && !search_.on_screen(app))
            pick = [this](App& app, int i) {
                search_.focused = false;
                if (i != at_) app.mixer.sfx("nav"), focus(i);
            };
        row_.draw_row(app, c, seen, band, leaves, pick);
        if (leaves >= 1 || launching_.running() || search_.on_screen(app)) return;
        if (horizontal()) return write_under(app, c, band.bottom() + 13, 1 - leaves);
        open_face(app, c, 1 - leaves);
        const int wide = std::min(200, shell_.w / 2), n = int(list_.size()), thumb = std::max(10, wide / std::max(1, n));
        const Rect track{shell_.cx() - wide / 2, shell_.bottom() - 9, wide, 2};
        c.fill_round(track, mix(app.theme().panel, app.theme().text, 0.16f), 1);
        c.fill_round({track.x + (n > 1 ? (wide - thumb) * at_ / (n - 1) : 0), track.y, thumb, 2}, app.look.accent, 1);
    }

    // Name and facts of the focused game, without a box.
    void write_under(App& app, Canvas& c, int y, float alpha) {
        const Theme& t = app.theme();
        const Game& g = game_at(app, at_);
        const Facts facts = facts_of(app, at_);
        alpha *= tween(0.3f, 1, title_t_, 0.2f, cubic_out);
        const int room = c.w() - 32, rise = int(std::lround(tween(4, 0, title_t_, 0.22f, cubic_out)));
        const Font font = Canvas::text_width(g.name, Font::Big) <= room ? Font::Big : Font::Small;
        const std::string name = ellipsis(g.name, room, font);
        const int x = c.w() / 2 - Canvas::text_width(name, font) / 2, at = y + (font == Font::Big ? 0 : 3) + rise;
        for (const auto& [dx, dy] : {std::pair{1, 1}, {0, 1}, {1, 0}}) c.text(x + dx, at + dy, name, see_through(t.back, alpha * 0.8f), font);
        c.text(x, at, name, see_through(t.text, alpha), font);

        constexpr int kBetween = 14;
        const Color ink = see_through(mix(t.text, t.dim, 0.35f), alpha);
        const int tag = tag_width(g.system->tag), time = 12 + Canvas::text_width(facts.time), day = 12 + Canvas::text_width(facts.day);
        int wide = tag + kBetween + (facts.ever ? time + kBetween + kCloudW : Canvas::text_width(never()));
        const int won = facts.won.empty() ? 0 : 13 + Canvas::text_width(facts.won);
        const bool wins = won && wide + kBetween + won <= room;
        if (wins) wide += kBetween + won;
        const bool days = facts.ever && wide + kBetween + day <= room;
        if (days) wide += kBetween + day;
        int left = c.w() / 2 - wide / 2;
        const int line = y + 19;
        draw_tag(c, left, line, g.system->tag, rgb(g.system->color)), left += tag + kBetween;
        auto trophies = [&] { draw_mask(c, mask::trophy, left + 4, line + 4, 1, see_through(trophy_color(app), alpha)), c.text(left + 13, line + 2, facts.won, ink), left += won + kBetween; };
        if (!facts.ever) return c.text(left, line + 2, never(), ink), left += Canvas::text_width(never()) + kBetween, wins ? trophies() : void();
        draw_mask(c, mask::clock, left + 3, line + 4, 1, ink), c.text(left + 12, line + 2, facts.time, ink), left += time + kBetween;
        if (days) draw_mask(c, mask::calendar, left + 3, line + 4, 1, ink), c.text(left + 12, line + 2, facts.day, ink), left += day + kBetween;
        if (wins) trophies();
        draw_cloud(c, left, line + 1, facts.save.state);
    }

    // Logo, name and facts over the open game of the accordion.
    void open_face(App& app, Canvas& c, float alpha) {
        alpha *= std::clamp((row_.open() - 0.8f) / 0.2f, 0.f, 1.f);
        if (alpha <= 0) return;
        const Theme& t = app.theme();
        const Game& g = game_at(app, at_);
        // Goes with the card while it closes, without leaving it.
        const Rect card = row_.place(), was = c.clip();
        const Rect r{card.x, row_.opened().y, row_.opened().w, row_.opened().h};
        Logo* logo = nullptr;
        if (const auto it = logos_.find(list_[size_t(at_)]); it != logos_.end() && !it->second.file.empty()) logo = &it->second;
        const bool waits = !logos_.count(list_[size_t(at_)]), wears = logo != nullptr;
        const int room = r.w - 24;
        const Image& face = kept(at_, r, wears || waits ? Part::Face : Part::Card, [&](Canvas& on, const Rect& at) {
            const Color back = body(app);
            veil_ = Image(at.w, at.h);
            for (int y = 0; y < at.h; ++y) {
                const float low = 0.72f * smooth(0.5f, 1, float(y) / float(at.h));
                for (int x = 0; x < at.w; ++x)
                    if (in_round(x, y, at.w, at.h, CoverRow::kRound)) veil_.at(x, y) = see_through(back, std::max(low, 0.72f * (1 - smooth(0, 0.62f, float(x) / float(at.w)))));
            }
            on.blend(veil_, at.x, at.y);
            auto write = [&](int x, int y, const std::string& line, Font font) {
                for (const auto& [dx, dy] : {std::pair{1, 1}, {0, 1}, {1, 0}}) on.text(x + dx, y + dy, line, back, font);
                on.text(x, y, line, t.text, font);
            };
            const int x = at.x + 12, bottom = at.bottom() - 8;
            const int tag = bottom - 24 - 14;
            if (!wears && !waits) {  // Its name in the place of the logo.
                const Font font = Canvas::text_width(g.name, Font::Big) <= room ? Font::Big : Font::Small;
                write(x, at.y + 12, ellipsis(g.name, room, font), font);
            } else write(x, tag - 10, ellipsis(g.name, room), Font::Small);
            const Facts facts = facts_of(app, at_);
            const int after = x + draw_tag(on, x, tag, g.system->tag, rgb(g.system->color)) + 6;
            if (!draw_facts(app, on, x, bottom, room, facts)) draw_cloud(on, after, tag, facts.save.state);
        });
        c.set_clip(intersect(was, card));
        c.blend(face, r.x - kPad, r.y - kPad, alpha);
        if (const auto fine = logo ? app.art.image(logo->file) : nullptr) {
            if (logo->small.empty() || logo->high != r.h) logo->small = fit_inside(*fine, std::max(24, r.w * 4 / 9), std::max(16, (r.h - 76) * 9 / 10)), logo->high = r.h;
            c.fine_clear(fine, logo->small, {r.x + 14, r.y + 12, logo->small.w, logo->small.h}, alpha);
        }
        c.set_clip(was);
    }

    // exact: use an orb image generated for this size, for cached drawings. Otherwise a single
    // image is scaled, which is faster for animations.
    void draw_orb(App& app, Canvas& on, int i, const Rect& art, float alpha, bool exact) {
        const Theme& t = app.theme();
        const int w = art.w, h = art.h;
        if (const auto fine = fine_of(app, i)) {
            float seen = alpha;
            if (const auto it = fades_.find(worn(app, i).art.string()); it != fades_.end()) {  // It just came.
                on.fill_round(art, see_through(quiet_color(t), alpha), std::min(w, h) / 2);
                seen *= sine_in_out(std::min(1.f, it->second / kArtComes));
            }
            on.fine(fine, picture(app, i), art, std::min(w, h) / 2, 1, 0, 0, seen, worn(app, i).crop);
            if (exact) on.blend(ball(w, h), art.x - kPad, art.y - kPad, alpha);
            else {
                const Image& p = picture(app, i);
                const int pad_x = kPad * w / p.w, pad_y = kPad * h / p.h;
                on.blend(ball(p.w, p.h), Rect{art.x - pad_x, art.y - pad_y, w + 2 * pad_x, h + 2 * pad_y}, alpha);
            }
        } else if (exact) {
            const Game& g = game_at(app, i);
            // Drawn at its size, or the name would be blurred.
            const bool plain = g.cover.empty() && g.wears(app.art.worn(ArtPlace::Library, g.path)).empty();
            on.picture(plain ? game_picture(app, list_[size_t(i)], g.name, w, h) : picture(app, i), art, std::min(w, h) / 2, 1, 0, 0, alpha);
            on.blend(ball(w, h), art.x - kPad, art.y - kPad, alpha);
        } else on.picture(sphere(app, i), art, std::min(w, h) / 2, 1, 0, 0, alpha);
    }

    // Shading that makes a circle look like a sphere, cached by size: light from the top left,
    // outline and shadow. Grayscale with alpha.
    const Image& ball(int w, int h) {
        if (auto it = balls_.find({w, h}); it != balls_.end()) return it->second;
        if (balls_.size() > 200) balls_.clear();
        Image out(w + 2 * kPad, h + 2 * kPad);
        const int radius = std::min(w, h) / 2;
        const float lx = -0.45f, ly = -0.6f, lz = 0.66f;
        for (int y = -kPad; y < h + kPad; ++y)
            for (int x = -kPad; x < w + kPad; ++x) {
                float dark = 0, shine = 0;
                if (in_round(x, y, w, h, radius)) {
                    const float nx = (float(x) + 0.5f - float(w) / 2) / (float(w) / 2), ny = (float(y) + 0.5f - float(h) / 2) / (float(h) / 2);
                    const float r2 = std::min(1.f, nx * nx + ny * ny), nz = std::sqrt(1 - r2);
                    const float lit = nx * lx + ny * ly + nz * lz;
                    dark = lit > 0.8f ? 0 : lit > 0.55f ? 0.12f : lit > 0.25f ? 0.26f : lit > 0 ? 0.4f : 0.5f;
                    const bool rim = !in_round(x - 1, y, w, h, radius) || !in_round(x + 1, y, w, h, radius) || !in_round(x, y - 1, w, h, radius) ||
                                     !in_round(x, y + 1, w, h, radius);
                    if (rim) dark = 0.6f, shine = 0;
                } else if (in_round(x + 1, y - 3, w - 2, h, radius)) dark = 0.24f;
                // Encode both darkening and highlights in one color with alpha.
                const float keep = (1 - dark) * (1 - shine), a = 1 - keep;
                if (a <= 0) continue;
                const uint32_t grey = uint32_t(std::clamp(255 * shine / a, 0.f, 255.f));
                out.at(x + kPad, y + kPad) = see_through(grey * 0x010101u, a);
            }
        return balls_[{w, h}] = std::move(out);
    }

    const Image& sphere(App& app, int i) {
        auto [it, made] = spheres_.try_emplace(list_[size_t(i)]);
        if (made) {
            const Image& p = picture(app, i);
            Canvas one;
            one.resize(p.w, p.h), one.clear(0);
            one.picture(p, {0, 0, p.w, p.h}, p.w / 2, 1, 0, 0);
            one.blend(ball(p.w, p.h), -kPad, -kPad);
            it->second = one.image();
        }
        return it->second;
    }

    struct Worn {
        std::shared_ptr<const Image> fine;
        Crop crop;
        fs::path art;
        bool waits = false;  // Being read.
    };
    const Worn& worn(App& app, int i) {
        auto [it, made] = fines_.try_emplace(list_[size_t(i)]);
        if (made) {
            const fs::path& game = game_at(app, i).path;
            if (const fs::path& art = game_at(app, i).wears(app.art.worn(ArtPlace::Library, game)); !art.empty()) it->second.fine = app.art.image(art), it->second.art = art, it->second.waits = !it->second.fine && app.art.awaits(art);
            it->second.crop = app.art.crop(ArtPlace::Library, game);
        }
        return it->second;
    }
    std::shared_ptr<const Image> fine_of(App& app, int i) {
        const Worn& w = worn(app, i);
        if (w.fine && moves(w.art))
            if (auto frame = moving_frame(app, moving_, w.art)) return frame;
        return w.fine;
    }

    // Generates all missing images in parallel. When the library opens there are about 40, at 0.6
    // ms each.
    void make_pictures(App& app) {
        batched_ = true;
        struct Ask {
            int game;
            std::shared_ptr<const Image> worn;
            const Image* cover;
            Crop crop;
            Image made;
        };
        std::vector<Ask> asks;
        for (int i : order_) {
            if (pictures_.count(list_[size_t(i)])) continue;
            Vec move{};
            float scale = 1, alpha = 1;
            juice(i, move, scale, alpha);
            if (intersect(rect_of(i, move, scale).grown(kPad), shell_).w <= 0) continue;
            const Game& g = game_at(app, i);
            const fs::path& art = g.wears(app.art.worn(ArtPlace::Library, g.path));
            auto worn = art.empty() ? nullptr : app.art.image(art);
            const Crop& crop = this->worn(app, i).crop;
            if (const Image* before = worn ? app.art.fitted_before(worn, kOrbPicture, kOrbPicture, crop) : nullptr) pictures_[list_[size_t(i)]] = *before;
            else if (worn || (!g.cover.empty() && !app.art.awaits(art))) asks.push_back({list_[size_t(i)], worn, worn ? nullptr : &g.cover, crop, {}});
        }
        if (asks.size() < 4) return;  // Not worth it for a few.
        const size_t n = std::min<size_t>({asks.size() / 4, 6, std::max(1u, std::thread::hardware_concurrency() / 2)});
        auto make = [&](size_t from) {
            for (size_t a = from; a < asks.size(); a += n) asks[a].made = cover_fit(asks[a].worn ? *asks[a].worn : *asks[a].cover, kOrbPicture, kOrbPicture, asks[a].crop);
        };
        std::vector<std::thread> helpers;
        for (size_t t = 1; t < n; ++t) helpers.emplace_back(make, t);
        make(0);
        for (std::thread& h : helpers) h.join();
        for (Ask& a : asks) {
            if (a.worn) app.art.keep_fitted(a.worn, a.crop, a.made);
            pictures_[a.game] = std::move(a.made);
        }
    }

    const Image& picture(App& app, int i) {
        if (!batched_ && !pictures_.count(list_[size_t(i)])) make_pictures(app);
        auto [it, made] = pictures_.try_emplace(list_[size_t(i)]);
        if (made) {
            it->second = game_picture(app, list_[size_t(i)], game_at(app, i).name, kOrbPicture, kOrbPicture, app.art.worn(ArtPlace::Library, game_at(app, i).path), worn(app, i).crop);
        }
        return it->second;
    }

    enum class Part { Disc, Face, Card };  // Card: with its background.
    template <class Paint>
    const Image& kept(int i, const Rect& r, Part part, Paint paint) {
        if (art_.size() > 300) art_.clear();
        const std::tuple key{list_[size_t(i)], r.w, r.h, part};
        if (auto it = art_.find(key); it != art_.end()) return it->second;
        Canvas one;
        one.resize(r.w + 2 * kPad, r.h + 2 * kPad), one.clear(0);
        paint(one, Rect{kPad, kPad, r.w, r.h});
        return art_[key] = one.image();
    }

    void set_art() {
        const int now = list_.empty() ? -1 : list_[size_t(at_)];
        if (now == art_of_) return;
        art_from_ = art_t_ < kArtFade ? -1 : art_of_;
        art_of_ = now, art_t_ = 0;
    }
    const Image& room_art(App& app, int game) {
        const Rect inside = shell_.grown(-1);
        const std::tuple key{game, inside.w, inside.h, app.settings.dark};
        if (auto it = rooms_.find(key); it != rooms_.end()) return it->second;
        if (rooms_.size() > 6) rooms_.clear();
        const Game& g = app.library.games()[size_t(game)];
        Image small = g.cover.empty() ? Image() : cover_fit(g.cover, std::max(4, inside.w / 12), std::max(4, inside.h / 12));
        Canvas one;
        one.resize(inside.w, inside.h), one.clear(0);
        if (small.empty()) return rooms_[key] = one.image();
        {
            const Color tint = app.settings.dark ? rgb(0x0e0e13) : app.theme().panel;
            // Saturation 2, brightness 0.72, contrast 1.34, then 64% of the tint.
            for (Color& p : small.px) {
                float ch[3] = {float(p & 255), float(p >> 8 & 255), float(p >> 16 & 255)};
                const float grey = ch[0] * 0.299f + ch[1] * 0.587f + ch[2] * 0.114f;
                for (float& v : ch) v = std::clamp(((grey + (v - grey) * 2) * 0.72f - 128) * 1.34f + 128, 0.f, 255.f);
                p = mix(rgb(uint32_t(ch[0]) << 16 | uint32_t(ch[1]) << 8 | uint32_t(ch[2])), tint, 0.64f);
            }
            one.picture(small, {0, 0, inside.w, inside.h}, app.look.panel(), 1.1f, 0, 0);
        }
        Image out = one.image();
        const float feather = float(std::min(inside.w, inside.h)) * 0.25f;
        for (int y = 0; y < inside.h; ++y)
            for (int x = 0; x < inside.w; ++x) {
                const float d = std::min({float(x), float(y), float(inside.w - 1 - x), float(inside.h - 1 - y)});
                const float a = std::pow(std::clamp(d / feather, 0.f, 1.f), 1.3f) * 0.44f;
                Color& p = out.at(x, y);
                p = see_through(p, float(p >> 24) / 255 * a);
            }
        return rooms_[key] = std::move(out);
    }

    void draw_header(App& app, Canvas& c) {
        const Theme& t = app.theme();
        const std::string kind = systems_[size_t(system_)] ? systems_[size_t(system_)]->name : tr("todos", "all");
        char which[16];
        std::snprintf(which, sizeof which, "%02d/%02d", system_ + 1, int(systems_.size()));
        const int keys = key_width(app, Act::PrevPage) + key_width(app, Act::NextPage);
        const int w = std::max(130, keys + 8 + 8 + std::max(Canvas::text_width(kind), Canvas::text_width(tr("categoria", "category"))) + 12 + Canvas::text_width(which) + 8 + 8);
        const Rect bar{shell_.right() - w, 12, w, 26};
        draw_panel(app, c, bar);
        app.spots.button(c, bar, Act::NextPage);
        draw_key(app, c, Act::PrevPage, bar.x + 7, bar.y + 7);
        const int x = bar.x + 7 + key_width(app, Act::PrevPage) + 8;
        c.text(x, bar.y + 6, tr("categoria", "category"), t.dim);
        c.text(x, bar.y + 15, kind, t.text);
        const int e = bar.right() - 7 - key_width(app, Act::NextPage);
        draw_key(app, c, Act::NextPage, e, bar.y + 7);
        c.text(e - 8 - Canvas::text_width(which), bar.y + 11, which, t.dim);
        draw_title(app, c, {shell_.x, bar.y - app.player_bubble.above(), bar.x - 8 - shell_.x, bar.h});
    }

    // The focused game with its facts, or the library itself in the list, where the cards have them.
    void draw_title(App& app, Canvas& c, const Rect& most) {
        const Theme& t = app.theme();
        const bool game = !list_.empty() && !listed();
        const std::string title = game ? game_at(app, at_).name : tr("biblioteca", "library");
        const size_t n = list_.size();
        const std::string under = game ? game_at(app, at_).system->name : std::to_string(n) + (n == 1 ? tr(" jogo", " game") : tr(" jogos", " games"));
        const Facts facts = game ? facts_of(app, at_) : Facts{};
        // The facts that leave enough room for the title.
        constexpr int kLeast = 110, kEdge = 9;
        if (most.w < kLeast / 2) return;
        const int time = game && facts.ever ? 2 * kEdge + std::max(stat_width(time_label(), facts.time), stat_width("", "00 h 00 min")) : 0;
        const int day = time ? 2 * kEdge + stat_width(day_label(), facts.day) : 0, cloud = time ? 2 * kEdge + kCloudW : 0;
        const int won = facts.won.empty() ? 0 : 2 * kEdge + stat_width(won_label(), facts.won);
        const bool wins = won && most.w - 2 * kEdge - kLeast >= won;
        const int room = most.w - 2 * kEdge - kLeast - (wins ? won : 0);
        const bool clouds = time && room >= time + cloud, days = clouds && room >= time + day + cloud, times = time && room >= time;
        const int none = game && !facts.ever && room >= Canvas::text_width(never()) + 2 * kEdge ? Canvas::text_width(never()) + 2 * kEdge : 0;
        const int taken = none + (wins ? won : 0) + (times ? time : 0) + (days ? day : 0) + (clouds ? cloud : 0), wide = most.w - 2 * kEdge - taken;
        const Rect bar{most.x, most.y, taken ? most.w : std::min(most.w, 2 * kEdge + std::max(Canvas::text_width(title), Canvas::text_width(under))), most.h};
        draw_panel(app, c, bar);

        const int fall = int(std::lround(tween(-5, 0, title_t_, 0.22f, back_out) / 2)), fall_small = int(std::lround(tween(-3, 0, title_t_, 0.22f, back_out) / 2));
        const Color ink = see_through(t.text, tween(0.5f, 1, title_t_, 0.16f, cubic_out)), quiet = see_through(t.dim, tween(0.4f, 1, title_t_, 0.18f, cubic_out));
        const int x = bar.x + kEdge;
        const std::vector<std::string> lines = Canvas::text_width(title) <= wide || !game ? std::vector<std::string>{} : wrap(title, wide);
        if (lines.size() < 2) {
            // The same lines as the category, which leave room for accents.
            c.text(x, bar.y + 6 + fall, ellipsis(title, wide), ink);
            c.text(x, bar.y + 15 + fall_small, ellipsis(under, wide), quiet);
        } else {
            const System& system = *game_at(app, at_).system;
            const std::string rest = ellipsis(lines.size() > 2 ? lines[1] + " " + lines[2] : lines[1], wide - tag_width(system.tag) - 6);
            c.text(x, bar.y + 6 + fall, lines[0], ink), c.text(x, bar.y + 15 + fall_small, rest, ink);
            draw_tag(c, x + Canvas::text_width(rest) + 6, bar.y + 13 + fall_small, system.tag, rgb(system.color));
        }

        int at = bar.right() - taken;
        const int top = bar.y + 6;
        auto part = [&](int w) { return draw_line(c, at, top, t.edge), std::exchange(at, at + w) + kEdge; };
        if (none) c.text(part(none), top + 5, never(), t.dim);
        if (times) draw_stat(app, c, part(time), top, mask::clock, time_label(), facts.time, time_ink());
        if (days) draw_stat(app, c, part(day), top, mask::calendar, day_label(), facts.day, t.dim);
        if (wins) draw_stat(app, c, part(won), top, mask::trophy, won_label(), facts.won, trophy_color(app));
        if (clouds) draw_cloud(c, part(cloud), top + 3, facts.save.state);
    }

    std::vector<const System*> systems_;  // nullptr stands for all systems.
    std::vector<int> list_;
    std::vector<Orb> orbs_;
    std::vector<Vec> honey_, rows_;
    const LibraryMode mode_;
    CoverRow row_{mode_};
    struct Logo {
        fs::path file;
        Image small;
        int high = 0;  // Of the card it was made for.
    };
    std::map<int, Logo> logos_;
    std::map<int, Image> pictures_, spheres_;
    std::vector<int> order_;
    bool batched_ = false;
    std::map<int, Worn> fines_;
    std::map<int, Image> lows_, blurs_;  // Small copies of the banners, and covers out of focus.
    Image veil_;
    Canvas face_, words_;
    std::future<std::vector<GameSaves>> older_;  // Saves from before the play log.
    unsigned played_ = 0;  // facts_changes
    std::vector<bool> earning_;  // Games with achievements, in the order of the library.
    std::map<std::string, float> fades_;  // Pictures that just came, since when.
    fs::path focus_path_;
    unsigned art_changes_ = 0, arrived_ = 0;
    Arrival arrival_;
    static inline std::map<std::pair<int, int>, Image> balls_;  // Shared, they're the same every time.
    Still back_;
    Spots::Kept back_spots_;
    std::map<std::tuple<int, int, int, Part>, Image> art_;
    std::map<std::tuple<int, int, int, bool>, Image> rooms_;
    Canvas layer_;
    Launching launching_;
    GameEdit game_edit_;
    SearchField search_;
    std::vector<std::string> keys_;
    Rect shell_;
    Vec camera_, speed_, impulse_;
    float panned_ = 1;  // Seconds since it was moved with a finger.
    float list_w_ = kListMax, mix_ = 0, mix_from_ = 0, morph_ = -1, pulse_ = 0, idle_ = 0;
    static constexpr float kHear = 0.45f;  // Delay before playing the sound of a game.
    fs::path heard_;
    std::map<std::string, Showing> moving_;
    float open_ = 0, entry_ = 0, focused_ = 0, title_t_ = 1, pressed_ = -1, scatter_ = -1, art_t_ = 1;
    int system_ = 0, at_ = 0, art_of_ = -1, art_from_ = -1, look_ = -1;
    bool snap_ = true, dark_ = true, art_dirty_ = true;
    // Static, so the view is remembered while the app is running.
    static inline bool list_view_ = false;
};

}  // namespace

std::unique_ptr<Screen> make_library(App& app, const fs::path& focus) { return std::make_unique<LibraryScreen>(app, focus); }

}  // namespace catui
