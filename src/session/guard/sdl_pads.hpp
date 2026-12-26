// Virtual controllers for emulators. They are created inside the emulator's own SDL
// (SDL_AttachVirtualJoystick) and read their state from shared memory (PadChannel,
// session/seamless_state.hpp). Real controllers are hidden, so the emulator always sees the same,
// already configured ones.
// SDL functions are replaced either through SDL_DYNAPI_entry, when SDL_DYNAMIC_API points to the
// guard, or through dlsym. Based on catui-seamless from the Godot version (src/input).
#pragma once
#if defined(__linux__) && !defined(__LINUX__)
#define __LINUX__ 1
#endif
// Must match how SDL is built on Linux, it changes the layout of its function table.
#define HAVE_STDIO_H 1
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "session/seamless_state.hpp"

namespace catui {
struct GamepadFrame {
    uint32_t buttons = 0;
    int16_t axes[6] = {0, 0, 0, 0, -32768, -32768};  // Raw SDL values, triggers rest at -32768.
};
using SymbolLookup = void *(*)(void *, const char *);
using ReadGamepad = GamepadFrame (*)(void *, unsigned);
using WriteRumble = bool (*)(void *, unsigned, uint16_t, uint16_t);
constexpr unsigned GAMEPAD_PORTS = kPadPorts;

class VirtualGamepads {
    // Mirrors the public SDL descriptors, without requiring either SDL SDK in the guard build.
    // SDL2's version is 1; SDL3 uses sizeof(descriptor).
    struct Desc2 {
        uint16_t version, type, naxes, nbuttons, nhats, vendor, product, padding;
        uint32_t buttons, axes;
        const char *name;
        void *userdata;
        void (*update)(void *);
        void (*player)(void *, int);
        void *rumble, *triggers, *led, *effect;
    };
    struct Desc3 {
        uint32_t version;
        uint16_t type, padding, vendor, product, naxes, nbuttons, nballs, nhats;
        uint16_t ntouchpads, nsensors, padding2[2];
        uint32_t buttons, axes;
        const char *name;
        const void *touchpads, *sensors;
        void *userdata;
        void (*update)(void *);
        void (*player)(void *, int);
        void *rumble, *triggers, *led, *effect, *enable_sensors, *cleanup;
    };
    static_assert(sizeof(Desc3) == (sizeof(void *) == 8 ? 136 : 84), "SDL3 descriptor ABI");
    struct Port { VirtualGamepads *owner = nullptr; unsigned index = 0; void *joystick = nullptr; uint32_t id = 0; };
    std::array<Port, GAMEPAD_PORTS> ports{};
    int major = 0;
    unsigned count = 0;
    void *module = nullptr, *context = nullptr;
    SymbolLookup lookup = nullptr;
    ReadGamepad read = nullptr;
    WriteRumble feedback = nullptr;
    void *axis_setter = nullptr, *button_setter = nullptr;
    template<typename T> T symbol(const char *name) { return reinterpret_cast<T>(lookup(module, name)); }
    static void update(void *data) {
        auto &port = *static_cast<Port *>(data);
        auto &owner = *port.owner;
        if (!port.joystick) return;
        GamepadFrame frame = owner.read ? owner.read(owner.context, port.index) : GamepadFrame{};
        // Setters only stage input; SDL applies it as part of this Update call.
        for (int axis = 0; axis < 6; ++axis) {
            if (owner.major == 2) reinterpret_cast<int (*)(void *, int, int16_t)>(owner.axis_setter)(port.joystick, axis, frame.axes[axis]);
            else reinterpret_cast<bool (*)(void *, int, int16_t)>(owner.axis_setter)(port.joystick, axis, frame.axes[axis]);
        }
        for (int button = 0; button < 21; ++button) {
            bool pressed = (frame.buttons & (1u << button)) != 0;
            if (owner.major == 2) reinterpret_cast<int (*)(void *, int, uint8_t)>(owner.button_setter)(port.joystick, button, pressed);
            else reinterpret_cast<bool (*)(void *, int, bool)>(owner.button_setter)(port.joystick, button, pressed);
        }
    }
    static int rumble2(void *data, uint16_t low, uint16_t high) {
        auto &port = *static_cast<Port *>(data);
        auto &owner = *port.owner;
        return owner.feedback && owner.feedback(owner.context, port.index, low, high) ? 0 : -1;
    }
    static bool rumble3(void *data, uint16_t low, uint16_t high) { return rumble2(data, low, high) == 0; }
public:
    VirtualGamepads() = default;
    VirtualGamepads(const VirtualGamepads &) = delete;
    VirtualGamepads &operator=(const VirtualGamepads &) = delete;
    // Caller must initialize SDL's joystick subsystem first, and keep it alive until detach(). A
    // failed attachment rolls back every port already made.
    bool attach(void *sdl, SymbolLookup loader, int abi, unsigned port_count, ReadGamepad reader, void *userdata, WriteRumble writer = nullptr) {
        if (count || !loader || !sdl || (abi != 2 && abi != 3) || !port_count || port_count > GAMEPAD_PORTS) return false;
        module = sdl; lookup = loader; major = abi; read = reader; context = userdata; feedback = writer;
        const char *required2[] = {"SDL_JoystickAttachVirtualEx", "SDL_JoystickOpen", "SDL_JoystickClose", "SDL_JoystickDetachVirtual", "SDL_JoystickSetVirtualAxis", "SDL_JoystickSetVirtualButton"};
        const char *required3[] = {"SDL_AttachVirtualJoystick", "SDL_OpenJoystick", "SDL_CloseJoystick", "SDL_DetachVirtualJoystick", "SDL_SetJoystickVirtualAxis", "SDL_SetJoystickVirtualButton"};
        // SDL2 indices move on hotplug: detach by a fresh instance-ID scan.
        for (auto name : required2) {
            if (abi == 2 && !lookup(module, name)) return false;
        }
        for (auto name : required3) if (abi == 3 && !lookup(module, name)) return false;
        if (abi == 2 && (!lookup(module, "SDL_NumJoysticks") || !lookup(module, "SDL_JoystickGetDeviceInstanceID"))) return false;
        axis_setter = lookup(module, abi == 2 ? "SDL_JoystickSetVirtualAxis" : "SDL_SetJoystickVirtualAxis");
        button_setter = lookup(module, abi == 2 ? "SDL_JoystickSetVirtualButton" : "SDL_SetJoystickVirtualButton");
        for (unsigned i = 0; i < port_count; ++i) {
            auto &port = ports[i]; port.owner = this; port.index = i;
            if (abi == 2) {
                Desc2 desc{}; desc.version = 1; desc.type = 1; desc.naxes = 6; desc.nbuttons = 21;
                desc.vendor = 0x1209; desc.product = uint16_t(0xca00 + i); desc.name = "CATui Virtual Controller";
                desc.buttons = (1u << 21) - 1; desc.axes = 63; desc.userdata = &port; desc.update = update;
                if (feedback) desc.rumble = abi == 2 ? reinterpret_cast<void *>(&rumble2) : reinterpret_cast<void *>(&rumble3);
                int index = symbol<int (*)(const Desc2 *)>("SDL_JoystickAttachVirtualEx")(&desc);
                if (index < 0) { detach(); return false; }
                port.id = uint32_t(symbol<int32_t (*)(int)>("SDL_JoystickGetDeviceInstanceID")(index));
                ++count;
                port.joystick = symbol<void *(*)(int)>("SDL_JoystickOpen")(index);
            } else {
                Desc3 desc{}; desc.version = sizeof(desc); desc.type = 1; desc.naxes = 6; desc.nbuttons = 21;
                desc.vendor = 0x1209; desc.product = uint16_t(0xca00 + i); desc.name = "CATui Virtual Controller";
                desc.buttons = (1u << 21) - 1; desc.axes = 63; desc.userdata = &port; desc.update = update;
                if (feedback) desc.rumble = abi == 2 ? reinterpret_cast<void *>(&rumble2) : reinterpret_cast<void *>(&rumble3);
                port.id = symbol<uint32_t (*)(const Desc3 *)>("SDL_AttachVirtualJoystick")(&desc);
                if (!port.id) { detach(); return false; }
                ++count;
                port.joystick = symbol<void *(*)(uint32_t)>("SDL_OpenJoystick")(port.id);
            }
            if (!port.joystick) { detach(); return false; }
            update(&port);
        }
        return true;
    }
    void *joystick(unsigned port) const { return port < count ? ports[port].joystick : nullptr; }
    bool owns_instance(uint32_t id) const {
        for (unsigned port = 0; port < count; ++port) if (ports[port].id == id) return true;
        return false;
    }

