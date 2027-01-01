#include "input/input.hpp"

#include "core/platform.hpp"
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace catui {

const std::vector<Binding>& bindings() {
    // SELECT, AC_BACK and MENU are used by TV remotes (Android).
    static const std::vector<Binding> all{
        {Act::Up, {SDL_SCANCODE_UP, SDL_SCANCODE_W}, {SDL_GAMEPAD_BUTTON_DPAD_UP}},
        {Act::Down, {SDL_SCANCODE_DOWN, SDL_SCANCODE_S}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN}},
        {Act::Left, {SDL_SCANCODE_LEFT, SDL_SCANCODE_A}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT}},
        {Act::Right, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT}},
        {Act::Ok, {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_SELECT}, {SDL_GAMEPAD_BUTTON_SOUTH}},
        {Act::Back, {SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_AC_BACK}, {SDL_GAMEPAD_BUTTON_EAST}},
        {Act::Menu, {SDL_SCANCODE_HOME, SDL_SCANCODE_MENU}, {SDL_GAMEPAD_BUTTON_GUIDE}},
        {Act::Edit, {SDL_SCANCODE_F}, {SDL_GAMEPAD_BUTTON_NORTH}},
        {Act::View, {SDL_SCANCODE_SPACE}, {SDL_GAMEPAD_BUTTON_BACK}},
        {Act::PrevPage, {SDL_SCANCODE_Q}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}},
        {Act::NextPage, {SDL_SCANCODE_E, SDL_SCANCODE_TAB}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}},
        {Act::PrevArea, {SDL_SCANCODE_PAGEUP}, {kLeftTrigger}},  // Triggers are an axis in SDL, so they are handled separately.
        {Act::NextArea, {SDL_SCANCODE_PAGEDOWN}, {kRightTrigger}},
        {Act::Notices, {SDL_SCANCODE_N}, {SDL_GAMEPAD_BUTTON_WEST}},
        {Act::Debug, {SDL_SCANCODE_F8}, {}},
        {Act::Start, {}, {SDL_GAMEPAD_BUTTON_START}},
    };
    return all;
}

// Swaps south and east for Nintendo style controls. bindings() uses the Xbox positions.
static int face(int button, bool nintendo) {
    if (!nintendo) return button;
    return button == SDL_GAMEPAD_BUTTON_SOUTH ? SDL_GAMEPAD_BUTTON_EAST : button == SDL_GAMEPAD_BUTTON_EAST ? SDL_GAMEPAD_BUTTON_SOUTH : button;
}

const Mapping& Mapping::standard() {
    static const Mapping kept = [] {
        Mapping m;
        m.pad.fill(-1), m.key.fill(-1);
        auto set = [&](Pad p, int button, int key) { m.pad[size_t(p)] = button, m.key[size_t(p)] = key; };
        set(Pad::B, SDL_GAMEPAD_BUTTON_SOUTH, SDL_SCANCODE_Z), set(Pad::A, SDL_GAMEPAD_BUTTON_EAST, SDL_SCANCODE_X);
        set(Pad::Y, SDL_GAMEPAD_BUTTON_WEST, SDL_SCANCODE_A), set(Pad::X, SDL_GAMEPAD_BUTTON_NORTH, SDL_SCANCODE_S);
        set(Pad::L, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_SCANCODE_Q), set(Pad::R, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_SCANCODE_W);
        set(Pad::L2, kLeftTrigger, -1), set(Pad::R2, kRightTrigger, -1);
        set(Pad::Start, SDL_GAMEPAD_BUTTON_START, SDL_SCANCODE_RETURN), set(Pad::Select, SDL_GAMEPAD_BUTTON_BACK, SDL_SCANCODE_RSHIFT);
        set(Pad::L3, SDL_GAMEPAD_BUTTON_LEFT_STICK, -1), set(Pad::R3, SDL_GAMEPAD_BUTTON_RIGHT_STICK, -1);
        set(Pad::Up, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_SCANCODE_UP), set(Pad::Down, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_SCANCODE_DOWN);
        set(Pad::Left, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_SCANCODE_LEFT), set(Pad::Right, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_SCANCODE_RIGHT);
        return m;
    }();
    return kept;
}

