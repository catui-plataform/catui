#include "ui/dock.hpp"

#include <algorithm>
#include <utility>
#include <cmath>

#include "core/launcher.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

// Add new screens here. Order and colors match the Godot version.
struct Place {
    const char* screen;
    Shape icon;
    Color color;
    std::unique_ptr<Screen> (*make)(App&);  // nullptr if the screen isn't implemented yet.
    bool (*shown)(const App&) = nullptr;  // nullptr if it always is.
    bool here(const App& app) const { return !shown || shown(app); }
};
const Place kPlaces[] = {
    {"home", icon::house, rgb(0x66e05c), [](App& app) { return make_home(app); }},
    {"library", icon::pad, rgb(0x80848c), [](App& app) { return make_library(app, app.on("play") ? app.open_game()->open_game()->path : fs::path()); }},
    {"apps", icon::robot, kAppsColor, [](App& app) {
         if constexpr (launcher::kBuilt) return make_apps(app);
         else return make_home(app);
     }, [](const App&) { return launcher::on(); }},
    {"achievements", icon::cup, rgb(0xffc61a), nullptr},
    {"profile", icon::person, rgb(0x6c42b4), [](App& app) { return make_profile_page(app); }, [](const App& app) { return app.account.in(); }},
    {"settings", icon::gears, kSettingsColor, [](App& app) { return make_settings(app); }},
};
constexpr int kPlacesCount = int(std::size(kPlaces)), kAround = 6, kGame = -1;

}  // namespace

void Dock::open(App& app) {
    open_ = true, shown_ = 0, at_ = 0;
    order_.clear(), picture_ = {}, fine_ = nullptr, crop_ = {}, quick_open_ = false, quick_t_ = 1;
    Screen* game = app.open_game();
    if (game) {
        order_.push_back(kGame);
        const auto& games = app.library.games();
        int index = -1;
        for (size_t i = 0; i < games.size(); ++i)
            if (games[i].path == game->open_game()->path) index = int(i);
        const int size = int(std::lround(app.look.dock_size * app.look.dock_zoom));
        const fs::path& path = game->open_game()->path;
        const fs::path art = app.art.worn(ArtPlace::Dock, path);
        crop_ = app.art.crop(ArtPlace::Dock, path);
        picture_ = game_picture(app, index, game->open_game()->name, size, size, art, crop_);
        if (const fs::path& worn = game->open_game()->wears(art); !worn.empty()) fine_ = app.art.image_now(worn);
    }
    for (int i = 0; i < kPlacesCount; ++i) {
        if (!kPlaces[i].here(app)) continue;
        if (app.on(kPlaces[i].screen)) at_ = count();
        order_.push_back(i);
    }
    if (app.on("play")) at_ = 0;
    out_.assign(size_t(count()), 0.f);
    rest_.drop();
    app.mixer.sfx("open");
}

void Dock::act(App& app, Act a) {
    if (panel_.is_open()) {
        panel_.act(app, a);
        rest_.drop();
        if (!panel_.is_open()) quick_open_ = true, quick_t_ = 0;
        return;
    }
    const bool game = order_[size_t(at_)] == kGame;
    if (quick_open_) {
        if (!quick_under_.empty() || (a != Act::Left && a != Act::Right && a != Act::PrevPage && a != Act::NextPage)) return quick_act(app, a);
        quick_open_ = false, quick_t_ = 0;
    }
    const bool back = a == Act::Back || a == Act::Menu;
    if (back) close(), app.mixer.sfx("back");
    else if (a == Act::Ok) choose(app);
    else if (a == Act::Edit && game) {
        if (Screen* open = app.open_game()) {
            quick_.clear();
            open->game_menu(app, quick_);
            quick_open_ = !quick_.empty(), pick_ = 0, quick_t_ = 0, quick_under_.clear();
            app.mixer.sfx("open");
        }
    } else if (const int way = a == Act::Left || a == Act::PrevPage ? -1 : a == Act::Right || a == Act::NextPage ? 1 : 0) {
        at_ = (at_ + way + count()) % count();
        app.mixer.sfx("nav");
    }
}

