// Buttons on the screen to play with the fingers. Some consoles have a body: the whole screen looks like
// the console, with the game in its place. The others have only the buttons, see-through, over the game.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "gfx/mould.hpp"
#include "session/session.hpp"

namespace catui {

class App;
struct Game;
struct System;

struct TouchLook {
    // Auto: while a finger was the last thing used, so a controller hides them.
    enum class Show { Auto, Always, Never, Count } show = Show::Auto;
    bool body = true;  // Never with a controller connected.
    int opacity = 60, size = 100;  // In percent. Only for the buttons without a body.
    static constexpr int kStep = 10, kFaintest = 20, kSmallest = 70, kLargest = 120;
    bool operator==(const TouchLook&) const = default;
};
const char* name_of(TouchLook::Show show);

class TouchPad {
public:
    static bool has_body(const System* system);
    static bool plays(const System* system);  // False for PC games.
    // Call it every frame. listens: the fingers go to the game. hurry: the game can be sped up.
    // shape: aspect ratio of the game, 0 if unknown.
    void update(App& app, const Game& game, bool listens, bool hurry, float shape);
    bool is_seen() const { return seen_; }
    bool in_body() const { return seen_ && !plate_.empty(); }
    bool hurries() const { return seen_ && hurries_; }
    const Image& plate() const { return plate_; }  // The body, the size of the canvas.
    Rect screen() const { return screen_; }  // Room for the game in the body.
    void draw(Canvas& c) const;
    // Preview for the settings.
    static Image picture(const System* system, bool body, const TouchLook& look, Color light, int w, int h);

private:
    friend class PadMaker;
    enum class Kind { Button, Cross, Stick, Menu, Hurry };
    struct Key {
        Kind kind = Kind::Button;
        Pad pad = Pad::Count;  // Stick: the button when it's clicked.
        int aim_x = 0, aim_y = 0;  // Pushes the right stick instead (the C buttons of the N64).
        Solid shape;
        float cx = 0, cy = 0, reach = 0;
        Rect at;
        Image up, down;  // up is empty in a body, where it's part of the plate.
        std::array<Image, 4> arms;  // Cross: up, down, left and right pressed, with the area `at`.
        double tapped = -1;
        bool clicked = false, held = false;
        float x = 0, y = 0;  // Position of a stick, from -1 to 1.
        int pressed = 0;  // Arms of a cross, one bit each.
    };
    using Look = std::vector<int>;
    struct Wear {
        bool body = false, hurry = true;
        bool wide = false;  // The game is wider than 4:3.
        bool dark = true;
    };
    void make(const System* system, const Wear& wear, const TouchLook& look, Color light, int w, int h);
    void read(App& app);

    std::vector<Key> keys_;
    Image plate_;
    Rect screen_;
    Look made_;
    std::map<uint64_t, int> holds_;  // Key each finger started on, only for crosses and sticks. -1 for others.
    bool seen_ = false, hurries_ = false;
    uint16_t was_ = 0;
};

}  // namespace catui
