#include "ui/entrance.hpp"

#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>

namespace catui {

void Entrance::update(const Look& look, double dt) {
    if (done_) return;
    if (look.still) return rest();
    bounce_ = look.bounce;
    // Wait for the first frame and limit the step, so slow frames don't make the animation jump.
    if (started_) time_ += std::min(float(dt), 1 / 30.f) / look.opening;
    started_ = true;
    if (last_ > 0 && time_ >= last_) done_ = true, layer_ = {};
}

float Entrance::seen(const Turn& t) const {
    const float left = 1 - std::clamp((time_ - t.wait) / (t.time * 0.65f), 0.f, 1.f);
    return 1 - left * left * left * left;
}

Canvas& Entrance::layer(const Canvas& c, const Rect& r) {
    layer_.layer_of(c, r);
    return layer_;
}

void Entrance::place(Canvas& c, const Rect& r, const Turn& t, float alpha) const {
    const float there = ease_back((time_ - t.wait) / t.time, bounce_), size = t.size + (1 - t.size) * there;
    c.stretch(layer_, r, size, size, t.rise * (1 - there), alpha);
}

void draw_opening(App& app, Canvas& c, float time) {
    if (time >= 0.6f || app.look.still) return;
    auto out = [](float t) { t = 1 - std::clamp(t, 0.f, 1.f); return 1 - t * t * t; };
    // Only blur the canvas, not the backdrop, the glass or the fine images.
    if (const int blocks = int(std::lround(1 + 5 * (1 - out(time / 0.6f)))); blocks > 1) c.blur(blocks, true);
    if (time >= 0.3f) return;
    const Canvas whole = c;
    const float size = 1.05f - 0.05f * out(time / 0.3f);
    c.clear(c.backdrop.on() ? 0 : app.theme().back);
    c.stretch(whole, c.bounds(), size, size, 0, out(time / 0.2f));
}

void draw_hints(App& app, Canvas& c, const std::vector<Hint>& hints, int right, int bottom, Entrance& entrance, const Turn& turn) {
    std::vector<Hint> fitted = hints;
    const Rect r = hints_place(app, c, fitted, right, bottom);
    entrance.piece(c, r.grown(14), turn, [&](Canvas& on) { draw_hints(app, on, fitted, r.right(), bottom); });
}

}  // namespace catui