const char* name_of(Pad button) {
    static const char* const names[] = {"b", "y", "select", "start", "up", "down", "left", "right", "a", "x", "l", "r", "l2", "r2", "l3", "r3"};
    return size_t(button) < std::size(names) ? names[size_t(button)] : "";
}

static Act key_act(SDL_Scancode k) {
    for (const Binding& b : bindings())
        for (int key : b.keys)
            if (key == k) return b.act;
    return Act::None;
}
static Act button_act(uint8_t button) {
    for (const Binding& b : bindings())
        for (int it : b.buttons)
            if (it == button) return b.act;
    return Act::None;
}

std::string Input::hold_outside(const std::string& buttons) {
    uint16_t held = 0;
    for (size_t from = 0; from <= buttons.size();) {
        const size_t to = std::min(buttons.find_first_of(" ,+", from), buttons.size());
        const std::string one = buttons.substr(from, to - from);
        from = to + 1;
        if (one.empty()) continue;
        int at = 0;
        while (at < int(Pad::Count) && one != name_of(Pad(at))) ++at;
        if (at == int(Pad::Count)) return one;
        held |= uint16_t(1 << at);
    }
    held_outside = held;
    return {};
}

const char* name_of(PadKind kind) { return kind == PadKind::PlayStation ? "playstation" : kind == PadKind::Nintendo ? "nintendo" : "xbox"; }

static PadKind kind_of(SDL_JoystickID pad) {
    switch (SDL_GetGamepadTypeForID(pad)) {
        case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return PadKind::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PadKind::Nintendo;
        default: return PadKind::Xbox;
    }
}

static const char* printed(PadKind kind, int button) {
    const int k = int(kind);
    auto pick = [k](const char* xbox, const char* ps, const char* nintendo) { return k == 0 ? xbox : k == 1 ? ps : nintendo; };
    switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return pick("a", "cross", "b");
        case SDL_GAMEPAD_BUTTON_EAST: return pick("b", "circle", "a");
        case SDL_GAMEPAD_BUTTON_WEST: return pick("x", "square", "y");
        case SDL_GAMEPAD_BUTTON_NORTH: return pick("y", "triangle", "x");
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return pick("lb", "l1", "l");
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return pick("rb", "r1", "r");
        case SDL_GAMEPAD_BUTTON_START: return pick("menu", "options", "plus");
        case SDL_GAMEPAD_BUTTON_BACK: return pick("view", "share", "minus");
        case SDL_GAMEPAD_BUTTON_GUIDE: return pick("xbox", "ps", "home");
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: return pick("ls", "l3", "ls");
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return pick("rs", "r3", "rs");
        case kLeftTrigger: return pick("lt", "l2", "zl");
        case kRightTrigger: return pick("rt", "r2", "zr");
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return "dpad_up";
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "dpad_down";
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "dpad_left";
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "dpad_right";
        default: return "";
    }
}

std::string Input::prompt(Act a) const {
    if (a == Act::Chat) return chat_key < 0 ? "" : key_prompt(chat_key);
    for (const Binding& b : bindings()) {
        if (b.act != a) continue;
        if (gamepad_last_ && !b.buttons.empty()) return pad_prompt(face(b.buttons[0], nintendo));
        return b.keys.empty() ? "" : key_prompt(b.keys[0]);
    }
    return "";
}

std::string Input::pad_prompt(int code) const {
    const char* printed_on = printed(pad_kind_, code);
    return *printed_on ? std::string(name_of(pad_kind_)) + ":" + printed_on : "";
}

std::string Input::key_prompt(int scancode) {
    std::string name = SDL_GetScancodeName(SDL_Scancode(scancode));
    for (char& c : name) c = c == ' ' ? '_' : char(std::tolower(uint8_t(c)));
    return name.empty() ? "" : "key:" + name;
}

static bool is_direction(Act a) { return a >= Act::Up && a <= Act::Right; }

Input::~Input() {
    for (SDL_Gamepad* p : pads_) SDL_CloseGamepad(p);
}

