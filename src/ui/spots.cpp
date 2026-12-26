#include "ui/spots.hpp"

#include <algorithm>
#include <cmath>

#include "ui/app.hpp"

namespace catui {

static bool inside(const Rect& r, int x, int y) { return x >= r.x && y >= r.y && x < r.right() && y < r.bottom(); }

bool Spots::put(const Canvas& c, const Rect& r, Spot spot) {
    spot.r = intersect(r, c.clip());
    if (added_ = spot.r.w > 0 && spot.r.h > 0; !added_) return false;
    spot.cut = spot.r.w < r.w || spot.r.h < r.h;
    spot.quiet = spot.r.w == c.w() && spot.r.h == c.h();  // Covers the whole screen.
    all_.push_back(std::move(spot));
    const Rect& at = all_.back().r;
    return now_.w > 0 && at.x == now_.x && at.y == now_.y && at.w == now_.w && at.h == now_.h;
}

bool Spots::add(const Canvas& c, const Rect& r, Do point, Do press) {
    if (!press) press = [](App& app) { Spots::press(app, Act::Ok); };
    return put(c, r, {{}, std::move(point), std::move(press)});
}

bool Spots::pick(const Canvas& c, const Rect& r, int& at, int i, Do changed) {
    return add(c, r, [&at, i, changed = std::move(changed)](App& app) {
        if (at == i) return;
        at = i, app.mixer.sfx("nav");
        if (changed) changed(app);
    });
}

bool Spots::pick_pressed(const Canvas& c, const Rect& r, int i, int at, Do focus) {
    return put(c, r, {{}, nullptr, i == at ? Do([](App& app) { Spots::press(app, Act::Ok); }) : std::move(focus)});
}

void Spots::right(Do right) {
    if (added_) all_.back().right = std::move(right);
}

void Spots::quiet() {
    if (added_) all_.back().press = [](App&) {}, all_.back().quiet = true;
}

bool Spots::button(const Canvas& c, const Rect& r, Act act) {
    return put(c, r, {{}, nullptr, [act](App& app) { Spots::press(app, act); }, nullptr, nullptr, true});
}

bool Spots::drag(const Canvas& c, const Rect& r, To to) { return put(c, r, {{}, nullptr, nullptr, std::move(to)}); }

bool Spots::slide(const Canvas& c, const Rect& r, float value) {
    return drag(c, r, [this, value](App& app, float x, float) {
        if (value_ >= 0 && value != value_) step_ = std::fabs(value - value_);
        // The value didn't change, so it reached its limit.
        const bool stuck = asked_ && value == value_ && x == asked_x_;
        value_ = value, asked_ = !stuck && std::fabs(x - value) > std::max(0.02f, step_ * 0.55f), asked_x_ = x;
        if (asked_) press(app, x < value ? Act::Left : Act::Right);
        else if (stuck) asked_ = true;
        goes_ = asked_ && !stuck;
    });
}

void Spots::wheel(const Canvas& c, const Rect& r, Act back, Act on) { wheels_.push_back({intersect(r, c.clip()), back, on}); }

void Spots::roll(const Canvas& c, const Rect& r, Roll by) { wheels_.push_back({intersect(r, c.clip()), Act::None, Act::None, true, std::move(by)}); }

void Spots::over(const Canvas& c, const Rect& r, bool back) {
    clear();
    all_.push_back({c.bounds(), nullptr, back ? Do([](App& app) { Spots::press(app, Act::Back); }) : Do()});
    all_.back().quiet = true;
    all_.push_back({r});
}

void Spots::press(App& app, Act a) { app.input.click(a); }

void Spots::tick(App& app) {
    Input& in = app.input;
    const Mouse m = app.mouse();
    const int x = int(std::floor(m.x)), y = int(std::floor(m.y));
    const bool moved = x != x_ || y != y_;
    x_ = x, y_ = y;
    // row is the item that gets the focus, which may be below the clicked button.
    const Spot *spot = nullptr, *row = nullptr;
    if (in.pointer && app.screen().pointer())
        for (auto s = all_.rbegin(); s != all_.rend() && !row; ++s) {
            if (!inside(s->r, x, y)) continue;
            if (!spot) spot = &*s;
            if (s->point) row = &*s;
            else if (!s->press && !s->to) break;  // Background of a modal area, so ignore everything below it.
        }
    now_ = spot && (spot->press || spot->to) ? spot->r : Rect{}, now_button_ = spot && spot->button;
    hand_ = now_.w > 0 && !spot->quiet;
    auto along = [&](const Spot& s) {
        const To to = s.to;
        goes_ = false;
        to(app, std::clamp((held_x_ - float(s.r.x)) / float(s.r.w), 0.f, 1.f), std::clamp((held_y_ - float(s.r.y)) / float(s.r.h), 0.f, 1.f));
    };
    if (m.down) held_x_ = m.x, held_y_ = m.y;
    held_ = held_ && (m.down || goes_);  // Keep moving until the requested value is reached.
    if (held_) {
        for (const Spot& s : all_)
            if (s.to && s.r.x == held_at_.x && s.r.y == held_at_.y && s.r.w == held_at_.w) return along(s);
        return;
    }
    // Copy it, since the callback may change the list.
    if (in.clicked & 1 && spot) {
        in.by_mouse();
        const Spot pressed = *spot;
        if (row) leads_ = true, Do(row->point)(app);
        if (pressed.to) return held_ = true, held_x_ = m.x, held_y_ = m.y, held_at_ = pressed.r, value_ = -1, step_ = 0, asked_ = false, along(pressed);
        if (pressed.press) leads_ |= !pressed.button, pressed.press(app);
        return;
    }
    if (in.clicked & 4) {
        if (app.dock.is_open() || app.player_page.is_open() || app.screen().goes_back()) return press(app, Act::Back);
        if (!spot || !spot->right) return press(app, Act::Menu);
        in.by_mouse();
        if (row) leads_ = true, Do(row->point)(app);
        return Do(spot->right)(app);
    }
    if (in.clicked & 2) return press(app, Act::Menu);
    if (m.wheel != 0 && in.pointer) {
        Act back = Act::Up, on = Act::Down;
        const Wheel* over = nullptr;
        for (const Wheel& w : wheels_)
            if (inside(w.r, x, y)) over = &w, back = w.back, on = w.on;
        if (over && over->rolls) {
            turned_ = 0, leads_ = true, in.by_mouse();
            if (over->by) over->by(m.wheel);
            return;
        }
        if (turned_ * m.wheel < 0) turned_ = 0;
        turned_ += m.wheel;
        const int steps = std::clamp(int(turned_), -4, 4);
        turned_ -= float(int(turned_));
        if (steps) leads_ = false;
        for (int i = 0; i < std::abs(steps); ++i) press(app, steps > 0 ? back : on);
        return;
    }
    if (moved && row && !row->cut) leads_ = true, Do(row->point)(app);
}

}  // namespace catui