void Dock::quick_act(App& app, Act a) {
    const int n = int(quick_.size());
    if (a == Act::Back && !quick_under_.empty()) quick_ = std::exchange(quick_under_, {}), pick_ = pick_under_, quick_t_ = 0.1f, app.mixer.sfx("back");
    else if (a == Act::Back || a == Act::Menu || a == Act::Edit) quick_open_ = false, quick_t_ = 0, app.mixer.sfx("back");
    else if (!quick_under_.empty() && a != Act::Ok) {
        const int way = a == Act::Left || a == Act::Up || a == Act::PrevPage ? -1 : a == Act::Right || a == Act::Down || a == Act::NextPage ? 1 : 0;
        if (const int to = std::clamp(pick_ + way, 0, n - 1); to != pick_) pick_ = to, app.mixer.sfx("nav");
    } else if (a == Act::Up || a == Act::Down) pick_ = (pick_ + (a == Act::Up ? -1 : 1) + n) % n, app.mixer.sfx("nav");
    else if (a == Act::Ok && quick_[size_t(pick_)].change) {
        quick_[size_t(pick_)].change(1);
        rest_.drop();
        app.mixer.sfx("nav");
    } else if (a == Act::Ok && quick_[size_t(pick_)].inside) {
        int first = 0;
        std::vector<Menu::Item> inside = quick_[size_t(pick_)].inside(first);
        pick_under_ = pick_, quick_under_ = std::exchange(quick_, std::move(inside)), pick_ = first, slot_x_ = float(first), faces_w_ = 0, quick_t_ = 0;
        app.mixer.sfx("open");
    } else if (a == Act::Ok && !quick_[size_t(pick_)].run) app.mixer.sfx("back");
    else if (a == Act::Ok) {
        app.mixer.sfx("ok");
        // Copy it, since it may close the dock and destroy the menu.
        const auto run = quick_[size_t(pick_)].run;
        quick_open_ = false, quick_t_ = 0;
        run();
    }
}

void Dock::choose(App& app) {
    punch_ = 1;
    if (order_[size_t(at_)] == kGame) return app.mixer.sfx("ok"), app.back_to_game();
    const Place& to = kPlaces[order_[size_t(at_)]];
    if (!to.make) return app.mixer.sfx("back"), app.alert(tr("essa tela ainda não existe", "this screen does not exist yet"));
    open_ = false;
    app.mixer.sfx("ok");
    go(app, order_[size_t(at_)]);
}

void Dock::go(App& app, int place) {
    if (place == kGame) return app.back_to_game();
    const Place& to = kPlaces[place];
    if (app.on(to.screen)) return;
    if (app.on("play")) app.leave_game(to.make(app));
    else app.show(to.make(app));
}

void Dock::step(App& app, int way) {
    std::vector<int> places;
    if (app.open_game()) places.push_back(kGame);
    int at = -1;
    for (int i = 0; i < kPlacesCount; ++i)
        if (kPlaces[i].make && kPlaces[i].here(app)) {
            if (app.on(kPlaces[i].screen)) at = int(places.size());
            places.push_back(i);
        }
    if (at < 0) return;
    const int to = at + way;
    if (to < 0 || to >= int(places.size())) return;
    app.mixer.sfx("nav");
    go(app, places[size_t(to)]);
}

void Dock::update(App& app, double dt) {
    panel_.update(app, dt);
    if (!is_seen()) return;
    auto toward = [&](float& v, bool there, float in, float out) {
        v = app.look.still ? (there ? 1.f : 0.f) : std::clamp(v + float(dt) / (there ? in : -out), 0.f, 1.f);
    };
    toward(veil_, open_ && (!panel_.is_open() || panel_.blurs(app)), 0.25f, 0.22f);
    toward(bar_, open_ && !panel_.is_open() && !app.party_overlay.sheet(), 0.3f, 0.22f);
    toward(punch_, false, 1, 0.2f);
    shown_ += float(dt), quick_t_ += float(dt), slot_x_ = follow(slot_x_, float(pick_), dt, 20);
    for (int i = 0; i < count(); ++i) out_[size_t(i)] += (float(i == at_) - out_[size_t(i)]) * (1 - std::exp(-18 * float(dt)));
}

