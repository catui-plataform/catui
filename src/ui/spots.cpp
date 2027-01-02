#include "ui/spots.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Distance in pixels before a press becomes a drag. Fingers are less precise.
constexpr float kDrag = 4, kSlop = 8;
// Seconds a finger has to be held on something. Shorter if it only reacts to being held.
constexpr double kHeld = 0.4, kHeldButton = 0.15;
// Finger movement for one step to the side, and to turn a page.
constexpr float kSideStep = 40, kPageTurn = 36;
// How far a held slider can move in one frame, less than the distance between two of them.
constexpr int kFollow = 16;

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

void Spots::lift(Do lift, Do drop) {
    if (added_) all_.back().lift = std::move(lift), all_.back().drop = std::move(drop);
}

void Spots::holds() {
    if (added_) all_.back().holds = true;
}

bool Spots::button(const Canvas& c, const Rect& r, Act act) {
    const bool under = put(c, r, {{}, nullptr, [act](App& app) { Spots::press(app, act); }});
    if (added_) all_.back().button = all_.back().holds = true;
    return under;
}

bool Spots::drag(const Canvas& c, const Rect& r, To to) { return put(c, r, {{}, nullptr, nullptr, std::move(to)}); }

bool Spots::slide(const Canvas& c, const Rect& r, float value) {
    const bool under = drag(c, r, [this, value](App& app, float x, float) {
        if (value_ >= 0 && value != value_) step_ = std::fabs(value - value_);
        // The value didn't change, so it reached its limit.
        const bool stuck = asked_ && value == value_ && x == asked_x_;
        value_ = value, asked_ = !stuck && std::fabs(x - value) > std::max(0.02f, step_ * 0.55f), asked_x_ = x;
        if (asked_) press(app, x < value ? Act::Left : Act::Right);
        else if (stuck) asked_ = true;
        goes_ = asked_ && !stuck;
    });
    if (added_) all_.back().slides = true;
    return under;
}

void Spots::wheel(const Canvas& c, const Rect& r, Act back, Act on) { wheels_.push_back({intersect(r, c.clip()), back, on}); }

void Spots::roll(const Canvas& c, const Rect& r, Roll by, float step) { wheels_.push_back({intersect(r, c.clip()), Act::None, Act::None, true, std::move(by), step}); }

void Spots::pan(const Canvas& c, const Rect& r, Pan by, Act back, Act on) { wheels_.push_back({intersect(r, c.clip()), back, on, false, nullptr, 1, std::move(by)}); }

void ListRoll::area(App& app, const Canvas& c, const Rect& r, float step, float most, float now) {
    constexpr float kRoll = 44;  // Pixels per wheel step.
    most_ = std::max(0.f, most), step_ = step, now_ = now;
    app.spots.roll(c, r, [this](float by) { move(-by * kRoll); }, kRoll);
}

void ListRoll::move(float pixels) {
    if (!on_) on_ = true, to_ = now_;
    to_ = std::clamp(to_ + pixels / step_, 0.f, most_);
}

float ListRoll::to(int focus, float otherwise) {
    if (focus != focus_) focus_ = focus, on_ = false;
    return on_ ? std::clamp(to_, 0.f, most_) : std::min(otherwise, most_);
}

void Spots::over(const Canvas& c, const Rect& r, bool back) {
    clear();
    all_.push_back({c.bounds(), nullptr, back ? Do([](App& app) { Spots::press(app, Act::Back); }) : Do()});
    all_.back().quiet = true;
    all_.push_back({r});
}

Spots::Under Spots::under(float px, float py) const {
    const int x = int(std::floor(px)), y = int(std::floor(py));
    Under out;
    for (auto s = all_.rbegin(); s != all_.rend() && !out.row; ++s) {
        if (!inside(s->r, x, y)) continue;
        if (!out.spot) out.spot = &*s;
        if (s->point) out.row = &*s;
        else if (!s->press && !s->to) break;  // Background of a modal area, so ignore everything below it.
    }
    return out;
}

const Spots::Wheel* Spots::wheel_at(float x, float y) const {
    const Wheel* over = nullptr;
    for (const Wheel& w : wheels_)
        if (inside(w.r, int(std::floor(x)), int(std::floor(y)))) over = &w;
    return over;
}

void Spots::click(App& app, Under at, float x, float y) {
    if (!at.spot) return;
    app.input.by_mouse();
    const Spot pressed = *at.spot;  // Copy it, since the callbacks may change the list.
    if (at.row) leads_ = true, Do(at.row->point)(app);
    if (pressed.to) {
        held_ = true, held_x_ = x, held_y_ = y, held_at_ = pressed.r, value_ = -1, step_ = 0, asked_ = goes_ = false;
        To(pressed.to)(app, std::clamp((x - float(pressed.r.x)) / float(pressed.r.w), 0.f, 1.f), std::clamp((y - float(pressed.r.y)) / float(pressed.r.h), 0.f, 1.f));
    } else if (pressed.press) leads_ |= !pressed.button, pressed.press(app);
}

