#include "ui/bubble.hpp"

#include <algorithm>
#include <cmath>

#include "ui/widgets.hpp"

namespace catui {

static constexpr float kWait = 0.4f, kPop = 0.3f, kLeave = 0.2f, kMove = 0.34f;
static constexpr int kHigh = 21, kDot = 9, kAway = 7, kGap = 5;

float Bubble::left_of(int x) const {
    const int w = Canvas::text_width(name_) + 22;
    // Not enough room, so switch to the other side.
    return width_ && x - 10 + w > width_ - 4 ? float(10 - w) : -10;
}

void Bubble::put(const Rect& what, int width) {
    what_ = what, width_ = width;
    x_ = float(what.right() - 5), y_ = float(what.y - kAway), left_ = left_of(int(x_));
}

void Bubble::update(App& app, const std::string& name, const Rect& what, double dt) {
    const bool moved = name != name_ || what.x != what_.x || what.y != what_.y || what.w != what_.w;
    still_ = moved ? 0 : still_ + float(dt);
    name_ = name, what_ = what;
    // Values for Settings::bubble_wait and bubble_stay.
    static constexpr float kWaits[] = {0.2f, kWait, 0.8f}, kStays[] = {0, 1, 2, 3, 5, 1e9f};
    const Settings& set = app.settings;
    const float wait = kWaits[std::clamp(set.bubble_wait, 0, 2)], stay = set.bubble_stay ? kStays[std::clamp(set.bubble_stay, 1, 5)] : app.look.bubble_time;
    const bool there = set.bubble_on && !name.empty() && still_ < wait + kPop + stay && (out_ > 0 || still_ >= wait);
    const float x = float(what.right() - 5), y = float(what.y - kAway), left = left_of(int(x));
    if (there) {
        if (out_ <= 0) put(what, width_), squeeze_ = 1;
        else if (moved) squeeze_ = 0, crossed_ = (left < -11) != (left_ < -11);
        shown_ = name;
        x_ = follow(x_, x, dt, 16), y_ = follow(y_, y, dt, 16), left_ = follow(left_, left, dt, 16);
    }
    out_ = std::clamp(out_ + float(dt) / (there ? kPop : -kLeave), 0.f, 1.f);
    alive_ = out_ > 0 ? alive_ + float(dt) : 0;
    squeeze_ = std::min(1.f, squeeze_ + float(dt) / kMove);
}

void Bubble::draw(App& app, Canvas& c) {
    if (out_ <= 0) return;
    const Theme& t = app.theme();
    const int x = int(std::lround(x_)) + slide_, y = int(std::lround(y_)), w = Canvas::text_width(shown_) + 22;
    auto bob = [&](float phase) { return int(std::lround(std::sin(alive_ * 2.4f + phase) * 1.2f)); };
    const Rect r{std::clamp(x + int(std::lround(left_)), 4, std::max(4, c.w() - w - 4)), y - kDot / 2 - kGap - kHigh + bob(0), w, kHigh};
    const Rect dot{x - kDot / 2, y - kDot / 2 + bob(1.1f), kDot, kDot};
    const float wave = std::sin(squeeze_ * 6.2832f) * (1 - squeeze_), wide = 1 + (crossed_ ? 0.26f : -0.12f) * wave, tall = 1 + (crossed_ ? -0.24f : -0.08f) * wave;
    const float seen = std::clamp(app.settings.bubble_opacity, 0.1f, 1.f);
    auto pop = [&](const Rect& what, float there, float own, float wide, float tall, auto draw) {
        const float size = ease_back(there, app.look.bounce);
        if (there <= 0 || size <= 0.05f) return;
        wide *= size, tall *= size;
        if (wide == 1 && tall == 1 && seen >= 1) return draw(c);
        const Rect room = what.grown(14);
        layer_.layer_of(c, room);
        draw(layer_);
        const int fw = int(float(what.w) * wide), fh = int(float(what.h) * tall), down = int(std::lround((1 - there) * own));
        if (what.h == kHigh) c.frost({what.cx() - fw / 2, what.cy() - fh / 2 + down, fw, fh}, int(float(app.look.panel()) * size));
        c.stretch(layer_, room, wide, tall, (1 - there) * own, std::min(1.f, there * 3) * seen);
    };
    const float dot_size = 1 - 0.35f * wave;
    pop(dot, std::min(1.f, out_ * 1.4f), 5, dot_size, dot_size, [&](Canvas& on) {
        on.fill_round(dot, t.edge, 4);
        on.fill_round(dot.grown(-1), t.panel, 3);
    });
    pop(r, (out_ - 0.2f) / 0.8f, 8, wide, tall, [&](Canvas& on) {
        draw_panel(app, on, r, true);
        on.text(r.x + 11, r.y + 8, shown_, mix(t.panel, t.text, 0.4f + 0.6f * ease_out(squeeze_ * 1.6f)));
    });
}

}  // namespace catui
