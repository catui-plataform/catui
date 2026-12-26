// Controller shown at the top of the controls page, matching the device in use. Pressing X
// (Act::Notices) starts the test mode, which shows all input live. Pressing back twice leaves it.
#pragma once
#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;

// width can be 64, 96 or 216.
const Image& pad_still(App& app, PadKind kind, int width);

// q is the size of a quarter of a key in pixels. The keyboard is 74 x 24 quarters. Keys in `marked`
// (SDL_Scancode) are always highlighted.
void draw_keyboard(App& app, Canvas& c, int cx, int cy, float q, bool live, const std::vector<int>& marked = {});
// Highlights the buttons in `codes` (SDL_GamepadButton or trigger codes). lit goes from 0 to 1.
void draw_pad_marked(App& app, Canvas& c, PadKind kind, int width, int x, int y, const std::vector<int>& codes, float lit);

class PadPreview {
public:
    static constexpr int kClosed = 94, kOpen = 168;  // Including the gap below.
    void start(App& app);
    void stop(App& app);
    bool testing() const { return testing_; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    int height() const;
    void draw(App& app, Canvas& c, const Rect& r);

private:
    bool testing_ = false;
    float open_ = 0;
    float tapped_ = -1;  // Seconds since the first back press, or -1.
};

}  // namespace catui