void Input::direction(Act a, bool down) {
    if (down) {
        push(a);
        held_ = a;
        repeat_in_ = 0.35;
    } else if (held_ == a) held_ = Act::None;
}

void Input::event(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const bool moved = e.type == SDL_EVENT_MOUSE_MOTION;
            const float density = std::max(1.f, SDL_GetWindowPixelDensity(SDL_GetWindowFromEvent(&e)));
            mouse.x = (moved ? e.motion.x : e.button.x) * density, mouse.y = (moved ? e.motion.y : e.button.y) * density;
            mouse.touch = finger = false;
            if (!moved && e.button.button == SDL_BUTTON_LEFT) {
                mouse.down = e.button.down;
                if (mouse.down) mouse.from_x = mouse.x, mouse.from_y = mouse.y;
                taken = false;
            }
            if (const int bit = moved ? 0 : e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : e.button.button == SDL_BUTTON_RIGHT ? 4 : 0)
                buttons = uint8_t(e.button.down ? buttons | bit : buttons & ~bit), clicked = uint8_t(e.button.down ? clicked | bit : clicked);
            if (!moved && e.button.down && e.button.button == SDL_BUTTON_X1) clicked |= 4;
            pointer = true;
            break;
        }
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            if (SDL_GetTouchDeviceType(e.tfinger.touchID) == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE || SDL_GetTouchDeviceType(e.tfinger.touchID) == SDL_TOUCH_DEVICE_INDIRECT_RELATIVE) break;
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(SDL_GetWindowFromEvent(&e), &w, &h);
            touch(e.tfinger.fingerID, e.tfinger.x * float(w), e.tfinger.y * float(h),
                  e.type == SDL_EVENT_FINGER_DOWN ? Touch::Down : e.type == SDL_EVENT_FINGER_MOTION ? Touch::Move : Touch::Up);
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: mouse.wheel += e.wheel.y, mouse.touch = finger = false, pointer = true; break;
        case SDL_EVENT_DROP_FILE:
            if (e.drop.data) dropped = e.drop.data;
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (typing) typed += e.text.text, gamepad_last_ = finger = false;
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* p = SDL_OpenGamepad(e.gdevice.which)) {
                pads_.push_back(p);
                // A gamepad was already connected, so show its prompts from the start.
                if (!keyboard_used_) gamepad_last_ = true, pad_kind_ = kind_of(e.gdevice.which), pointer = false;
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            for (size_t i = 0; i < pads_.size(); ++i)
                if (SDL_GetGamepadID(pads_[i]) == e.gdevice.which) {
                    SDL_CloseGamepad(pads_[i]);
                    pads_.erase(pads_.begin() + long(i));
                    held_ = Act::None;
                    break;
                }
            break;
        // We won't get the key up events.
        case SDL_EVENT_WINDOW_FOCUS_LOST: keys.reset(), buttons = 0, fingers.clear(), taken = false; break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            if (e.key.scancode < keys.size()) keys[e.key.scancode] = e.key.down;
            if (e.key.repeat || (e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))) break;
            if (e.key.down) press = Press{true, int(e.key.scancode)}, mouse_act_ = Act::None;
            if (typing && e.key.down && e.key.scancode == SDL_SCANCODE_V && (e.key.mod & SDL_KMOD_CTRL)) {
                paste();
                break;
            }
            if (typing && ((e.key.scancode >= SDL_SCANCODE_A && e.key.scancode <= SDL_SCANCODE_0) || e.key.scancode == SDL_SCANCODE_SPACE ||
                           (e.key.scancode >= SDL_SCANCODE_MINUS && e.key.scancode <= SDL_SCANCODE_SLASH)))
                break;
            Act a = e.key.scancode == chat_key ? Act::Chat : copies && e.key.scancode == SDL_SCANCODE_C ? Act::Copy : copies && e.key.scancode == SDL_SCANCODE_V ? Act::Paste : key_act(e.key.scancode);
            if (a == Act::None) break;
            gamepad_last_ = false, keyboard_used_ = true;
            if (e.key.scancode != SDL_SCANCODE_AC_BACK) finger = false;  // phones have that one without a keyboard
            if (is_direction(a)) direction(a, e.key.down);
            else if (e.key.down) push(a);
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            Act a = button_act(uint8_t(face(e.gbutton.button, nintendo)));
            if (pads_play && a != Act::Menu) {
                if (is_direction(a) && !e.gbutton.down) direction(a, false);
                break;
            }
            gamepad_last_ = true, pad_kind_ = kind_of(e.gbutton.which), pointer = false, mouse_act_ = Act::None;
            if (e.gbutton.down) press = Press{false, e.gbutton.button};
            if (is_direction(a)) direction(a, e.gbutton.down);
            else if (e.gbutton.down && a != Act::None) push(a);
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                const int t = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
                const bool down = e.gaxis.value > (trigger_[size_t(t)] ? 8000 : 16000);
                if (down && !trigger_[size_t(t)] && !pads_play) {
                    press = Press{false, t ? kRightTrigger : kLeftTrigger};
                    if (const Act a = button_act(uint8_t(t ? kRightTrigger : kLeftTrigger)); a != Act::None) push(a);
                }
                trigger_[size_t(t)] = down;
                if (down && !pads_play) gamepad_last_ = true, pad_kind_ = kind_of(e.gaxis.which), pointer = false;
                break;
            }
            if (std::abs(e.gaxis.value) > 12000 && !pads_play) gamepad_last_ = true, pad_kind_ = kind_of(e.gaxis.which), pointer = false;
            int axis = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX ? 0 : e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY ? 1 : -1;
            if (axis < 0) break;
            int now = stick_[axis] ? (std::abs(e.gaxis.value) > 12000 ? stick_[axis] : 0) : (std::abs(e.gaxis.value) > 18000 ? (e.gaxis.value > 0 ? 1 : -1) : 0);
            if (now == stick_[axis]) break;
            auto act = [&](int side) { return axis ? (side > 0 ? Act::Down : Act::Up) : (side > 0 ? Act::Right : Act::Left); };
            if (stick_[axis]) direction(act(stick_[axis]), false);
            stick_[axis] = now;
            if (pads_play) break;
            if (now) direction(act(now), true);
            gamepad_last_ = true, pad_kind_ = kind_of(e.gaxis.which), pointer = false, mouse_act_ = Act::None;
            break;
        }
        default: break;
    }
}

