// Mouse support for all screens. Clickable areas are registered while drawing and are valid until
// the next frame, so they always match what's visible. Hovering focuses an item and clicking is the
// same as Ok, unless the area does something else. The right button goes back, or opens the dock if
// there is nothing to go back to. The middle button opens the dock. The wheel moves the focus up
// and down, or scrolls a list (roll). A finger clicks when it's lifted, scrolls when it moves, and
// does the same as the right button when it's held.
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
        Do lift, drop;
        // cut: partially hidden by the edge of a list. Focusing it would scroll the list, so it
        // only reacts to clicks.
        bool button = false, cut = false;
        bool quiet = false;  // Don't show the hand cursor.
        bool slides = false;  // Only dragged sideways.
        bool holds = false;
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
    // Lets the last area be picked up by dragging it, or by holding it with a finger. Until drop is
    // called, the areas under the pointer are focused as it moves.
    void lift(Do lift, Do drop);
    void holds();  // The last area reacts to Ok being held, so don't use that for anything else.
    bool button(const Canvas& c, const Rect& r, Act act);
    bool drag(const Canvas& c, const Rect& r, To to);  // Follows the mouse while the button is held.
    // For values that change in steps with left and right. Moves towards the mouse position.
    bool slide(const Canvas& c, const Rect& r, float value);
    // Uses these actions for the wheel instead of up and down.
    void wheel(const Canvas& c, const Rect& r, Act back, Act on);
    // A swipe turns the page of the area: to the side, or up and down for tabs in a column.
    void turns(const Canvas& c, const Rect& r, bool column = false) { turns_.push_back({intersect(r, c.clip()), column}); }
    // Scrolls without changing the focus. The parameter is the number of steps, positive for up.
    // Pass nothing to ignore the wheel in that area. step is in pixels, so the list follows a finger.
    using Roll = std::function<void(float)>;
    void roll(const Canvas& c, const Rect& r, Roll by, float step = 1);
    // Moves the content of the area with a finger, in pixels. The wheel sends back and on.
    using Pan = std::function<void(App&, float, float)>;
    void pan(const Canvas& c, const Rect& r, Pan by, Act back = Act::Up, Act on = Act::Down);
    void cover(const Canvas& c, const Rect& r) { put(c, r, {}); }  // Blocks everything below r.
    // Modal area. Blocks everything else, and clicking outside of it goes back.
    void over(const Canvas& c, const Rect& r, bool back = true);

    void clear() { all_.clear(), wheels_.clear(), turns_.clear(); }  // Call at the start of a frame.
    size_t count() const { return all_.size(); }
    // Removes the areas added after `from`, for something that is being closed.
    void drop(size_t from) { all_.resize(std::min(from, all_.size())); }
    void forget() { clear(), let_go(), now_ = {}, held_ = hand_ = false; }  // Call after switching screens.
    void tick(App& app);
    bool hand() const { return hand_ || held_; }
    // The focus was set by the mouse. Lists shouldn't scroll to center it, or items would move away
    // from the cursor.
    bool leads() const { return leads_; }
    void follow_buttons() { leads_ = false, speed_ = 0; }
    bool touched() const { return touched_; }  // A finger did something in the last tick().
    bool lifted() const { return lifted_; }  // Something is being dragged (lift).
    static void press(App& app, Act a);

private:
    struct Wheel {
        Rect r;
        Act back, on;
        bool rolls = false;
        Roll by;
        float step = 1;
        Pan pan;
    };
    struct Turns {
        Rect r;
        bool column;
    };

public:
    // Same as Still::draw, but also stores the areas, so they are available when the cached image
    // is used.
    struct Kept {
        std::vector<Spot> all;
        std::vector<Wheel> wheels;
        std::vector<Turns> turns;
    };
    template <class Draw>
    void still(Still& still, Kept& kept, Canvas& c, Still::Key key, Draw make);

private:
    std::vector<Spot> all_;
    bool added_ = false;
    std::vector<Wheel> wheels_;
    std::vector<Turns> turns_;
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

    struct Under {
        const Spot *spot = nullptr, *row = nullptr;  // row gets the focus, and may be below the clicked button.
    };
    Under under(float x, float y) const;
    const Wheel* wheel_at(float x, float y) const;
    void click(App& app, Under at, float x, float y);
    void pick_up(App& app);
    void carry(App& app, const Spot* row);
    void touch(App& app, const Mouse& m, float dt);
    void scroll(App& app, const Mouse& m, float dx, float dy);
    void aim(App& app, const Mouse& m);
    void let_go() { finger_ = Finger::Up, pressing_ = lifted_ = false, speed_ = 0, lift_ = drop_ = nullptr; }
    // Rests: what it touched was already pressed or opened.
    enum class Finger { Up, Waits, Scrolls, Rests } finger_ = Finger::Up;
    double now_time_ = 0, down_at_ = 0;
    float last_x_ = 0, last_y_ = 0, speed_ = 0, pitch_ = 0;
    bool across_ = false, aimed_ = false, paged_ = false;
    bool touched_ = false, pressing_ = false, lifted_ = false;
    Do lift_, drop_;
    bool put(const Canvas& c, const Rect& r, Spot spot);
};

// Lets a finger or the wheel scroll a list without moving its focus. The list goes back to it when the
// focus moves.
class ListRoll {
public:
    // step: pixels in 1 of the position of the list. most: its last position.
    void area(App& app, const Canvas& c, const Rect& r, float step, float most, float now);
    // Where the list should go: `otherwise` unless it was scrolled. Never past its end, or choosing one of the last
    // items would move it.
    float to(int focus, float otherwise);
    void move(float pixels);
    void reset() { on_ = false; }

private:
    bool on_ = false;
    int focus_ = -1;
    float to_ = 0, most_ = 1e9f, step_ = 1, now_ = 0;  // most_: until area() is called.
};

template <class Draw>
void Spots::still(Still& still, Kept& kept, Canvas& c, Still::Key key, Draw make) {
    // Buttons look different when hovered.
    if (!key.empty()) key.push_back(now_button_ ? now_.x * 4096 + now_.y : -1);
    const size_t all = all_.size(), wheels = wheels_.size(), turns = turns_.size();
    bool made = false;
    still.draw(c, key, [&] { made = true, make(); });
    auto keep = [made](auto& now, size_t from, auto& was) {
        if (made) was.assign(now.begin() + long(from), now.end());
        else now.insert(now.end(), was.begin(), was.end());
    };
    keep(all_, all, kept.all), keep(wheels_, wheels, kept.wheels), keep(turns_, turns, kept.turns);
}

}  // namespace catui
