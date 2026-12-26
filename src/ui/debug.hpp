// Debug panel (F8). Changes are applied immediately and saved.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"

namespace catui {

class App;

class Debug {
public:
    void toggle(App& app);
    void update(App& app);
    void draw(App& app, Canvas& c);

private:
    struct Row {
        std::string name;
        float value, original, least, most;
        std::function<void(float)> set;
        // Set for color sliders. Returns the color at each position.
        std::function<Color(float)> color;
    };
    struct Action {
        std::string name;
        std::function<void()> run;
        Color tint = 0;
        bool plain = false;
    };
    struct Tab {
        std::string name;
        std::vector<Row> rows;
        std::vector<Action> actions = {};
    };
    std::vector<Tab> tabs(App& app);
    Rect tab(int i) const { return {box_.x + 10, box_.y + 28 + i * 16, 58, 13}; }
    Rect row(int i) const { return {box_.x + 76, box_.y + 28 + i * 14, box_.w - 86, 14}; }
    Rect line(int i) const { return {box_.x + 180, row(i).y + 5, box_.w - 180 - 42, 4}; }
    Rect close() const { return {box_.right() - 23, box_.y + 8, 15, 13}; }
    Rect reset() const { return {box_.x + 76, box_.bottom() - 22, box_.w - 86, 13}; }
    Rect action(int i, int count) const {
        const int w = (box_.w - 86 - 4) / 2, lines = (count + 1) / 2;
        return {box_.x + 76 + (i % 2) * (w + 4), box_.bottom() - 40 - (lines - 1 - i / 2) * 17, count == 1 ? box_.w - 86 : w, 13};
    }

    enum { kNothing = -1, kWindow = -2, kButton = -3 };
    bool open_ = false, was_down_ = false;
    int tab_ = 0, held_ = kNothing, from_x_ = 0, from_y_ = 0;
    Rect box_;
    float hsv_[2][3] = {};  // Stored separately, because a gray has no hue to convert back from.
};

}  // namespace catui
