// Memory shared between CATui and the guard library inside the game (session/guard), inherited by
// the game's processes. CATui writes the keyboard, mouse and controller state. The guard uses it to
// answer the game's queries, and reports back what the game asked for, like grabs or a hidden
// cursor.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace catui {

constexpr int kStateFd = 198, kGuardFd = 199;
constexpr uint32_t kStateMagic = 0x43545334;  // "CTS4". Change it whenever the layout changes.

// Virtual controllers with the standard SDL layout: 21 buttons (SDL_GamepadButton) and 6 axes
// (SDL_GamepadAxis). Written by CATui every frame and read inside the emulator. Lock-free, since
// they are different processes.
constexpr unsigned kPadPorts = 8;
struct PadChannel {
    std::atomic<int32_t> count{0};  // 0 if the program reads the real controllers.
    std::atomic<int32_t> major{0};  // SDL version used by the emulator, 2 or 3.
    std::atomic<int32_t> active{0};  // 0 while paused, all buttons are released.
    // Set by the guard. 1 on success, -1 if SDL couldn't create them.
    std::atomic<int32_t> attached{0};
    struct Port {
        std::atomic<int32_t> buttons{0}, rumble{0};  // rumble: low | high << 16, set by the game.
        // Raw SDL values, triggers rest at -32768.
        std::atomic<int32_t> axes[6]{{0}, {0}, {0}, {0}, {-32768}, {-32768}};
    } ports[kPadPorts];
    // Sticks go from -32768 to 32767, triggers from 0 to 32767.
    void write(unsigned port, uint32_t buttons, const int16_t sticks[4], const int16_t triggers[2]) {
        if (port >= kPadPorts) return;
        for (int i = 0; i < 4; ++i) ports[port].axes[i].store(sticks[i], std::memory_order_relaxed);
        for (int i = 0; i < 2; ++i) ports[port].axes[4 + i].store(std::clamp(int32_t(triggers[i]), 0, 32767) * 2 - 32768, std::memory_order_relaxed);
        ports[port].buttons.store(int32_t(buttons), std::memory_order_release);
    }
};
static_assert(std::atomic<int32_t>::is_always_lock_free, "the pads are shared between processes");

struct SharedState {
    uint32_t magic;
    int32_t child_pid, exited, exit_code, launch_errno;
    uint32_t input_active, buttons;  // X11 Button1Mask...
    uint64_t source_window;  // Window that receives keyboard input. The outer one on Wine.
    int32_t mouse_x, mouse_y;
    unsigned char keys[32];  // X11 keycodes
    uint64_t raw_input_window;
    uint32_t pointer_grabbed, cursor_hidden;
    // Presses older than this happened while paused.
    uint64_t input_enabled_monotonic_ms, input_enabled_realtime_ms;
    PadChannel pads;
};

}  // namespace catui
