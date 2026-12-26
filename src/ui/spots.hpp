// Mouse support for all screens. Clickable areas are registered while drawing and are valid until
// the next frame, so they always match what's visible. Hovering focuses an item and clicking is the
// same as Ok, unless the area does something else. The right button goes back, or opens the dock if
// there is nothing to go back to. The middle button opens the dock. The wheel moves the focus up
// and down, or scrolls a list (roll).
#pragma once
#include <algorithm>
#include <functional>
#include <vector>

#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;

class Spots {
public:
    using Do = std::function<void(App&)>;
    // Relative position in the area, from 0 to 1.
    using To = std::function<void(App&, float, float)>;
    struct Spot {
        Rect r;
        Do point, press;
        To to;
        Do right;
        // cut: partially hidden by the edge of a list. Focusing it would scroll the list, so it
        // only reacts to clicks.
        bool button = false, cut = false;
        bool quiet = false;  // Don't show the hand cursor.
    };

    // Adds an area on top of the previous ones, clipped to the clip area. point runs on hover,
    // press on click (defaults to Ok). Returns true if the mouse is currently on it.
    bool add(const Canvas& c, const Rect& r, Do point, Do press = nullptr);
    // List item. at is the focused index, changed is called when it changes.
    bool pick(const Canvas& c, const Rect& r, int& at, int i, Do changed = nullptr);
    // For lists that keep the focused item centered, where focusing on hover would make the list
    // run away. The first click focuses the item, the second is Ok.
    bool pick_pressed(const Canvas& c, const Rect& r, int i, int at, Do focus);
    // Right click action for the last area, when there is nothing to go back to.
    void right(Do right);
    void quiet();  // Clicking the last area only focuses it.
    bool button(const Canvas& c, const Rect& r, Act act);
    bool drag(const Canvas& c, const Rect& r, To to);  // Follows the mouse while the button is held.
    // For values that change in steps with left and right. Moves towards the mouse position.
    bool slide(const Canvas& c, const Rect& r, float value);
    // Uses these actions for the wheel instead of up and down.
    void wheel(const Canvas& c, const Rect& r, Act back, Act on);
    // Scrolls without changing the focus. The parameter is the number of steps, positive for up.
    // Pass nothing to ignore the wheel in that area.
    using Roll = std::function<void(float)>;
    void roll(const Canvas& c, const Rect& r, Roll by);
    void cover(const Canvas& c, const Rect& r) { put(c, r, {}); }  // Blocks everything below r.
    // Modal area. Blocks everything else, and clicking outside of it goes back.
    void over(const Canvas& c, const Rect& r, bool back = true);

    void clear() { all_.clear(), wheels_.clear(); }  // Call at the start of a frame.
    size_t count() const { return all_.size(); }
    // Removes the areas added after `from`, for something that is being closed.
    void drop(size_t from) { all_.resize(std::min(from, all_.size())); }
    void forget() { clear(), now_ = {}, held_ = hand_ = false; }  // Call after switching screens.
    void tick(App& app);
    bool hand() const { return hand_ || held_; }
    // The focus was set by the mouse. Lists shouldn't scroll to center it, or items would move away
    // from the cursor.
    bool leads() const { return leads_; }
    void follow_buttons() { leads_ = false; }
    static void press(App& app, Act a);

    // Same as Still::draw, but also stores the areas, so they are available when the cached image
    // is used.
    using Kept = std::vector<Spot>;
    template <class Draw>
    void still(Still& still, Kept& kept, Canvas& c, Still::Key key, Draw make);

private:
    std::vector<Spot> all_;
    bool added_ = false;
    struct Wheel {
        Rect r;
        Act back, on;
        bool rolls = false;
        Roll by;
    };
    std::vector<Wheel> wheels_;
    Rect now_;
    bool now_button_ = false, hand_ = false;
    bool held_ = false;
    Rect held_at_;
    float held_x_ = 0, held_y_ = 0;
    // Used by slide(): last value, size of a step, and requested position.
    float value_ = 0, step_ = 0, asked_x_ = 0;
    bool asked_ = false, goes_ = false;  // Waiting for the value to change.
    bool leads_ = false;
    int x_ = -1, y_ = -1;
    float turned_ = 0;  // Fraction of a wheel step.
    bool put(const Canvas& c, const Rect& r, Spot spot);
};

template <class Draw>
void Spots::still(Still& still, Kept& kept, Canvas& c, Still::Key key, Draw make) {
    // Buttons look different when hovered.
    if (!key.empty()) key.push_back(now_button_ ? now_.x * 4096 + now_.y : -1);
    const size_t from = all_.size();
    bool made = false;
    still.draw(c, key, [&] { made = true, make(); });
    if (made) kept.assign(all_.begin() + long(from), all_.end());
    else all_.insert(all_.end(), kept.begin(), kept.end());
}

}  // namespace catui
