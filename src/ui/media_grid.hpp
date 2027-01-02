// Scrollable grid of images, used wherever one has to be chosen. The caller owns the focus.
#pragma once
#include <cmath>
#include <functional>
#include <optional>
#include <string>

#include "ui/app.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {

class MediaGrid {
public:
    static constexpr const char* kWorn = "*";
    enum Size { Wide, Large, Small };
    using Cell = std::function<void(int i, const Rect& at, float near)>;  // near is 1 when focused.
    // Empty for none, kWorn for a check mark, or a short text.
    using Mark = std::function<std::string(int i)>;
    using Point = std::function<void(App&, int)>;
    void start(int pick);
    void enter() { in_ = 0; }
    bool looks_first = false;  // A finger only focuses an item, and the next touch on it is Ok.
    void marked() { put_ = 0; }
    void light(int pick);  // Moves the focus without an animation.
    // Next item in a direction out of n, or the same one at the edges.
    int go(Act a, int pick, int n) const;
    int columns() const { return columns_; }
    Rect place(int i) const { return {i % columns_ * step_x_, i / columns_ * step_y_, step_x_, step_y_}; }
    int scrolled() const { return int(std::lround(scroll_ * float(step_y_))); }  // In pixels, for the key of a cache.
    void update(int pick, double dt);  // pick is -1 if the grid isn't focused.
    // Nothing moves except the light of the focus, so the grid can be cached (Still).
    bool rests() const;
    void draw_light(App& app, Canvas& c, const Rect& r);
    // margin: distance to the edge of the panel. lit: false to draw the light separately. held: what
    // holding an item or the right button does.
    void draw(App& app, Canvas& c, const Rect& r, int n, int pick, Size size, int margin, const Point& point, const Cell& cell, const Mark& mark = {}, bool lit = true,
              std::optional<Act> held = {});

private:
    int columns_ = 4, seen_ = 3, step_x_ = 60, step_y_ = 60;
    bool scrolls_ = false;
    ListRoll roll_;
    float in_ = 0, put_ = 1e9f, x_ = 0, y_ = 0, scroll_ = 0;
    int above_ = 0, below_ = 0;  // Pixels out of sight.
    EdgeMelt melt_;
};

void draw_add(App& app, Canvas& c, Tiles& tiles, const Rect& at, const char* const* icon, const char* word, bool focused);

}  // namespace catui
