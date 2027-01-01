// Turns keyboard and gamepad input into menu actions (Act) and game input.
#pragma once
#include <array>
#include <bitset>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "session/session.hpp"

union SDL_Event;
struct SDL_Gamepad;

namespace catui {

// View: toggles how a screen shows its content. Notices: player page, search in the library, or
// clear history in the store. PrevArea, NextArea: previous or next screen on the dock. Start:
// confirms text input, otherwise it belongs to the game. Chat: writes to the party over a game, with
// the key in Input::chat_key.
enum class Act { None, Up, Down, Left, Right, Ok, Back, Menu, Edit, PrevPage, NextPage, View, Notices, Debug, PrevArea, NextArea, Start, Chat, Copy, Paste, Count };

// Maps keys and gamepad buttons to an Act. Button prompts show the first entry of each list
// (Input::prompt). Buttons are identified by position (SDL_GamepadButton), not by their label.
struct Binding {
    Act act;
    std::vector<int> keys;  // SDL_Scancode
    std::vector<int> buttons;  // SDL_GamepadButton
};
const std::vector<Binding>& bindings();

// Unknown gamepads are treated as Xbox, which is the layout SDL maps them to.
enum class PadKind { Xbox, PlayStation, Nintendo };
const char* name_of(PadKind kind);
// Names used by the API and in config.json, like "b", "start" or "l2".
const char* name_of(Pad button);

// Codes for the triggers, placed after the SDL buttons.
inline constexpr int kLeftTrigger = 100, kRightTrigger = 101;
// The right stick pushed up or down, only for hold_pretend.
inline constexpr int kRightStickUp = 102, kRightStickDown = 103;
// Gamepad button (or trigger) and key assigned to each game button, -1 for none. Shared by all
// players. The keyboard is always player 1.
struct Mapping {
    std::array<int, size_t(Pad::Count)> pad{}, key{};
    static const Mapping& standard();
    bool operator==(const Mapping&) const = default;
};
struct Controller {
    std::string name, id;  // id is the GUID or "keyboard", and is used to remember the player order.
    PadKind kind;
    bool pressing;  // Any button is held. Shows who is holding which controller.
    bool keyboard = false;
};
inline constexpr const char* kKeyboardId = "keyboard";
struct Press {
    bool key = false;
    int code = -1;
};

struct Mouse {
    float x = -1, y = -1, wheel = 0;
    bool down = false;
    bool touch = false;  // It's a finger, so there is no hovering and dragging scrolls (Spots).
    float from_x = -1, from_y = -1;  // Where the button was pressed.
};

struct Finger {
    uint64_t id = 0;
    float x = 0, y = 0;  // In window pixels.
    bool on_pad = false;  // It landed on the buttons on the screen, so it isn't the mouse.
    bool fresh = true;  // No frame has seen it yet.
    bool gone = false;  // Lifted before a frame saw it. Kept for one, so quick taps are not missed.
};

class Input {
public:
    ~Input();
    void event(const SDL_Event& e);
    void update(double dt);
    Act next();  // Returns Act::None when the queue is empty.
    void push(Act a) { queue_.push_back(a); }
    void clear() { queue_.clear(); }
    // Seconds since the last press. Used to show the key as pressed for a moment.
    float since(Act a) const { return since_[size_t(a)]; }
    void given(Act a) { since_[size_t(a)] = 0; }
    // Current game input, with controllers assigned to players by `order`.
    Players players(const Mapping& mapping) const;
    std::vector<Controller> controllers() const;
    // True if held on any gamepad. Accepts SDL_GamepadButton or a trigger code.
    bool button(int code) const;
    // Value of the gamepad where the SDL_GamepadAxis is furthest from the center.
    int16_t axis(int axis) const;
    // Controller IDs in player order. Unknown ones go last, followed by the keyboard
    // (Settings::pad_order).
    std::vector<std::string> order;
    bool nintendo = false;  // Swaps the confirm and back buttons, like on a Nintendo controller.
    std::optional<Press> press;
    bool remote() const;  // The last press was the back button of a TV remote (Android).
    // The last press was Escape, which should leave a text field. Backspace only erases.
    bool escape() const;
    std::string pad_prompt(int code) const;  // Name of the button image, like "xbox:lt".
    static std::string key_prompt(int scancode);  // Name of the key image, like "key:return".
    bool holding(Act a) const;  // True while any key or button bound to the action is held.
    Mouse mouse;
    std::bitset<512> keys;  // Held keys (SDL_Scancode). PC games read these directly (Desktop).
    uint8_t buttons = 0;  // Mouse buttons: 1 left, 2 middle, 4 right.
    uint8_t clicked = 0;  // Buttons pressed since the last frame, so short clicks are not missed.
    void by_mouse() { gamepad_last_ = false, keyboard_used_ = true, mouse_act_ = Act::None; }
    bool from_mouse() const { return mouse_act_ != Act::None; }
    void click(Act a);
    enum class Touch { Down, Move, Up };
    void touch(uint64_t id, float x, float y, Touch what);
    void end_frame();
    // Keeps the current press for the caller, as if there was none for the others. Call it while `taken`.
    void take() { taken = mouse.down || taken, mouse.down = false, clicked &= uint8_t(~1), buttons &= uint8_t(~1); }
    bool taken = false;  // Until it's released.
    std::vector<Finger> fingers;  // Those on the screen now.
    bool touch_screen = false;  // The device has one, or a finger was used.
    // Set every frame while the buttons on the screen are used (ui/touch_pad): where they are, in window
    // pixels, and what they hold, which goes to player 1.
    std::vector<Rect> pad_areas;
    std::vector<Rect> top_areas;  // Drawn over those buttons (ui/notices), in window pixels.
    PadState screen_pad;
    // Whether the cursor is visible. Hidden by the gamepad, shown again by the mouse.
    bool pointer = true;
    bool typing = false;  // The screen wants text input, so letters are not treated as buttons.
    // C and V give Act::Copy and Act::Paste, with or without Ctrl. They are not in bindings() because
    // other screens may use these keys.
    bool copies = false;
    // Key for Act::Chat, or -1 while it belongs to the game. It's not in bindings() because it
    // depends on the keys the game uses.
    int chat_key = -1;
    // Text is being typed over a running game, so the gamepads keep playing and give no actions.
    bool pads_play = false;
    // True while typing and until the keys are released, so the game doesn't see them.
    bool muted() const { return typing || muted_; }
    std::string typed;  // Text typed or pasted since it was last consumed.
    bool paste();       // Adds the text of the clipboard to it. False if there is none.
    std::string dropped;
    uint16_t held_outside = 0;
    // Holds these buttons of the game, named by name_of and separated by spaces, commas or +. Returns the
    // name that is wrong, if there is one, and then nothing changes.
    std::string hold_outside(const std::string& buttons);
    bool using_gamepad() const { return gamepad_last_; }
    bool has_gamepad() const { return !pads_.empty(); }  // Connected, or part of the device.
    // The last thing used was a finger. Unlike mouse.touch, typing on a keyboard also clears it.
    bool finger = false;
    bool touching() const { return finger && !gamepad_last_; }  // Shows marks to touch instead of buttons.
    bool without_keys() const { return gamepad_last_ || finger; }  // Needs the on-screen keyboard to type.
    PadKind pad_kind() const { return pad_kind_; }
    void pretend(bool pad, PadKind kind = PadKind::Xbox) { gamepad_last_ = pad, pad_kind_ = kind, pointer = !pad; }
    // Virtual controllers for the API (plug, buttons). Without a window nothing else reads their
    // events, so they are handled here.
    void plug(PadKind kind);
    void hold_pretend(const std::vector<int>& buttons);
    // Image name for the button bound to an action on the device in use, like "key:return" or
    // "xbox:a" (ui/prompts). Empty if there is none.
    std::string prompt(Act a) const;

private:
    void direction(Act a, bool down);
    std::vector<SDL_Gamepad*> ordered() const;  // Null stands for the keyboard.
    std::vector<SDL_Gamepad*> pads_;
    std::deque<Act> queue_;
    Act held_ = Act::None;
    Act mouse_act_ = Act::None;
    std::array<float, size_t(Act::Count)> since_ = [] { std::array<float, size_t(Act::Count)> a; a.fill(9); return a; }();
    double repeat_in_ = 0;
    uint64_t finger_id_ = 0;  // SDL_FingerID, 0 for none.
    std::array<int, 2> stick_{};
    std::array<bool, 2> trigger_{};
    std::vector<unsigned> pretend_;  // SDL_JoystickID of the virtual controllers.
    void pump();
    bool gamepad_last_ = false;
    bool keyboard_used_ = false, muted_ = false;
    PadKind pad_kind_ = PadKind::Xbox;
};

Act act_from_name(const std::string& name);

}  // namespace catui