void Spots::pick_up(App& app) {
    lifted_ = true, x_ = y_ = -1;  // The pointer may already be over another area.
    std::exchange(lift_, nullptr)(app);
}

void Spots::carry(App& app, const Spot* row) {
    now_ = {}, hand_ = false;
    if (row) leads_ = true, Do(row->point)(app);
    if (app.input.mouse.down) return;
    const Do drop = std::move(drop_);
    let_go();
    if (drop) drop(app);
}

// Lists without a roll() are scrolled by moving the focus. Put it in the middle of what's visible
// first, or the list wouldn't move until the focus got there.
void Spots::aim(App& app, const Mouse& m) {
    aimed_ = true, pitch_ = wheel_at(m.from_x, m.from_y) ? 24 : 0;
    const Spot* row = nullptr;
    // The finger may be between two rows.
    for (const float off : {0.f, -kSlop, kSlop})
        if (!row) row = under(m.from_x, m.from_y + off).row;
    if (!row) return;
    int top = row->r.y, bottom = row->r.bottom();
    auto same = [&](const Spot& s) { return s.point && s.r.x == row->r.x && s.r.w == row->r.w; };
    for (const Spot& s : all_)
        if (same(s)) top = std::min(top, s.r.y), bottom = std::max(bottom, s.r.bottom());
    for (const Spot& s : all_)
        if (same(s) && !s.cut && (top + bottom) / 2 < s.r.bottom()) {
            pitch_ = float(std::max(12, s.r.h));
            return Do(s.point)(app);
        }
}

void Spots::scroll(App& app, const Mouse& m, float dx, float dy) {
    touched_ = true;
    auto pull = [&](float by, float step, Act back, Act on, bool page) {
        turned_ += by;
        const int steps = std::clamp(int(turned_ / step), -4, 4);
        if (!steps) return;
        turned_ -= float(steps) * step, leads_ = false, paged_ = page;
        for (int i = 0; i < (page ? 1 : std::abs(steps)); ++i) press(app, steps > 0 ? back : on);
    };
    for (const Turns& t : turns_)
        if (t.column != across_ && inside(t.r, int(std::floor(m.from_x)), int(std::floor(m.from_y)))) return paged_ ? void() : pull(across_ ? dx : dy, kPageTurn, Act::PrevPage, Act::NextPage, true);
    const Wheel* found = wheel_at(m.from_x, m.from_y);
    if (found && found->pan) return Pan(found->pan)(app, dx, dy);
    if (found && found->rolls) {
        if (across_ || !found->by) return;
        leads_ = true, app.input.by_mouse();
        return Roll(found->by)(dy / found->step);
    }
    const Act back = found ? found->back : Act::Up, on = found ? found->on : Act::Down;
    const bool pages = back == Act::PrevPage, sideways = pages || back == Act::Left;
    if (across_ != sideways || paged_) return;
    if (!sideways && !aimed_) aim(app, m);
    if (!sideways && pitch_ <= 0) return;  // There is no list under the finger.
    pull(across_ ? dx : dy, pages ? kPageTurn : sideways ? kSideStep : pitch_, back, on, pages);
}

