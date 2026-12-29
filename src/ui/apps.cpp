// The other apps of the device, while CATui is its home screen (core/launcher).
#include <algorithm>

#include "core/launcher.hpp"
#include "ui/app_edit.hpp"
#include "ui/entrance.hpp"
#include "ui/media_grid.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

class AppsScreen final : public Screen {
public:
    const char* name() const override { return "apps"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool busy() const override { return edit_.is_open(); }
    bool typing() const override { return search_.focused || edit_.typing(); }
    bool goes_back() const override { return busy() || search_.focused || !search_.query.empty(); }

    Json place() const override { return Json(Json::Object{{"screen", "apps"}, {"app", shown_.empty() ? wanted_ : focused().id}}); }
    AppsScreen(App& app, const std::string& focus) : wanted_(focus) { fill(app), grid_.start(at_); }

    void act(App& app, Act a) override {
        if (edit_.is_open()) return edit_.act(app, a);
        if (search_.focused) {
            if (search_.act(app, a)) filter();
            return;
        }
        if (a == Act::Menu) return app.dock.open(app);
        if (a == Act::Back) {
            if (!search_.query.empty()) return search_.clear(), filter(), app.mixer.sfx("back");
            // Some TV remotes have no menu button, or the system keeps it.
            return app.input.remote() ? app.dock.open(app) : void();
        }
        if (a == Act::Notices || (a == Act::Ok && on_field_)) return search_.focus(app);
        if (on_field_) {
            if (a == Act::Down && !shown_.empty()) on_field_ = false, app.mixer.sfx("nav");
            return;
        }
        const int n = int(shown_.size());
        if (a == Act::Ok) {
            app.mixer.sfx("launch");
            app.library.pause(), app.app_art.pause();
            Handoff from;
            app.canvas.put_backdrop(), from.under = app.canvas.keep();
            app.show(make_opening(app, app.app_art.as_game(focused()), focused().name, focused().picture, [one = focused()] { return launcher::open(one); }, std::move(from)));
        } else if (a == Act::Edit) edit_.open(app, focused());
        else if (const int to = grid_.go(a, at_, n); to != at_) at_ = to, app.mixer.sfx("nav");
        // TV remotes have no button for the search, so it can also be reached from the first row.
        else if (a == Act::Up) on_field_ = true, app.mixer.sfx("nav");
    }

    void update(App& app, double dt) override {
        // It can also be turned off in the settings of the system.
        if (!launcher::on()) return app.show(make_home(app));
        entrance_.update(app.look, dt);
        if (changes_ != launcher::changes()) fill(app);
        if (art_ != app.app_art.changes()) art_ = app.app_art.changes(), forget();
        edit_.update(app, dt);
        if (edit_.take_changed()) forget();
        if (search_.update(app, dt)) filter();
        grid_.update(on_field_ ? -1 : at_, dt);
    }

    void draw(App& app, Canvas& c) override {
        const Rect main{16, kTop, c.w() - 32, c.h() - 12 - kTop};
        // Cache everything but the clock and the light of the focus while nothing else moves.
        const bool rests = entrance_.done() && !search_.focused && !apps_.empty() && grid_.rests();
        Still::Key key;
        if (rests)
            key = {c.w(), c.h(), app.settings.dark, app.look.version, int(std::hash<std::string>{}(app.settings.tint)), portuguese(), app.input.using_gamepad(), app.input.touching(),
                   int(std::hash<std::string>{}(app.input.prompt(Act::Ok))), app.player_bubble.above(), at_, on_field_, int(shown_.size()),
                   int(std::hash<std::string>{}(search_.query)), int(changes_), int(app.art.arrived()), forgotten_, grid_.scrolled()};
        app.spots.still(back_, back_spots_, c, key, [&] {
            draw_pattern(app, c);
            if (rests) draw_head(app, c), draw_main(app, c, main, false);
        });
        entrance_.piece(c, {0, 0, c.w(), kTop - 4}, turn::player, [&](Canvas& on) {
            if (!rests) draw_head(app, on);
            draw_clock(app, on, c.w() - 16);
        });
        entrance_.piece(c, main.grown(14), turn::panel, [&](Canvas& on) {
            if (!rests) return draw_main(app, on, main, true);
            const Rect body = body_of(app, main);
            if (on_field_) draw_focus(app, on, field_of(app, body), std::max(2, app.look.key()));
            else grid_.draw_light(app, on, grid_of(body));
        });
        edit_.draw(app, c);
        draw_opening(app, c, entrance_.time());
    }

private:
    static constexpr int kTop = 58, kMargin = 16;
    static Rect body_of(App& app, const Rect& main) { return {main.x + kMargin, main.y + 10, main.w - 2 * kMargin, main.h - hints_height(app) - 20}; }
    static Rect field_of(App& app, const Rect& body) {
        const int from = key_width(app, Act::Notices) + 5;
        return {body.x + from, body.y, body.w - from, 18};
    }
    static Rect grid_of(const Rect& body) { return {body.x, body.y + 28, body.w, body.h - 28}; }

    void draw_head(App& app, Canvas& c) {
        const Theme& t = app.theme();
        const int up = app.player_bubble.above(), room = clock_rect(app, c.w() - 16).x - 72;
        draw_place_icon(app, c, {16, 12 - up, 34, 34}, kAppsColor, icon::robot);
        const bool told = room >= 90 && !shown_.empty();
        c.text(60, (told ? 17 : 24) - up, "apps", t.text, Font::Big);
        if (told) c.text(60, 33 - up, ellipsis(focused().name, room), t.dim);
    }

    void draw_main(App& app, Canvas& c, const Rect& main, bool lit) {
        const Theme& t = app.theme();
        const int high = hints_height(app), foot = main.bottom() - high;
        const Rect body = body_of(app, main);
        draw_panel(app, c, main);
        if (search_.on_screen(app)) search_.draw_typing(app, c, body, tr("digite o nome do app", "type the name of the app"));
        else draw_list(app, c, body, lit);
        std::vector<Hint> buttons = search_.focused ? search_.hints(app) : hints();
        fit_hints(app, buttons, main.w);
        if (!search_.focused) add_menu_hint(app, buttons, main.w + 4);
        c.fill({main.x + 8, foot - 1, main.w - 16, 1}, mix(t.panel, t.text, 0.12f));
        draw_hint_row(app, c, buttons, main.right() - hints_width(app, buttons), foot, high);
    }

    const launcher::DeviceApp& focused() const { return apps_[size_t(shown_[size_t(at_)])]; }

    std::vector<Hint> hints() const {
        std::vector<Hint> out{{Act::Notices, tr("pesquisar", "search")}};
        if (!shown_.empty() && !on_field_) out = {{Act::Edit, tr("editar", "edit")}, out[0], {Act::Ok, tr("abrir", "open")}};
        return out;
    }

    void fill(App& app) {
        const std::string before = shown_.empty() ? wanted_ : focused().id;
        const bool first = apps_.empty();
        changes_ = launcher::changes(), art_ = app.app_art.changes(), apps_ = launcher::apps();
        tiles_.assign(apps_.size(), {});
        filter();
        for (size_t i = 0; i < shown_.size(); ++i)
            if (apps_[size_t(shown_[i])].id == before) at_ = int(i);
        if (first) grid_.start(at_);
    }

    void forget() {
        ++forgotten_;
        for (AppTile& t : tiles_) t.forget();
    }

    void filter() {
        const std::string want = search_key(search_.query);
        shown_.clear(), at_ = 0;
        for (size_t i = 0; i < apps_.size(); ++i)
            if ((search_key(apps_[i].name) + " " + search_key(apps_[i].title)).find(want) != std::string::npos) shown_.push_back(int(i));
        on_field_ = shown_.empty() && !apps_.empty();
        grid_.light(0);
    }

    void draw_list(App& app, Canvas& c, const Rect& r, bool lit) {
        const Rect field = field_of(app, r), grid = grid_of(r);
        search_.draw(app, c, {r.x, r.y, field.x - 5 - r.x, 18}, field, shown_.size(), Act::Notices);
        if (lit && on_field_ && !search_.focused) draw_focus(app, c, field, std::max(2, app.look.key()));
        if (apps_.empty()) return draw_loading(app, c, grid.cx(), grid.cy(), 9);
        if (shown_.empty()) return c.text_center(grid.cx(), grid.y + 24, tr("nenhum app com esse nome", "no app by that name"), app.theme().dim);
        grid_.draw(app, c, grid, int(shown_.size()), on_field_ ? -1 : at_, MediaGrid::Wide, kMargin,
                   [this](App&, int i) { at_ = i, on_field_ = search_.focused = false; },
                   [&](int i, const Rect& at, float near) { tiles_[size_t(shown_[size_t(i)])].draw(app, c, apps_[size_t(shown_[size_t(i)])], at, 4, near); }, {}, lit, Act::Edit);
    }

    Entrance entrance_;
    MediaGrid grid_;
    SearchField search_;
    std::vector<launcher::DeviceApp> apps_;
    std::vector<AppTile> tiles_;  // Same order as apps_.
    std::string wanted_;  // To focus once the list comes.
    AppEdit edit_;
    std::vector<int> shown_;  // Indices of apps_, after the search.
    unsigned changes_ = 0, art_ = 0;
    int at_ = 0;
    int forgotten_ = 0;  // Incremented when the art of a tile changes.
    bool on_field_ = false;
    Still back_;
    Spots::Kept back_spots_;
};

}  // namespace

std::unique_ptr<Screen> make_apps(App& app, const std::string& focus) { return std::make_unique<AppsScreen>(app, focus); }

}  // namespace catui
