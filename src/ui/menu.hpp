#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;

class Menu {
public:
    struct Item {
        std::string text;
        std::function<void()> run;
        std::function<std::string()> value = nullptr;
        std::function<void(int)> change = nullptr;
        const char* const* icon = nullptr;  // 9 x 7 (`mask`), only for draw_beside.
        bool danger = false;  // Shown in the warning color, for actions that delete something.
        // For the dock's quick menu: opens a submenu and sets the initial item. The items of that
        // submenu (save slots) have a screenshot, a description, and may be empty.
        std::function<std::vector<Item>(int&)> inside = nullptr;
        std::shared_ptr<const Image> picture = nullptr;
        std::string about = "";
        bool empty = false;
    };
    std::string title;
    std::vector<Item> items;
    void open() { index_ = 0, shown_ = 0, cursor_ = 0, open_ = true, placed_ = false; }
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    int index() const { return index_; }
    void act(App& app, Act a);
    void update(double dt);
    void draw(App& app, Canvas& c);
    // Small popup next to `what`, without the cat.
    void draw_beside(App& app, Canvas& c, const Rect& what);
    // Call it in update with the current position of `what`. The popup stays on the same side while
    // it fits.
    void aim(const Rect& what, int width, int height, double dt);

private:
    void draw_list(App& app, Canvas& c, const Rect& r, bool beside = false);
    int index_ = 0;
    float shown_ = 0, cursor_ = 0;
    float out_ = 0, alive_ = 0;
    float x_ = 0, y_ = 0;
    bool right_ = true, placed_ = false;
    bool open_ = false;
    Canvas layer_;
};

}  // namespace catui
