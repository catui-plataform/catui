// Draws things made of plastic or glass from shapes, lit from the top left, in pixel art: the console
// body and the buttons to touch (ui/touch_pad). Slow, so the images are kept.
#pragma once
#include <array>
#include <vector>

#include "gfx/canvas.hpp"

namespace catui {

// Union of rotated boxes with rounded corners. In canvas pixels, but not limited to whole ones.
class Solid {
public:
    static Solid box(float x, float y, float w, float h, float radius);
    static Solid box(float x, float y, float w, float h, const std::array<float, 4>& radii);  // clockwise, from the top left
    static Solid circle(float cx, float cy, float radius);
    static Solid pill(float cx, float cy, float w, float h, float degrees = 0);
    static Solid cross(float cx, float cy, float size, float arm, float radius);
    Solid& add(const Solid& other);
    Solid turned(float degrees) const;  // around the center of its first box
    float at(float x, float y) const;  // distance to the edge, negative inside
    Rect bounds() const;

private:
    struct Box {
        float cx, cy, w, h;
        std::array<float, 4> radii;
        float cos = 1, sin = 0;
    };
    std::vector<Box> boxes_;
};

struct Plastic {
    float top = 0.16f, bottom = -0.22f;  // Light of its surface, from -1 to 1.
    float bevel = 5, edge = 0.5f;  // Width in pixels and strength of the rounded edge.
    float rim = 0.4f;
    int steps = 14;  // Shades from -1 to 1.
    bool dithered = true;
};

class Mould {
public:
    // The area of the canvas it draws on. Everything is placed in canvas coordinates.
    explicit Mould(const Rect& area) : area_(area), image_(area.w, area.h) {}
    Mould(const Image& from, const Rect& area);  // Starts as a copy of that area of from.
    void plastic(const Solid& s, Color c, const Plastic& p = {});
    void recess(const Solid& s, Color c, float depth, float rim = 0.3f);
    void fill(const Solid& s, Color c, float alpha);
    // A button with sides, over a gap in the body. Pressed ones are lower.
    void button(const Solid& s, Color c, int tall, bool pressed, bool dome);
    // Pressed ones light up in that color.
    void glass(const Solid& s, float opacity, bool pressed, Color light);
    void triangle(float cx, float cy, float size, int dx, int dy, Color c, float alpha);
    void keep_button(const Solid& s, int tall);  // Erases everything else.
    const Image& image() const { return image_; }

private:
    template <class Paint>
    void each(const Rect& where, Paint paint);
    void put(int x, int y, Color c, float alpha);
    Rect area_;
    Image image_;
};

}  // namespace catui