bool Input::paste() {
    char* text = SDL_GetClipboardText();
    const bool any = text && *text;
    if (any) typed += text;
    SDL_free(text);
    return any;
}

bool Input::remote() const { return press && press->key && press->code == SDL_SCANCODE_AC_BACK; }
bool Input::escape() const { return mouse_act_ != Act::None || (press && press->key && press->code == SDL_SCANCODE_ESCAPE); }

void Input::touch(uint64_t id, float x, float y, Touch what) {
    auto at = std::find_if(fingers.begin(), fingers.end(), [id](const Finger& f) { return f.id == id; });
    if (what == Touch::Down) {
        if (at != fingers.end()) fingers.erase(at);
        auto on = [x, y](const std::vector<Rect>& areas) {
            return std::any_of(areas.begin(), areas.end(), [x, y](const Rect& r) { return x >= float(r.x) && y >= float(r.y) && x < float(r.right()) && y < float(r.bottom()); });
        };
        const bool on_pad = on(pad_areas) && !on(top_areas);
        fingers.push_back({id, x, y, on_pad}), at = fingers.end() - 1;
        gamepad_last_ = false, finger = touch_screen = true;
        // The last finger to touch the screen takes over, so typing with two thumbs works.
        if (!on_pad) finger_id_ = id;
    }
    if (at != fingers.end()) at->x = x, at->y = y;
    const bool on_pad = at != fingers.end() && at->on_pad;
    if (what == Touch::Up && at != fingers.end()) {
        if (at->fresh) at->gone = true;
        else fingers.erase(at);
    }
    if (on_pad || id != finger_id_) return;
    mouse.x = x, mouse.y = y, mouse.touch = finger = pointer = true;
    if (what != Touch::Move) taken = false;
    if (what == Touch::Down) mouse.from_x = mouse.x, mouse.from_y = mouse.y, mouse.down = true, buttons |= 1, clicked |= 1;
    else if (what == Touch::Up) mouse.down = false, buttons &= uint8_t(~1), finger_id_ = 0;
}