    // SDL_Quit already destroys these devices. Do not close freed SDL handles.
    void abandon() { for (auto &port : ports) port = {}; count = 0; }
    void detach() {
        while (count) {
            auto &port = ports[--count];
            if (major == 2) {
                if (port.joystick) symbol<void (*)(void *)>("SDL_JoystickClose")(port.joystick);
                int devices = symbol<int (*)()>("SDL_NumJoysticks")();
                for (int i = 0; i < devices; ++i) {
                    if (uint32_t(symbol<int32_t (*)(int)>("SDL_JoystickGetDeviceInstanceID")(i)) == port.id) {
                        symbol<int (*)(int)>("SDL_JoystickDetachVirtual")(i); break;
                    }
                }
            } else {
                if (port.joystick) symbol<void (*)(void *)>("SDL_CloseJoystick")(port.joystick);
                symbol<bool (*)(uint32_t)>("SDL_DetachVirtualJoystick")(port.id);
            }
            port = {};
        }
    }
};

inline GamepadFrame read_pad(void *data, unsigned port) {
    auto *channel = static_cast<PadChannel *>(data);
    GamepadFrame frame;
    if (!channel || !channel->active.load(std::memory_order_acquire) || port >= unsigned(channel->count.load())) return frame;
    frame.buttons = uint32_t(channel->ports[port].buttons.load(std::memory_order_acquire));
    for (int i = 0; i < 6; ++i) frame.axes[i] = int16_t(channel->ports[port].axes[i].load(std::memory_order_relaxed));
    return frame;
}
inline bool rumble_pad(void *data, unsigned port, uint16_t low, uint16_t high) {
    auto *channel = static_cast<PadChannel *>(data);
    if (!channel || port >= unsigned(channel->count.load())) return false;
    channel->ports[port].rumble.store(channel->active.load() ? int32_t(uint32_t(low) | uint32_t(high) << 16) : 0);
    return true;
}
}  // namespace catui

