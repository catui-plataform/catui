// Label with the name of the focused item. Appears once the focus stops moving and hides after a
// while.
#pragma once
#include "ui/app.hpp"

namespace catui {

class Bubble {
public:
    // what is the area of the item. An empty name hides the label.
    void update(App& app, const std::string& name, const Rect& what, double dt);
    // Moves it without an animation, after the layout changes.
    void put(const Rect& what, int width);
    // For items on sliding pages. `what` is the final position, slide the current offset of the
    // page. Call shift when the page changes, so the label moves along.
    void slide(int dx) { slide_ = dx; }
    void shift(float by) { x_ += by; }
    void draw(App& app, Canvas& c);

private:
    float left_of(int x) const;
    std::string name_, shown_;
    Rect what_;
    float still_ = 0, out_ = 0;
    float x_ = 0, y_ = 0, left_ = 0;
    float squeeze_ = 1;
    float alive_ = 0;
    bool crossed_ = false;
    int width_ = 0, slide_ = 0;
    Canvas layer_;
};

}  // namespace catui
