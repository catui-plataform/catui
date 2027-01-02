#pragma once
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;

class Menu {
public:
    // Sizes chosen in a grid, by touching the last cell of one. For an item with `sizes`.
    struct Sizes {
        enum State { None, NoRoom, Free };
        int columns = 3, rows = 3;
        bool counted = false;  // The cells are lengths from 1, row by row, as for a divider.
        std::function<std::array<int, 2>()> now;
        std::function<State(std::array<int, 2>)> state;
        std::function<void(std::array<int, 2>)> set;
    };
    struct Item {
        std::string text;
        std::function<void()> run;
        std::function<std::string()> value = nullptr;
        const char* const* icon = nullptr;  // 9 x 7 (`mask`).
        bool danger = false;  // Shown in the warning color, for actions that delete something.
        // For the dock's quick menu: opens a submenu and sets the initial item. The items of that
        // submenu (save slots) have a screenshot, a description, and may be empty.
        std::function<std::vector<Item>(int&)> inside = nullptr;
        std::shared_ptr<const Image> picture = nullptr;
        std::string about = "";
        bool empty = false;
        std::shared_ptr<const Sizes> sizes = nullptr;
    };
    std::vector<Item> items;
    void open() { index_ = 0, open_ = true, placed_ = sizing_ = false; }
    void close() { open_ = false; }
    bool back() { return std::exchange(sizing_, false); }  // From the sizes to the squares. False if they aren't open.
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    int index() const { return index_; }
    void act(App& app, Act a);
    void update(double dt);
    // Popup next to `what`, with its items as large squares.
    void draw_beside(App& app, Canvas& c, const Rect& what);
    // Call it in update with the current position of `what`. The popup stays on the same side while
    // it fits. top: the highest it goes when it is above or below `what`.
    void aim(const Rect& what, int width, int height, double dt, int top = 4);

private:
    void draw_inside(App& app, Canvas& c, const Rect& r);
    void draw_sizes(App& app, Canvas& c, const Rect& r, const Sizes& sizes);
    int index_ = 0;
    float out_ = 0, alive_ = 0;
    float x_ = 0, y_ = 0;
    bool right_ = true, placed_ = false;
    bool over_ = false, under_ = false;  // Above or below, when neither side has room.
    bool sizing_ = false;
    bool open_ = false;
    Canvas layer_;
};

// Large squares, easy to touch, two per row. With an odd number, the last one takes the whole row.
namespace blocks {
constexpr int kHigh = 40, kGap = 5;
std::array<int, 2> size(int count);  // Of the panel around them.
Rect place(const Rect& panel, int i, int count);
int step(int at, int count, Act a);  // Up and down go around.
void draw(App& app, Canvas& c, const Rect& r, const Menu::Item& item, bool on);
}  // namespace blocks

}  // namespace catui