void Input::end_frame() {
    std::erase_if(fingers, [](const Finger& f) { return f.gone; });
    for (Finger& f : fingers) f.fresh = false;
}

void Input::click(Act a) { by_mouse(), push(a), mouse_act_ = a; }

void Input::update(double dt) {
    for (float& s : since_) s += float(dt);
    if (typing) muted_ = true;
    else if (keys.none()) muted_ = false;
    if (held_ == Act::None) return;
    repeat_in_ -= dt;
    if (repeat_in_ <= 0) {
        push(held_);
        repeat_in_ = 0.1;
    }
}

Act Input::next() {
    if (queue_.empty()) return Act::None;
    Act a = queue_.front();
    queue_.pop_front();
    given(a);
    return a;
}

bool Input::holding(Act a) const {
    if (mouse.down && mouse_act_ == a) return true;
    for (const Binding& b : bindings()) {
        if (b.act != a) continue;
        for (int k : b.keys)
            if (k >= 0 && k < int(keys.size()) && keys[size_t(k)]) return true;
        for (SDL_Gamepad* p : pads_)
            for (int button : b.buttons)
                if (SDL_GetGamepadButton(p, SDL_GamepadButton(face(button, nintendo)))) return true;
    }
    return false;
}

static std::string id_of(SDL_Gamepad* p) {
    char text[33] = {};
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(SDL_GetGamepadID(p)), text, sizeof text);
    return text;
}

static bool held_on(SDL_Gamepad* p, int code) {
    if (code == kLeftTrigger || code == kRightTrigger)
        return SDL_GetGamepadAxis(p, code == kLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
    return code >= 0 && code < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(p, SDL_GamepadButton(code));
}

std::vector<SDL_Gamepad*> Input::ordered() const {
    std::vector<SDL_Gamepad*> left = pads_, out;
    left.push_back(nullptr);
    // Controllers of the same model share an ID, so take the first one left.
    for (const std::string& id : order)
        for (auto it = left.begin(); it != left.end(); ++it)
            if (*it ? id_of(*it) == id : id == kKeyboardId) {
                out.push_back(*it), left.erase(it);
                break;
            }
    out.insert(out.end(), left.begin(), left.end());
    return out;
}

std::vector<Controller> Input::controllers() const {
    std::vector<Controller> out;
    for (SDL_Gamepad* p : ordered()) {
        if (!p) {
            const bool* down = SDL_GetKeyboardState(nullptr);
            bool pressing = false;
            for (int k = 0; down && k < SDL_SCANCODE_COUNT && !pressing; ++k) pressing = down[k];
            out.push_back({tr("teclado", "keyboard"), kKeyboardId, PadKind::Xbox, pressing, true});
            continue;
        }
        bool pressing = false;
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && !pressing; ++b) pressing = held_on(p, b);
        pressing = pressing || held_on(p, kLeftTrigger) || held_on(p, kRightTrigger);
        const char* name = SDL_GetGamepadName(p);
        out.push_back({name ? name : "", id_of(p), kind_of(SDL_GetGamepadID(p)), pressing});
    }
    return out;
}

bool Input::button(int code) const {
    return std::any_of(pads_.begin(), pads_.end(), [code](SDL_Gamepad* p) { return held_on(p, code); });
}

int16_t Input::axis(int axis) const {
    int16_t most = 0;
    for (SDL_Gamepad* p : pads_)
        if (const int16_t v = SDL_GetGamepadAxis(p, SDL_GamepadAxis(axis)); std::abs(int(v)) > std::abs(int(most))) most = v;
    return most;
}