void Dock::draw_icon(App& app, Canvas& c, int i, const Rect& bar, const Slot& slot) {
    const float out = out_[size_t(i)], gap = app.look.dock_gap;
    const float pressed = i == at_ ? 1 + 0.16f * std::sin(punch_ * 3.1416f) : 1 - 0.1f * (1 - bar_);
    const int size = int(std::lround(slot.w * pressed));
    const int bottom = bar.bottom() - kAround - int(std::lround(app.look.dock_lift * out));
    const Rect r{int(std::lround(slot.x + (slot.w - float(size)) / 2)), bottom - size, size, size};
    const int left = int(std::floor(slot.x - gap / 2)), right = int(std::floor(slot.x + slot.w + gap / 2));
    app.spots.pick(c, {left, std::min(r.y, bar.y), right - left, bar.bottom() - std::min(r.y, bar.y)}, at_, i);
    if (order_[size_t(i)] == kGame) app.spots.right([](App& app) { Spots::press(app, Act::Edit); });
    if (i == at_) draw_focus(app, c, r.grown(2), app.look.dock_icon(size) + 2, out);
    if (order_[size_t(i)] != kGame) return draw_place_icon(app, c, r, kPlaces[order_[size_t(i)]].color, kPlaces[order_[size_t(i)]].icon);
    if (fine_) c.fine(fine_, picture_, r, app.look.dock_icon(size), 1, 0, 0, 1, crop_);
    else c.picture(picture_, r, app.look.dock_icon(size), 1, 0, 0);
    game_at_ = r;
    if (i == at_ && !quick_open_) {
        const std::string name = app.input.prompt(Act::Edit);
        const Glyph* key = app.prompts.glyph(name);
        const int w = key ? key->w() : 13;
        draw_key(app, c, Act::Edit, r.right() - w + 4, r.y - 6);
    }
}

void Dock::draw(App& app, Canvas& c) {
    Still::Key key = rest_key(app, c);
    key.push_back(int(std::lround(veil_ * 64)));
    rest_.draw(c, open_ && shown_ > 1 ? key : Still::Key{}, [&] {
        app.screen().draw(app, c);
        // Keep a copy, since blurring merges the fine images into the canvas.
        const Canvas::Kept sharp = c.keep();
        if (open_) {
            // Skip the blur on low end devices, it's the most expensive effect.
            if (!app.look.still) c.blur(5);
            c.reopen(sharp);  // Keep the hole for the paused game, so it stays visible and sharp.
            const bool dark = app.settings.dark;
            const Color veil = dark ? rgb(0x030407) : rgb(0x1d2029);
            const float most = dark ? 1.f : 0.55f;  // Less dark on the light theme.
            for (int y = 0; y < c.h(); ++y) {
                const float t = std::clamp((float(y) / float(c.h()) - 0.08f) / 0.92f, 0.f, 1.f);
                c.blend(Image(c.w(), 1, see_through(veil, most * std::pow(t * t * (3 - 2 * t), 2.15f))), 0, y);
            }
            soft_ = c.image();
        }
        if (soft_.w == c.w() && soft_.h == c.h()) c.restore(sharp), c.blend(soft_, 0, 0, veil_);
    });
    app.screen().draw_over(app, c);
    panel_.draw(app, c);
    app.party_overlay.draw_sheet(app, c);
    if (bar_ <= 0) return;
    const float gaps = app.look.dock_gap * float(count() - 1), grows = app.look.dock_zoom - 1;
    const float size = std::min(app.look.dock_size, (float(c.w() - 8 - 2 * kAround) - gaps) / (float(count()) + grows));
    const int w = int(std::lround(size * (float(count()) + grows) + gaps)) + 2 * kAround, h = int(size) + 2 * kAround;
    const float away = 1 - bar_, dive = away * away * (2.9f * away - 1.9f);
    const Rect bar{(c.w() - w) / 2, c.h() - h - 16 + int(std::lround(dive * (float(h) + 16 + app.look.dock_lift + size))), w, h};
    draw_panel(app, c, bar, true, app.look.dock());
    top_ = bar.bottom() - kAround - int(app.look.dock_lift + size * app.look.dock_zoom) + 8;
    const bool answers = open_ && !panel_.is_open() && !app.party_overlay.sheet();
    if (answers) app.spots.over(c, bar), app.spots.wheel(c, c.bounds(), Act::Left, Act::Right);
    const size_t spots = app.spots.count();
    std::vector<Slot> slots;
    float x = 0;
    for (const float out : out_) slots.push_back({x, size * (1 + grows * out)}), x += slots.back().w + app.look.dock_gap;
    const float left = float(bar.x) + (float(bar.w) - (x - app.look.dock_gap)) / 2;
    for (Slot& s : slots) s.x += left;
    for (int i = 0; i < count(); ++i)
        if (i != at_) draw_icon(app, c, i, bar, slots[size_t(i)]);
    draw_icon(app, c, at_, bar, slots[size_t(at_)]);
    if (!answers) app.spots.drop(spots);
    draw_quick(app, c);
}