// The platform defines CATUI_SDL_API(name), CATUI_SDL_EXPORT and catui_sdl_context(major). Calls
// into SDL itself bypass the replacements, so nothing is mapped twice.
struct CatuiSDLFilter { void *callback = nullptr, *userdata = nullptr; };
struct CatuiSDLContext {
    void *module = nullptr;
    catui::SymbolLookup lookup = nullptr;
    catui::PadChannel *channel = nullptr;
    catui::VirtualGamepads pads;
    std::atomic_bool ready{false}, filter_installed{false};
    bool dynapi = false, attaching = false;
    std::array<int, 8> initial_indices{{-1, -1, -1, -1, -1, -1, -1, -1}};
    std::atomic<std::shared_ptr<CatuiSDLFilter>> filter;
    std::recursive_mutex mutex;
    template<typename T> T api(const char *name) { return reinterpret_cast<T>(lookup(module, name)); }
};
static CatuiSDLContext *catui_sdl_context(int major);
static thread_local int catui_sdl_depth = 0;
static thread_local int catui_sdl_refilter_depth = 0;
struct CatuiSDLRefilter { CatuiSDLRefilter() { ++catui_sdl_refilter_depth; } ~CatuiSDLRefilter() { --catui_sdl_refilter_depth; } };
static void catui_sdl_install_filter(CatuiSDLContext *s, int major);
struct CatuiSDLCall { CatuiSDLCall() { ++catui_sdl_depth; } ~CatuiSDLCall() { --catui_sdl_depth; } };
static bool catui_sdl_prepare(CatuiSDLContext *s, int major) {
    if (!s || catui_sdl_depth || !s->channel || !s->channel->count.load() || (s->channel->major.load() && s->channel->major.load() != major)) return false;
    std::lock_guard<std::recursive_mutex> lock(s->mutex);
    if (!s->ready) {
        CatuiSDLCall call;
        auto initialized = s->api<uint32_t (*)(uint32_t)>("SDL_WasInit");
        if (!initialized || !initialized(0x200)) return false;
        catui_sdl_install_filter(s, major);
        s->attaching = true;
        s->ready = s->pads.attach(s->module, s->lookup, major, s->channel->count.load(), catui::read_pad, s->channel, catui::rumble_pad);
        s->attaching = false;
        s->channel->attached.store(s->ready ? 1 : -1);
    }
    return s->ready.load();
}
static int catui_sdl_index(CatuiSDLContext *s, int index) {
    if (index < 0 || index >= s->channel->count.load()) return -1;
    void *joy = s->pads.joystick(index);
    if (!joy) return -1;
    int32_t id = s->api<int32_t (*)(void *)>("SDL_JoystickInstanceID")(joy);
    int count = s->api<int (*)()>("SDL_NumJoysticks")();
    for (int i = 0; i < count; ++i) if (s->api<int32_t (*)(int)>("SDL_JoystickGetDeviceInstanceID")(i) == id) return i;
    return -1;
}
struct CatuiSDLGUID { uint8_t data[16]; };
CATUI_SDL_EXPORT int CATUI_SDL_API(SDL_NumJoysticks)() {
    auto *s = catui_sdl_context(2);
    if (!s) return 0;
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    return managed ? s->channel->count.load() : s->api<int (*)()>("SDL_NumJoysticks")();
}
CATUI_SDL_EXPORT int CATUI_SDL_API(SDL_IsGameController)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<int (*)(int)>("SDL_IsGameController");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT void * CATUI_SDL_API(SDL_JoystickOpen)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<void * (*)(int)>("SDL_JoystickOpen");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT void * CATUI_SDL_API(SDL_GameControllerOpen)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<void * (*)(int)>("SDL_GameControllerOpen");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT CatuiSDLGUID CATUI_SDL_API(SDL_JoystickGetDeviceGUID)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<CatuiSDLGUID (*)(int)>("SDL_JoystickGetDeviceGUID");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT int32_t CATUI_SDL_API(SDL_JoystickGetDeviceInstanceID)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<int32_t (*)(int)>("SDL_JoystickGetDeviceInstanceID");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT const char * CATUI_SDL_API(SDL_JoystickNameForIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<const char * (*)(int)>("SDL_JoystickNameForIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT const char * CATUI_SDL_API(SDL_GameControllerNameForIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<const char * (*)(int)>("SDL_GameControllerNameForIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT char * CATUI_SDL_API(SDL_GameControllerMappingForDeviceIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<char * (*)(int)>("SDL_GameControllerMappingForDeviceIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT uint16_t CATUI_SDL_API(SDL_JoystickGetDeviceVendor)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<uint16_t (*)(int)>("SDL_JoystickGetDeviceVendor");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT uint16_t CATUI_SDL_API(SDL_JoystickGetDeviceProduct)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<uint16_t (*)(int)>("SDL_JoystickGetDeviceProduct");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT uint16_t CATUI_SDL_API(SDL_JoystickGetDeviceProductVersion)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<uint16_t (*)(int)>("SDL_JoystickGetDeviceProductVersion");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT int CATUI_SDL_API(SDL_JoystickGetDeviceType)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<int (*)(int)>("SDL_JoystickGetDeviceType");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT int CATUI_SDL_API(SDL_JoystickGetDevicePlayerIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<int (*)(int)>("SDL_JoystickGetDevicePlayerIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT int CATUI_SDL_API(SDL_GameControllerTypeForIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<int (*)(int)>("SDL_GameControllerTypeForIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
CATUI_SDL_EXPORT const char * CATUI_SDL_API(SDL_JoystickPathForIndex)(int index) {
    auto *s = catui_sdl_context(2);
    if (!s) return {};
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    auto original = s->api<const char * (*)(int)>("SDL_JoystickPathForIndex");
    if (!original) return {};
    return original(managed ? catui_sdl_index(s, index) : index);
}
static uint32_t *catui_sdl_list(const char *name, int *count) {
    auto *s = catui_sdl_context(3);
    if (!s) { if (count) *count = 0; return nullptr; }
    bool managed = catui_sdl_prepare(s, 3); CatuiSDLCall call;
    if (!managed) return s->api<uint32_t *(*)(int *)>(name)(count);
    int size = s->channel->count.load();
    auto *ids = static_cast<uint32_t *>(s->api<void *(*)(size_t)>("SDL_malloc")((size + 1) * sizeof(uint32_t)));
    if (!ids) { if (count) *count = 0; return nullptr; }
    for (int i = 0; i < size; ++i) ids[i] = s->api<uint32_t (*)(void *)>("SDL_GetJoystickID")(s->pads.joystick(i));
    ids[size] = 0; if (count) *count = size; return ids;
}
CATUI_SDL_EXPORT uint32_t *CATUI_SDL_API(SDL_GetGamepads)(int *count) { return catui_sdl_list("SDL_GetGamepads", count); }
CATUI_SDL_EXPORT uint32_t *CATUI_SDL_API(SDL_GetJoysticks)(int *count) { return catui_sdl_list("SDL_GetJoysticks", count); }

// SDL's VID/PID allowlist only filters gamepad recognition. Filter joystick events as well, before
// SDK/internal and application watches see physical pads.
static bool catui_sdl_event_allowed(CatuiSDLContext *s, int major, void *event, bool translate = false) {
    if (!event) return true;
    uint32_t type = 0, which = 0;
    std::memcpy(&type, event, 4);
    if (!((type >= 0x600 && type <= 0x608) || (type >= 0x650 && type <= 0x65b))) return true;
    size_t offset = major == 2 ? 8 : 16;
    std::memcpy(&which, static_cast<char *>(event) + offset, 4);
    bool added = type == 0x605 || type == 0x653;
    if (!added) {
        // Immutable IDs are published by ready's release store. Never acquire SDL joystick locks
        // from an event-queue filter on another thread.
        if (!s->ready && !catui_sdl_depth) return false;
        return s->pads.owns_instance(which);
    }
    if (s->ready) {
        // Virtual ports do not hotplug during a session. Only already queued initial adds can be
        // revisited by SetEventFilter or app queue reads.
        if (!translate && !catui_sdl_refilter_depth) return false;
        if (major == 3) return s->pads.owns_instance(which);
        for (int port = 0; port < s->channel->count.load(); ++port) {
            if (s->initial_indices[port] != int(which)) continue;
            if (translate) {
                which = uint32_t(port);
                std::memcpy(static_cast<char *>(event) + offset, &which, 4);
            }
            return true;
        }
        return false;
    }
    // Only our synchronous attach can introduce a device. Metadata is queried on that same SDL
    // thread before the attach API returns its new instance ID.
    if (!catui_sdl_depth || !s->attaching) return false;
    CatuiSDLCall bypass;
    uint16_t vendor = 0, product = 0;
    if (major == 3) {
        vendor = s->api<uint16_t (*)(uint32_t)>("SDL_GetJoystickVendorForID")(which);
        product = s->api<uint16_t (*)(uint32_t)>("SDL_GetJoystickProductForID")(which);
    } else {
        vendor = s->api<uint16_t (*)(int)>("SDL_JoystickGetDeviceVendor")(int(which));
        product = s->api<uint16_t (*)(int)>("SDL_JoystickGetDeviceProduct")(int(which));
    }
    bool allowed = vendor == 0x1209 && product >= 0xca00 && product < 0xca00 + s->channel->count.load();
    if (allowed) allowed = major == 2 ? s->api<int (*)(int)>("SDL_JoystickIsVirtual")(int(which)) != 0 : s->api<bool (*)(uint32_t)>("SDL_IsJoystickVirtual")(which);
    if (allowed && major == 2) s->initial_indices[product - 0xca00] = int(which);
    return allowed;
}
static int catui_sdl_filter2(void *data, void *event) {
    auto *s = static_cast<CatuiSDLContext *>(data);
    if (!catui_sdl_event_allowed(s, 2, event)) return 0;
    auto filter = s->filter.load();
    if (!filter || !filter->callback) return 1;
    uint32_t type = 0; std::memcpy(&type, event, 4);
    if (type == 0x605 || type == 0x653) {
        // Filter callbacks see SDL's raw add indices, just like SDL's own watches; their
        // device-opening calls must use those raw indices too.
        CatuiSDLCall raw_callback;
        return reinterpret_cast<int (*)(void *, void *)>(filter->callback)(filter->userdata, event);
    }
    return reinterpret_cast<int (*)(void *, void *)>(filter->callback)(filter->userdata, event);
}
static bool catui_sdl_filter3(void *data, void *event) {
    auto *s = static_cast<CatuiSDLContext *>(data);
    if (!catui_sdl_event_allowed(s, 3, event)) return false;
    auto filter = s->filter.load();
    return !filter || !filter->callback ? true : reinterpret_cast<bool (*)(void *, void *)>(filter->callback)(filter->userdata, event);
}
static void catui_sdl_install_filter(CatuiSDLContext *s, int major) {
    if (s->filter_installed) return;
    void *callback = nullptr, *userdata = nullptr;
    if (major == 2) s->api<int (*)(void **, void **)>("SDL_GetEventFilter")(&callback, &userdata);
    else s->api<bool (*)(void **, void **)>("SDL_GetEventFilter")(&callback, &userdata);
    void *bridge = major == 2 ? reinterpret_cast<void *>(&catui_sdl_filter2) : reinterpret_cast<void *>(&catui_sdl_filter3);
    if (callback && !(callback == bridge && userdata == s))
        s->filter.store(std::make_shared<CatuiSDLFilter>(CatuiSDLFilter{callback, userdata}));
    s->filter_installed = true;
    CatuiSDLRefilter refilter;
    s->api<void (*)(void *, void *)>("SDL_SetEventFilter")(major == 2 ? reinterpret_cast<void *>(&catui_sdl_filter2) : reinterpret_cast<void *>(&catui_sdl_filter3), s);
}
static void catui_sdl_set_filter(int major, void *callback, void *data) {
    auto *s = catui_sdl_context(major);
    if (!s) return;
    if (!s->channel || !s->channel->count.load() || (s->channel->major.load() && s->channel->major.load() != major)) { s->api<void (*)(void *, void *)>("SDL_SetEventFilter")(callback, data); return; }
    std::lock_guard<std::recursive_mutex> lock(s->mutex);
    catui_sdl_install_filter(s, major);
    s->filter.store(std::make_shared<CatuiSDLFilter>(CatuiSDLFilter{callback, data}));
    CatuiSDLRefilter refilter;
    s->api<void (*)(void *, void *)>("SDL_SetEventFilter")(major == 2 ? reinterpret_cast<void *>(&catui_sdl_filter2) : reinterpret_cast<void *>(&catui_sdl_filter3), s);
}
static int catui_sdl_get_filter(int major, void **callback, void **data) {
    auto *s = catui_sdl_context(major);
    if (!s) return 0;
    if (!s->filter_installed) return major == 2 ? s->api<int (*)(void **, void **)>("SDL_GetEventFilter")(callback, data) : s->api<bool (*)(void **, void **)>("SDL_GetEventFilter")(callback, data);
    auto filter = s->filter.load();
    if (callback) *callback = filter ? filter->callback : nullptr;
    if (data) *data = filter ? filter->userdata : nullptr;
    return filter && filter->callback ? 1 : 0;
}
static void catui_sdl_set_filter2(void *callback, void *data) { catui_sdl_set_filter(2, callback, data); }
static void catui_sdl_set_filter3(void *callback, void *data) { catui_sdl_set_filter(3, callback, data); }
static int catui_sdl_get_filter2(void **callback, void **data) { return catui_sdl_get_filter(2, callback, data); }
static bool catui_sdl_get_filter3(void **callback, void **data) { return catui_sdl_get_filter(3, callback, data) != 0; }
static int catui_sdl_poll2(void *event) {
    auto *s = catui_sdl_context(2); if (!s) return 0;
    bool managed = catui_sdl_prepare(s, 2);
    auto poll = s->api<int (*)(void *)>("SDL_PollEvent");
    while (int result = poll(event)) {
        if (!managed || catui_sdl_event_allowed(s, 2, event, true)) return result;
    }
    return 0;
}
static bool catui_sdl_poll3(void *event) {
    auto *s = catui_sdl_context(3); if (!s) return false;
    // PCSX2 waits for add events instead of calling SDL_GetGamepads first. Attach before polling so
    // those initial events actually exist.
    catui_sdl_prepare(s, 3);
    return s->api<bool (*)(void *)>("SDL_PollEvent")(event);
}
static int catui_sdl_peep2(void *events, int count, int action, uint32_t minimum, uint32_t maximum) {
    auto *s = catui_sdl_context(2); if (!s) return -1;
    bool managed = catui_sdl_prepare(s, 2); CatuiSDLCall call;
    int result = s->api<int (*)(void *, int, int, uint32_t, uint32_t)>("SDL_PeepEvents")(events, count, action, minimum, maximum);
    if (managed && events && action != 0)
        for (int i = 0; i < result; ++i) catui_sdl_event_allowed(s, 2, static_cast<char *>(events) + i * 56, true);
    return result;
}

static void catui_sdl_shutdown(int major, uint32_t flags, bool all) {
    auto *s = catui_sdl_context(major); if (!s) return;
    std::lock_guard<std::recursive_mutex> lock(s->mutex);
    CatuiSDLCall call;
    if (all && s->channel && s->channel->major.load() == major && s->ready) {
        // Detach while SDL handles are still valid. In particular, SDL2-compat may retain its
        // underlying SDL3 library across SDL2 shutdown cycles.
        s->ready.store(false);
        s->pads.detach();
        s->channel->attached.store(0);
    }
    if (all) s->api<void (*)()>("SDL_Quit")();
    else s->api<void (*)(uint32_t)>("SDL_QuitSubSystem")(flags);
    if (!s->channel || (s->channel->major.load() && s->channel->major.load() != major)) return;
    auto initialized = s->api<uint32_t (*)(uint32_t)>("SDL_WasInit");
    if (!initialized(0x200)) {
        s->ready.store(false);
        s->pads.abandon();
        s->initial_indices.fill(-1);
        s->channel->attached.store(0);
    }
    if (!initialized(0x4000)) {
        s->filter_installed.store(false);
        s->filter.store(std::shared_ptr<CatuiSDLFilter>{});
    }
}
// Attach as soon as the joystick subsystem starts. Eden only waits for add events and never lists
// the controllers.
static int catui_sdl_init2(uint32_t flags) {
    auto *s = catui_sdl_context(2); if (!s) return -1;
    const int result = s->api<int (*)(uint32_t)>("SDL_Init")(flags);
    return catui_sdl_prepare(s, 2), result;
}
static int catui_sdl_init_subsystem2(uint32_t flags) {
    auto *s = catui_sdl_context(2); if (!s) return -1;
    const int result = s->api<int (*)(uint32_t)>("SDL_InitSubSystem")(flags);
    return catui_sdl_prepare(s, 2), result;
}
static bool catui_sdl_init3(uint32_t flags) {
    auto *s = catui_sdl_context(3); if (!s) return false;
    const bool result = s->api<bool (*)(uint32_t)>("SDL_Init")(flags);
    return catui_sdl_prepare(s, 3), result;
}
static bool catui_sdl_init_subsystem3(uint32_t flags) {
    auto *s = catui_sdl_context(3); if (!s) return false;
    const bool result = s->api<bool (*)(uint32_t)>("SDL_InitSubSystem")(flags);
    return catui_sdl_prepare(s, 3), result;
}
static void catui_sdl_quit2() { catui_sdl_shutdown(2, 0, true); }
static void catui_sdl_quit3() { catui_sdl_shutdown(3, 0, true); }
static void catui_sdl_quit_subsystem2(uint32_t flags) { catui_sdl_shutdown(2, flags, false); }
static void catui_sdl_quit_subsystem3(uint32_t flags) { catui_sdl_shutdown(3, flags, false); }
static void *catui_sdl_replacement(const char *name, int major = 0) {
    if (major == 2 || major == 3) {
        if (!std::strcmp(name, "SDL_Init")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_init2) : reinterpret_cast<void *>(&catui_sdl_init3);
        if (!std::strcmp(name, "SDL_InitSubSystem")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_init_subsystem2) : reinterpret_cast<void *>(&catui_sdl_init_subsystem3);
        if (!std::strcmp(name, "SDL_Quit")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_quit2) : reinterpret_cast<void *>(&catui_sdl_quit3);
        if (!std::strcmp(name, "SDL_QuitSubSystem")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_quit_subsystem2) : reinterpret_cast<void *>(&catui_sdl_quit_subsystem3);
        if (!std::strcmp(name, "SDL_SetEventFilter")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_set_filter2) : reinterpret_cast<void *>(&catui_sdl_set_filter3);
        if (!std::strcmp(name, "SDL_GetEventFilter")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_get_filter2) : reinterpret_cast<void *>(&catui_sdl_get_filter3);
        if (!std::strcmp(name, "SDL_PollEvent")) return major == 2 ? reinterpret_cast<void *>(&catui_sdl_poll2) : reinterpret_cast<void *>(&catui_sdl_poll3);
        if (major == 2 && !std::strcmp(name, "SDL_PeepEvents")) return reinterpret_cast<void *>(&catui_sdl_peep2);
    }
    if (!std::strcmp(name, "SDL_NumJoysticks")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_NumJoysticks));
    if (!std::strcmp(name, "SDL_IsGameController")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_IsGameController));
    if (!std::strcmp(name, "SDL_JoystickOpen")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickOpen));
    if (!std::strcmp(name, "SDL_GameControllerOpen")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GameControllerOpen));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceGUID")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceGUID));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceInstanceID")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceInstanceID));
    if (!std::strcmp(name, "SDL_JoystickNameForIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickNameForIndex));
    if (!std::strcmp(name, "SDL_GameControllerNameForIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GameControllerNameForIndex));
    if (!std::strcmp(name, "SDL_GameControllerMappingForDeviceIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GameControllerMappingForDeviceIndex));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceVendor")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceVendor));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceProduct")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceProduct));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceProductVersion")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceProductVersion));
    if (!std::strcmp(name, "SDL_JoystickGetDeviceType")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDeviceType));
    if (!std::strcmp(name, "SDL_JoystickGetDevicePlayerIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickGetDevicePlayerIndex));
    if (!std::strcmp(name, "SDL_GameControllerTypeForIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GameControllerTypeForIndex));
    if (!std::strcmp(name, "SDL_JoystickPathForIndex")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_JoystickPathForIndex));
    if (!std::strcmp(name, "SDL_GetGamepads")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GetGamepads));
    if (!std::strcmp(name, "SDL_GetJoysticks")) return reinterpret_cast<void *>(&CATUI_SDL_API(SDL_GetJoysticks));
    return nullptr;
}

// SDL asks for its function table here. The real SDL fills it, then we replace a few entries.
#define SDL_DYNAPI_PROC(ret, name, args, call, result) #name,
static const char *catui_sdl2_names[] = {
#include "sdl-dynapi/SDL2_procs.h"
};
static const char *catui_sdl3_names[] = {
#include "sdl-dynapi/SDL3_procs.h"
};
#undef SDL_DYNAPI_PROC
struct CatuiDynapiTable {
    std::vector<void *> original;
    const char **names = nullptr;
    size_t size = 0;
};
static CatuiDynapiTable catui_dynapi_tables[2];
static void *catui_dynapi_lookup(void *data, const char *name) {
    auto &table = *static_cast<CatuiDynapiTable *>(data);
    for (size_t i = 0; i < table.size && i < table.original.size(); ++i)
        if (!std::strcmp(table.names[i], name)) return table.original[i];
    return nullptr;
}
// Replaces the joystick functions in a table filled by SDL (version 1: SDL2, 2: SDL3). The emulator
// keeps using its own SDL, even an unreleased or statically linked one, since the table order is
// part of the ABI and new functions are only added at the end.
void catui_dynapi_adopt(uint32_t version, void **table, size_t count, CatuiSDLContext &context, catui::PadChannel *channel) {
    auto &saved = catui_dynapi_tables[version - 1];
    saved.names = version == 1 ? catui_sdl2_names : catui_sdl3_names;
    saved.size = version == 1 ? sizeof(catui_sdl2_names) / sizeof(char *) : sizeof(catui_sdl3_names) / sizeof(char *);
    saved.original.assign(table, table + count);
    context.module = &saved, context.lookup = catui_dynapi_lookup, context.channel = channel, context.dynapi = true;
    for (size_t i = 0; i < count && i < saved.size; ++i)
        if (void *replacement = catui_sdl_replacement(saved.names[i], int(version) + 1)) __atomic_store_n(&table[i], replacement, __ATOMIC_RELEASE);
}
// Index of a function that exists in every version, used to detect when the table has been filled.
size_t catui_dynapi_index(uint32_t version, const char *name) {
    const char **names = version == 1 ? catui_sdl2_names : catui_sdl3_names;
    const size_t size = version == 1 ? sizeof(catui_sdl2_names) / sizeof(char *) : sizeof(catui_sdl3_names) / sizeof(char *);
    for (size_t i = 0; i < size; ++i)
        if (!std::strcmp(names[i], name)) return i;
    return size;
}

