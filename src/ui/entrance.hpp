// Opening animation of a screen. Each element fades and scales in after a delay.
#pragma once
#include <algorithm>

#include "ui/app.hpp"

namespace catui {

struct Turn {
    float wait, time;  // Delay and duration in seconds.
    float size, rise;  // Initial scale, and vertical offset in pixels.
};
// Timings from the Godot version, shared by all screens.
namespace turn {
constexpr Turn panel{0.03f, 0.46f, 0.94f, 0}, player{0.06f, 0.38f, 0.9f, 0}, clock{0.10f, 0.38f, 0.9f, 0}, menu{0.14f, 0.34f, 0.94f, 6},
    actions{0.18f, 0.34f, 0.94f, 6}, pages{0.22f, 0.34f, 0.94f, 6};
constexpr Turn tile(int column, int row) { return {0.06f + 0.022f * float(column) + 0.045f * float(row), 0.32f, 0.84f, 12}; }
}  // namespace turn

class Entrance {
public:
    void update(const Look& look, double dt);
    void rest() { time_ = 1000, started_ = true; }
    bool done() const { return done_; }
    float time() const { return time_; }
    float seen(const Turn& t) const;
    // r must include the shadow and the glow. draw receives the canvas to draw on.
    template <class Draw>
    void piece(Canvas& c, const Rect& r, const Turn& t, Draw draw) {
        last_ = std::max(last_, t.wait + t.time);
        if (time_ >= t.wait + t.time) return draw(c);
        const float alpha = seen(t);
        // Draw everything invisibly on the first frame, so it's cached before the animation starts.
        if (alpha <= 0 && time_ > 0) return;
        draw(layer(c, r));
        if (alpha > 0) place(c, r, t, alpha);
    }

private:
    Canvas& layer(const Canvas& c, const Rect& r);
    void place(Canvas& c, const Rect& r, const Turn& t, float alpha) const;
    Canvas layer_;
    float time_ = 0, bounce_ = 0, last_ = 0;
    bool started_ = false, done_ = false;
};

// Zoom and focus effect for the whole screen, based on _animate_show and _pull_focus_into_home in
// main.gd. Call it after drawing. time is the number of seconds since the screen opened.
void draw_opening(App& app, Canvas& c, float time);

struct Hint;
void draw_hints(App& app, Canvas& c, const std::vector<Hint>& hints, int right, int bottom, Entrance& entrance, const Turn& turn);

}  // namespace catui