// Position and timing from quick_menu.gd.
void Dock::draw_quick(App& app, Canvas& c) {
    const float t = quick_open_ ? std::min(1.f, quick_t_ / 0.2f) : std::min(1.f, quick_t_ / 0.1f);
    if ((!quick_open_ && t >= 1) || quick_.empty() || bar_ <= 0) return;
    const float rise = 1 - std::pow(1 - t, 3.f), fall = t * t * t * t;
    const float alpha = quick_open_ ? std::min(1.f, quick_t_ / 0.14f) * (1 - std::pow(1 - std::min(1.f, quick_t_ / 0.14f), 2.f)) : 1 - fall;
    const int slide = quick_open_ ? int(std::lround(9 * (1 - rise))) : int(std::lround(6 * fall));
    Canvas::Kept under;  // Includes the fine images. A plain image would leave a hole for the game.
    if (alpha < 1) under = c.keep();
    if (!quick_under_.empty()) {
        draw_slots(app, c, slide);
        if (alpha < 1) {
            const Image over = c.image();
            c.restore(under), c.blend(over, 0, 0, alpha);
        }
        return;
    }
    int w = 66;
    auto label = [](const Menu::Item& item) { return item.value ? item.text + ": " + item.value() : item.text; };
    for (const auto& item : quick_) w = std::max(w, Canvas::text_width(label(item)) + 28);
    const int row = 20, h = int(quick_.size()) * row + 8;
    const Rect r{std::clamp(game_at_.cx() - w / 2, 4, c.w() - w - 4), game_at_.y - 10 - h + slide, w, h};
    draw_panel(app, c, r, true);
    if (quick_open_) app.spots.over(c, r);
    for (int i = 0; i < int(quick_.size()); ++i) {
        const Rect b{r.x + 4, r.y + 4 + i * row + 1, r.w - 8, row - 2};
        if (quick_open_) app.spots.pick(c, b.grown(1), pick_, i);
        if (i == pick_) draw_button(app, c, b, label(quick_[size_t(i)]), true);
        else c.text_center(b.cx(), b.y + (b.h - 5) / 2, label(quick_[size_t(i)]), app.theme().text);
    }
    if (alpha < 1) {
        const Image over = c.image();
        c.restore(under), c.blend(over, 0, 0, alpha);
    }
}