void Spots::touch(App& app, const Mouse& m, float dt) {
    now_ = {}, now_button_ = hand_ = false;
    if (app.input.clicked & 1) {
        // Another finger came before this one was lifted.
        if (finger_ == Finger::Waits) touched_ = true, click(app, under(last_x_, last_y_), last_x_, last_y_);
        let_go();
        finger_ = Finger::Waits, down_at_ = app.time, last_x_ = m.from_x, last_y_ = m.from_y;
        turned_ = 0, aimed_ = paged_ = false;
    }
    const float dx = m.x - m.from_x, dy = m.y - m.from_y;
    const bool moved = std::hypot(dx, dy) > kSlop;
    if (finger_ == Finger::Waits) {
        const Under at = under(m.from_x, m.from_y);
        if (at.spot && at.spot->to && !at.spot->slides) return finger_ = Finger::Rests, touched_ = true, click(app, at, m.x, m.y);
        if (moved) {
            // Without options to open there is no reason to wait for it to be held.
            if (at.spot && at.spot->lift && !at.spot->right) {
                finger_ = Finger::Rests, touched_ = true, lift_ = at.spot->lift, drop_ = at.spot->drop;
                return pick_up(app);
            }
            across_ = std::fabs(dx) > std::fabs(dy);
            if (at.spot && at.spot->slides && across_) return finger_ = Finger::Rests, touched_ = true, click(app, at, m.x, m.y);
            finger_ = Finger::Scrolls;
        } else if (!m.down) {
            finger_ = Finger::Up, touched_ = true;
            return click(app, at, m.x, m.y);
        } else if (at.spot) {
            if (at.spot->press && !at.spot->quiet) now_ = at.spot->r, now_button_ = at.spot->button;
            const double held = app.time - down_at_;
            if (at.spot->right && !at.spot->holds) {
                if (held < kHeld) return;
                finger_ = Finger::Rests, touched_ = true, app.input.by_mouse();
                lift_ = at.spot->lift, drop_ = at.spot->drop;
                const Do open = at.spot->right;
                if (at.row) leads_ = true, Do(at.row->point)(app);
                open(app);
            } else if (held >= (at.spot->holds ? kHeldButton : kHeld) && (at.spot->holds || !wheel_at(m.from_x, m.from_y)))
                finger_ = Finger::Rests, touched_ = true, click(app, at, m.x, m.y);
            return;
        }
    }
    if (finger_ == Finger::Rests) {
        if (!m.down) let_go();
        else if (moved && lift_) touched_ = true, pick_up(app);
        return;
    }
    if (finger_ == Finger::Scrolls) {
        const float x = m.x - std::exchange(last_x_, m.x), y = m.y - std::exchange(last_y_, m.y);
        if (dt > 0) speed_ += ((across_ ? x : y) / dt - speed_) * 0.4f;
        if (!m.down) finger_ = Finger::Up;
        return scroll(app, m, x, y);
    }
    // Keep scrolling for a moment after a flick.
    if (std::fabs(speed_) < 30 || catui::still()) return void(speed_ = 0);
    const float by = speed_ * dt;
    speed_ *= std::exp(-4 * dt);
    scroll(app, m, across_ ? by : 0, across_ ? 0 : by);
}

void Spots::press(App& app, Act a) { app.input.click(a); }

void Spots::tick(App& app) {
    Input& in = app.input;
    const Mouse m = app.mouse();
    const int x = int(std::floor(m.x)), y = int(std::floor(m.y));
    const bool moved = x != x_ || y != y_;
    x_ = x, y_ = y, touched_ = false;
    const float dt = std::clamp(float(app.time - now_time_), 0.f, 0.1f);
    now_time_ = app.time;
    const Under at = in.pointer && app.screen().pointer() ? under(m.x, m.y) : Under{};
    const Spot *spot = at.spot, *row = at.row;
    now_ = spot && (spot->press || spot->to) ? spot->r : Rect{}, now_button_ = spot && spot->button;
    hand_ = now_.w > 0 && !spot->quiet;
    if (lifted_) return touched_ = m.touch, carry(app, moved ? row : nullptr);
    auto along = [&](const Spot& s) {
        const To to = s.to;
        goes_ = false;
        to(app, std::clamp((held_x_ - float(s.r.x)) / float(s.r.w), 0.f, 1.f), std::clamp((held_y_ - float(s.r.y)) / float(s.r.h), 0.f, 1.f));
    };
    if (m.down) held_x_ = m.x, held_y_ = m.y;
    held_ = held_ && (m.down || goes_);  // Keep moving until the requested value is reached.
    if (held_) {
        touched_ = m.touch;
        // a list may scroll to show the slider that was just focused
        const Spot* held = nullptr;
        auto away = [&](const Spot& s) { return std::abs(s.r.y - held_at_.y); };
        for (const Spot& s : all_)
            if (s.to && s.r.x == held_at_.x && s.r.w == held_at_.w && away(s) < kFollow && (!held || away(s) < away(*held))) held = &s;
        if (!held) return void(goes_ = false);
        held_at_ = held->r;
        return along(*held);
    }
    if (m.touch) return touch(app, m, dt);
    if (pressing_) {
        if (m.down && std::hypot(m.x - m.from_x, m.y - m.from_y) <= kDrag) return;
        pressing_ = false;
        if (!m.down) return lift_ = drop_ = nullptr, click(app, under(m.from_x, m.from_y), m.x, m.y);
        return pick_up(app);
    }
    if (in.clicked & 1 && spot) {
        // It may be dragged, so wait until the button is released.
        if (spot->lift && !spot->holds && m.down) return pressing_ = true, lift_ = spot->lift, drop_ = spot->drop, void();
        return click(app, at, m.x, m.y);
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
        const Wheel* over = wheel_at(m.x, m.y);
        if (over) back = over->back, on = over->on;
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