Players Input::players(const Mapping& m) const {
    Players out{};
    const std::vector<SDL_Gamepad*> by = ordered();
    for (size_t i = 0; i < by.size() && i < out.size(); ++i) {
        SDL_Gamepad* p = by[i];
        PadState& s = out[i];
        if (!p) {
            const bool* down = muted() ? nullptr : SDL_GetKeyboardState(nullptr);
            if (down)
                for (int b = 0; b < int(Pad::Count); ++b)
                    if (const int key = m.key[size_t(b)]; key >= 0 && key < SDL_SCANCODE_COUNT && down[key]) s.set(Pad(b), true);
            // TV remotes only have directions and a center button.
            if (down && down[SDL_SCANCODE_SELECT]) s.set(Pad::A, true);
            continue;
        }
        for (int b = 0; b < int(Pad::Count); ++b)
            if (held_on(p, m.pad[size_t(b)])) s.set(Pad(b), true);
        for (int t = 0; t < 2; ++t)
            if (const int code = m.pad[size_t(t ? Pad::R2 : Pad::L2)]; code == kLeftTrigger || code == kRightTrigger)
                s.triggers[size_t(t)] = std::max<int16_t>(0, SDL_GetGamepadAxis(p, code == kLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        for (int a = 0; a < 4; ++a) s.sticks[size_t(a)] = SDL_GetGamepadAxis(p, SDL_GamepadAxis(SDL_GAMEPAD_AXIS_LEFTX + a));
    }
    out[0].buttons |= uint16_t(held_outside | screen_pad.buttons);
    for (size_t i = 0; i < screen_pad.sticks.size(); ++i)
        if (screen_pad.sticks[i]) out[0].sticks[i] = screen_pad.sticks[i];
    for (PadState& s : out)
        for (int t = 0; t < 2; ++t)  // L2 or R2 mapped to a digital button.
            if (s.held(t ? Pad::R2 : Pad::L2)) s.triggers[size_t(t)] = 32767;
    return out;
}

void Input::pump() {
    SDL_UpdateJoysticks();
    for (SDL_Event e; SDL_PollEvent(&e);) event(e);
}

void Input::plug(PadKind kind) {
    if (!SDL_WasInit(SDL_INIT_GAMEPAD) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD, desc.naxes = SDL_GAMEPAD_AXIS_COUNT, desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    // Use the real vendor and product IDs, so SDL detects the right type (kind_of).
    desc.vendor_id = kind == PadKind::PlayStation ? 0x054c : kind == PadKind::Nintendo ? 0x057e : 0x045e;
    desc.product_id = kind == PadKind::PlayStation ? 0x0ce6 : kind == PadKind::Nintendo ? 0x2009 : 0x0b12;
    desc.name = kind == PadKind::PlayStation ? "DualSense Wireless Controller" : kind == PadKind::Nintendo ? "Nintendo Switch Pro Controller" : "Xbox Series X Controller";
    if (const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc)) pretend_.push_back(id);
    pump();
}

void Input::hold_pretend(const std::vector<int>& buttons) {
    for (const unsigned id : pretend_) {
        SDL_Joystick* stick = SDL_GetJoystickFromID(id);
        if (!stick) continue;
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
            SDL_SetJoystickVirtualButton(stick, b, std::find(buttons.begin(), buttons.end(), b) != buttons.end());
        for (const int t : {kLeftTrigger, kRightTrigger})
            SDL_SetJoystickVirtualAxis(stick, t == kLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
                                       std::find(buttons.begin(), buttons.end(), t) != buttons.end() ? 32767 : -32768);
        auto held = [&](int code) { return std::find(buttons.begin(), buttons.end(), code) != buttons.end(); };
        SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHTY, held(kRightStickUp) ? -32768 : held(kRightStickDown) ? 32767 : 0);
    }
    pump();
}

Act act_from_name(const std::string& n) {
    static const std::pair<const char*, Act> names[] = {{"up", Act::Up}, {"down", Act::Down}, {"left", Act::Left}, {"right", Act::Right},
        {"ok", Act::Ok}, {"back", Act::Back}, {"menu", Act::Menu}, {"edit", Act::Edit}, {"debug", Act::Debug}, {"prev", Act::PrevPage}, {"next", Act::NextPage}, {"view", Act::View}, {"mail", Act::Notices}, {"lt", Act::PrevArea}, {"rt", Act::NextArea}, {"start", Act::Start}, {"chat", Act::Chat}, {"copy", Act::Copy}, {"paste", Act::Paste}};
    for (auto& [name, act] : names)
        if (n == name) return act;
    return Act::None;
}

}  // namespace catui