void Dock::draw_slots(App& app, Canvas& c, int slide) {
    const Theme& t = app.theme();
    const int n = int(quick_.size()), room = c.w() - 8, gap = 10, side = 12;
    const int w = std::min(112, (room - 2 * side - (n - 1) * gap) / n), tall = w * 3 / 4, high = tall + 24, radius = std::max(2, app.look.tile());
    const bool wide = w >= 90;
    const Rect r{0, 0, n * w + (n - 1) * gap + 2 * side, high + 38};
    const Rect at{(c.w() - r.w) / 2, std::max(4, game_at_.y - 10 - r.h + slide), r.w, r.h};
    if (faces_w_ != w || int(faces_.size()) != n) {
        faces_w_ = w, faces_.assign(size_t(n), {});
        for (int i = 0; i < n; ++i)
            if (const auto& picture = quick_[size_t(i)].picture) faces_[size_t(i)] = cover_fit(*picture, w, tall);
    }
    draw_panel(app, c, at, true);
    if (quick_open_) app.spots.over(c, at), app.spots.wheel(c, at, Act::Left, Act::Right);
    const std::string title = quick_under_[size_t(pick_under_)].text;
    const bool saving = std::any_of(quick_.begin(), quick_.end(), [](const Menu::Item& i) { return i.empty && i.run; }) || quick_[size_t(pick_)].danger;
    c.text(at.x + side, at.y + 11, title, t.text);
    const Menu::Item& chosen = quick_[size_t(std::clamp(pick_, 0, n - 1))];
    const std::string say = saving && !chosen.empty ? tr("troca o que tem aqui", "replaces what is here") : chosen.empty && !chosen.run ? tr("nada salvo aqui", "nothing saved here") : "";
    if (wide) c.text(at.right() - side - Canvas::text_width(say, Font::Thin), at.y + 11, say, t.dim, Font::Thin);
    const float shown = quick_open_ && !still() ? quick_t_ : 1.f;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i) {
            const float near = std::clamp(1 - std::fabs(slot_x_ - float(i)), 0.f, 1.f);
            if ((i == pick_) != (pass == 1)) continue;
            const Menu::Item& item = quick_[size_t(i)];
            const float in = std::clamp((shown - 0.04f * float(i)) / 0.26f, 0.f, 1.f);
            const Rect face{at.x + side + i * (w + gap), at.y + 27 + int(std::lround((1 - ease_back(in, app.look.bounce)) * 14)) - int(std::lround(near * 4)), w, tall};
            if (quick_open_) app.spots.pick(c, {face.x, face.y, w, tall + 26}, pick_, i);
            if (!faces_[size_t(i)].empty()) {
                c.picture(faces_[size_t(i)], face, radius, 1 + 0.05f * near, 0, 0);
                if (near < 0.98f) c.fill_round(face, see_through(t.panel, 0.42f * (1 - near)), radius);
            } else {
                c.fill_round(face, mix(t.panel, t.back, 0.45f), radius);
                const Color line = mix(t.dim, app.look.accent, near * (item.run ? 0.8f : 0.2f));
                for (int k = 6; k < face.w - 8; k += 7) c.fill({face.x + k, face.y + 3, 4, 1}, line), c.fill({face.x + k, face.bottom() - 4, 4, 1}, line);
                for (int k = 6; k < face.h - 8; k += 7) c.fill({face.x + 3, face.y + k, 1, 4}, line), c.fill({face.right() - 4, face.y + k, 1, 4}, line);
                if (item.run) c.fill({face.cx() - 6, face.cy() - 1, 13, 3}, line), c.fill({face.cx() - 1, face.cy() - 6, 3, 13}, line);
                else draw_mask(c, mask::save, face.cx(), face.cy(), wide ? 2 : 1, mix(line, t.panel, 0.5f));
            }
            const Color ink = mix(t.dim, t.text, near);
            c.text(face.cx() - Canvas::text_width(item.text) / 2, face.bottom() + 8 + int(std::lround(near * 2)), item.text, ink);
            const std::string when = ellipsis(item.about, w, Font::Thin);
            c.text(face.cx() - Canvas::text_width(when, Font::Thin) / 2, face.bottom() + 18 + int(std::lround(near * 2)), when, mix(t.dim, app.look.accent, near * 0.6f), Font::Thin);
            if (i == pick_) draw_focus(app, c, face, radius, in);
        }
}

}  // namespace catui
