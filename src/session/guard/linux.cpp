// Library preloaded (LD_PRELOAD) into every program started by Seamless, to keep its windows away
// from the desktop. Windows are created off-screen, bypass the window manager (override-redirect)
// and are redirected with Composite so CATui can capture them. Focus, grabs and pointer queries are
// answered from the shared state (seamless_state), which CATui fills with the player's input.
// Xlib, XCB and dlsym are all hooked, since SDL loads Xlib at runtime. Ported from catui-seamless
// in the Godot version.
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xcomposite.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <xcb/composite.h>
#include <xcb/xcb.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "session/seamless_state.hpp"

using catui::SharedState;
using Lookup = void* (*)(void*, const char*);

static Lookup real_lookup() {
    static auto real = reinterpret_cast<Lookup>(dlvsym(RTLD_NEXT, "dlsym",
#if defined(__aarch64__)
                                                       "GLIBC_2.17"
#else
                                                       "GLIBC_2.2.5"
#endif
                                                       ));
    return real;
}
static void* lookup(void* handle, const char* name) {
    auto real = real_lookup();
    return real ? real(handle, name) : nullptr;
}
template <class T>
static T original(const char* name) { return reinterpret_cast<T>(lookup(RTLD_NEXT, name)); }
// RTLD_NEXT doesn't find libraries loaded with dlopen, as SDL does with these
template <class T>
static T original(const char* name, const char* library) {
    if (auto real = original<T>(name)) return real;
    void* const loaded = dlopen(library, RTLD_LAZY);
    return loaded ? reinterpret_cast<T>(lookup(loaded, name)) : nullptr;
}

// Shared memory inherited from CATui. Proton's launcher closes inherited descriptors, so we also
// look for it through CATui's own.
static SharedState* state() {
    static SharedState* value = []() -> SharedState* {
        int fd = catui::kStateFd;
        const char* path = getenv("CATUI_SEAMLESS_STATE_PATH");
        if (path && *path) fd = open(path, O_RDWR | O_CLOEXEC);
        struct stat info{};
        if (fd < 0 || fstat(fd, &info) != 0 || info.st_size < off_t(sizeof(SharedState))) {
            if (path && *path && fd >= 0) close(fd);
            return nullptr;
        }
        auto* p = static_cast<SharedState*>(mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
        if (path && *path) close(fd);
        if (p == MAP_FAILED) return nullptr;
        if (p->magic == catui::kStateMagic) return p;
        munmap(p, sizeof(SharedState));
        return nullptr;
    }();
    return value;
}

// Virtual controllers inside the emulator's SDL (sdl_pads.hpp).
#define CATUI_SDL_API(name) catui_##name
#define CATUI_SDL_EXPORT static
#include "session/guard/sdl_pads.hpp"
static CatuiSDLContext sdl_contexts[2];
static catui::PadChannel* pad_channel() {
    auto* s = state();
    return s && s->pads.count.load() ? &s->pads : nullptr;
}
static void sdl_bind(void* module) {
    const int major = lookup(module, "SDL_NumJoysticks") ? 2 : (lookup(module, "SDL_GetJoysticks") ? 3 : 0);
    if (!major || sdl_contexts[major - 2].dynapi) return;
    auto& context = sdl_contexts[major - 2];
    context.module = module, context.lookup = lookup, context.channel = pad_channel();
}
static CatuiSDLContext* catui_sdl_context(int major) {
    auto& context = sdl_contexts[major - 2];
    if (!context.module) {
        void* symbol = lookup(RTLD_NEXT, major == 2 ? "SDL_NumJoysticks" : "SDL_GetJoysticks");
        Dl_info info{};
        if (!symbol || !dladdr(symbol, &info)) return nullptr;
        context.module = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD), context.lookup = lookup, context.channel = pad_channel();
    }
    return context.module ? &context : nullptr;
}
extern "C" int32_t SDL_DYNAPI_entry(uint32_t version, void* table, uint32_t bytes);
// An old SDL2 (like the one of Outlast) also finds this function in place of its own, without having
// asked for it, and would wait forever for its table. Gives it what its own returns.
static int32_t own_dynapi(void* caller, uint32_t version, void* table, uint32_t bytes) {
    Dl_info info{};
    void* module = dladdr(caller, &info) ? dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD) : nullptr;
    const auto own = module ? reinterpret_cast<decltype(&SDL_DYNAPI_entry)>(lookup(module, "SDL_DYNAPI_entry")) : nullptr;
    return own && own != &SDL_DYNAPI_entry ? own(version, table, bytes) : -1;
}
// SDL_DYNAMIC_API points to this library, so SDL calls this first. We return an error to make SDL
// fill the table with its own functions (it logs "Using the default SDL"). A thread waits for that
// and then replaces the joystick functions, long before the emulator uses them.
extern "C" int32_t SDL_DYNAPI_entry(uint32_t version, void* table, uint32_t bytes) {
    auto* channel = pad_channel();
    if (!channel) return own_dynapi(__builtin_return_address(0), version, table, bytes);
    if ((version != 1 && version != 2) || channel->major.load() != int(version) + 1 || !table || bytes % sizeof(void*)) return -1;
    auto** slots = static_cast<void**>(table);
    const size_t count = bytes / sizeof(void*), watched = catui_dynapi_index(version, version == 1 ? "SDL_NumJoysticks" : "SDL_GetJoysticks");
    if (watched >= count) return fprintf(stderr, "[catui guard] controllers: an SDL too old for them\n"), -1;
    void* before = __atomic_load_n(&slots[watched], __ATOMIC_ACQUIRE);
    std::thread([=] {
        // SDL fills the table right after we return, so this ends almost immediately.
        for (int i = 0; i < 2000000; ++i) {
            if (__atomic_load_n(&slots[watched], __ATOMIC_ACQUIRE) != before) return catui_dynapi_adopt(version, slots, count, sdl_contexts[version - 1], channel);
            if (i > 1000) usleep(50);
        }
        fprintf(stderr, "[catui guard] controllers: the SDL of the emulator never filled its table\n");
    }).detach();
    return -1;
}

// Some games read evdev or joydev directly. While the dock is open the process is stopped and
// events pile up, so drop everything from before it was resumed.
extern "C" int ioctl(int fd, unsigned long request, ...) noexcept {
    va_list args;
    va_start(args, request);
    void* argument = va_arg(args, void*);
    va_end(args);
    int result = original<int (*)(int, unsigned long, ...)>("ioctl")(fd, request, argument);
    if (result < 0 || _IOC_TYPE(request) != 'E' || _IOC_NR(request) != 0x18 || !argument) return result;
    auto* s = state();
    if (!s || s->input_active) return result;
    struct stat info{};
    if (fstat(fd, &info) != 0 || !S_ISCHR(info.st_mode) || major(info.st_rdev) != 13 || minor(info.st_rdev) < 64) return result;
    auto* bits = static_cast<unsigned char*>(argument);
    const size_t bytes = _IOC_SIZE(request);
    for (unsigned code = BTN_JOYSTICK; code <= BTN_THUMBR && code / 8 < bytes; ++code) bits[code / 8] &= uint8_t(~(1u << (code % 8)));
    return result;
}

extern "C" ssize_t read(int fd, void* buffer, size_t count) {
    ssize_t length = original<ssize_t (*)(int, void*, size_t)>("read")(fd, buffer, count);
    auto* s = state();
    if (length <= 0 || !s) return length;
    struct stat info{};
    if (fstat(fd, &info) != 0 || !S_ISCHR(info.st_mode) || major(info.st_rdev) != 13) return length;
    const unsigned device = minor(info.st_rdev);
    if (device < 32 && length % sizeof(js_event) == 0) {
        auto* events = static_cast<js_event*>(buffer);
        size_t used = 0, total = size_t(length) / sizeof(js_event);
        for (size_t i = 0; i < total; ++i) {
            js_event event = events[i];
            const bool press = (event.type & ~JS_EVENT_INIT) == JS_EVENT_BUTTON && event.value != 0;
            if (press && !s->input_active) {
                if (event.type & JS_EVENT_INIT) event.value = 0, events[used++] = event;
                continue;
            }
            events[used++] = event;
        }
        if (!used) return errno = EAGAIN, -1;
        return ssize_t(used * sizeof(js_event));
    }
    if (device >= 64 && length % sizeof(input_event) == 0) {
        unsigned long keys[(KEY_MAX + 8 * sizeof(unsigned long)) / (8 * sizeof(unsigned long))]{};
        constexpr size_t bits = 8 * sizeof(unsigned long);
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || !(keys[BTN_GAMEPAD / bits] & (1UL << (BTN_GAMEPAD % bits)))) return length;
        auto* events = static_cast<input_event*>(buffer);
        size_t used = 0, total = size_t(length) / sizeof(input_event);
        for (size_t i = 0; i < total; ++i) {
            const input_event event = events[i];
            const uint64_t stamp = uint64_t(event.time.tv_sec) * 1000 + event.time.tv_usec / 1000;
            const uint64_t cutoff = event.time.tv_sec > 1000000000 ? s->input_enabled_realtime_ms : s->input_enabled_monotonic_ms;
            const bool press = event.type == EV_KEY && event.code >= BTN_JOYSTICK && event.code <= BTN_THUMBR && event.value != 0;
            if (press && (!s->input_active || stamp < cutoff)) continue;
            events[used++] = event;
        }
        if (!used) return errno = EAGAIN, -1;
        return ssize_t(used * sizeof(input_event));
    }
    return length;
}

// Wine turns core events into window messages, but not into Raw Input, which is used for camera
// control. CATui sends private messages that we convert to XI2 raw events here. Raw events from the
// desktop are dropped.
struct WineRaw {
    Display* display = nullptr;
    Atom message = None;
    int opcode = 0, pointer = 0, source = 0;
};
struct RawPayload {
    XIRawEvent event;
    unsigned char mask;
    double values[2];
};
static thread_local WineRaw wine_raw;
static constexpr unsigned kRawCookie = 0x43545241;
static bool wine_input() { return state() && getenv("CATUI_SEAMLESS_WINE_INPUT"); }

static std::atomic_ulong invisible_cursors[64];
static void remember_invisible(Cursor cursor) {
    for (auto& entry : invisible_cursors) {
        unsigned long empty = 0;
        if (entry.load() == cursor || entry.compare_exchange_strong(empty, cursor)) return;
    }
}
extern "C" Cursor XcursorImageLoadCursor(Display* d, const XcursorImage* image) {
    static const auto real = original<Cursor (*)(Display*, const XcursorImage*)>("XcursorImageLoadCursor", "libXcursor.so.1");
    if (!real) return None;
    Cursor cursor = real(d, image);
    if (wine_input() && image && image->width > 0 && image->height > 0) {
        bool invisible = true;
        for (unsigned i = 0; i < image->width * image->height && invisible; ++i) invisible = !(image->pixels[i] >> 24);
        if (invisible) remember_invisible(cursor);
    }
    return cursor;
}
extern "C" Cursor XCreatePixmapCursor(Display* d, Pixmap source, Pixmap mask, XColor* fg, XColor* bg, unsigned x, unsigned y) {
    Cursor cursor = original<Cursor (*)(Display*, Pixmap, Pixmap, XColor*, XColor*, unsigned, unsigned)>("XCreatePixmapCursor")(d, source, mask, fg, bg, x, y);
    if (!wine_input() || !mask) return cursor;
    Window root;
    int px, py;
    unsigned width, height, border, depth;
    if (!XGetGeometry(d, mask, &root, &px, &py, &width, &height, &border, &depth) || width > 64 || height > 64) return cursor;
    if (XImage* image = XGetImage(d, mask, 0, 0, width, height, 1, ZPixmap)) {
        bool invisible = true;
        for (unsigned row = 0; row < height && invisible; ++row)
            for (unsigned column = 0; column < width && invisible; ++column) invisible = !XGetPixel(image, int(column), int(row));
        XDestroyImage(image);
        if (invisible) remember_invisible(cursor);
    }
    return cursor;
}
extern "C" int XDefineCursor(Display* d, Window window, Cursor cursor) {
    if (wine_input()) {
        bool invisible = false;
        for (auto& entry : invisible_cursors) invisible = invisible || (cursor && entry.load() == cursor);
        state()->cursor_hidden = invisible;
        if (window == DefaultRootWindow(d)) return 1;
    }
    return original<int (*)(Display*, Window, Cursor)>("XDefineCursor")(d, window, cursor);
}
extern "C" int XFreeCursor(Display* d, Cursor cursor) {
    for (auto& entry : invisible_cursors) {
        unsigned long value = cursor;
        entry.compare_exchange_strong(value, 0);
    }
    return original<int (*)(Display*, Cursor)>("XFreeCursor")(d, cursor);
}
extern "C" void XFixesHideCursor(Display* d, Window window) {
    if (state()) state()->cursor_hidden = 1;
    if (state() && window == DefaultRootWindow(d)) return;
    static const auto real = original<void (*)(Display*, Window)>("XFixesHideCursor", "libXfixes.so.3");
    if (real) real(d, window);
}
extern "C" void XFixesShowCursor(Display* d, Window window) {
    if (state()) state()->cursor_hidden = 0;
    if (state() && window == DefaultRootWindow(d)) return;
    static const auto real = original<void (*)(Display*, Window)>("XFixesShowCursor", "libXfixes.so.3");
    if (real) real(d, window);
}

static void raw_begin(Display* d) {
    if (wine_raw.display == d) return;
    wine_raw.display = d;
    wine_raw.message = XInternAtom(d, "_CATUI_SEAMLESS_RAW_MOUSE", False);
    int event, error;
    XQueryExtension(d, "XInputExtension", &wine_raw.opcode, &event, &error);
    int count = 0;
    XIDeviceInfo* devices = XIQueryDevice(d, XIAllDevices, &count);
    for (int i = 0; devices && i < count; ++i)
        if (devices[i].use == XIMasterPointer) {
            wine_raw.pointer = devices[i].deviceid;
            break;
        }
    for (int i = 0; devices && i < count; ++i)
        if (devices[i].use == XISlavePointer && devices[i].attachment == wine_raw.pointer) {
            wine_raw.source = devices[i].deviceid;
            break;
        }
    if (devices) XIFreeDeviceInfo(devices);
}
static bool private_raw(const XEvent* e) {
    return e->type == ClientMessage && e->xclient.message_type == wine_raw.message && e->xclient.format == 32 &&
           (e->xclient.window == Window(state()->source_window) || e->xclient.window == Window(state()->raw_input_window));
}
extern "C" int XISelectEvents(Display* d, Window window, XIEventMask* masks, int count) {
    if (wine_input())
        for (int i = 0; i < count; ++i)
            if (masks[i].mask_len > XI_RawButtonPress / 8 && XIMaskIsSet(masks[i].mask, XI_RawButtonPress)) {
                // Proton uses a separate thread and connection for Raw Input, so we need a window
                // there to receive our messages.
                static thread_local Window receiver = None;
                if (!receiver)
                    receiver = original<Window (*)(Display*, Window, int, int, unsigned, unsigned, unsigned, int, unsigned, Visual*, unsigned long,
                                                   XSetWindowAttributes*)>("XCreateWindow")(d, DefaultRootWindow(d), -16000, -16000, 1, 1, 0, 0,
                                                                                             InputOnly, CopyFromParent, 0, nullptr);
                state()->raw_input_window = receiver;
                XFlush(d);
                break;
            }
    return original<int (*)(Display*, Window, XIEventMask*, int)>("XISelectEvents")(d, window, masks, count);
}
static bool desktop_raw(const XEvent* e) {
    return e->type == GenericEvent && e->xcookie.extension == wine_raw.opcode &&
           (e->xcookie.evtype == XI_RawMotion || e->xcookie.evtype == XI_RawButtonPress || e->xcookie.evtype == XI_RawButtonRelease);
}
// Wine may hold an event while fetching another, so each cookie owns its data until XFreeEventData.
static XEvent raw_event(Display* d, const XEvent& message, bool allocate = true) {
    RawPayload temporary{};
    auto* payload = allocate ? static_cast<RawPayload*>(calloc(1, sizeof(RawPayload))) : &temporary;
    if (!payload) return {};
    XIRawEvent& raw = payload->event;
    raw = {};
    raw.type = GenericEvent, raw.serial = message.xany.serial, raw.send_event = True, raw.display = d;
    raw.extension = wine_raw.opcode, raw.evtype = int(message.xclient.data.l[0]), raw.time = Time(message.xclient.data.l[4]);
    raw.deviceid = wine_raw.pointer, raw.sourceid = wine_raw.source, raw.detail = int(message.xclient.data.l[3]);
    payload->mask = 3;
    payload->values[0] = int32_t(message.xclient.data.l[1]);
    payload->values[1] = int32_t(message.xclient.data.l[2]);
    raw.valuators.mask_len = raw.evtype == XI_RawMotion ? 1 : 0;
    raw.valuators.mask = &payload->mask, raw.valuators.values = payload->values, raw.raw_values = payload->values;
    XEvent out{};
    out.xcookie.type = GenericEvent, out.xcookie.serial = raw.serial, out.xcookie.send_event = True, out.xcookie.display = d;
    out.xcookie.extension = raw.extension, out.xcookie.evtype = raw.evtype, out.xcookie.cookie = kRawCookie;
    out.xcookie.data = allocate ? &raw : nullptr;
    return out;
}
using Predicate = Bool (*)(Display*, XEvent*, XPointer);
struct RawFilter {
    Predicate predicate;
    XPointer argument;
};
static Bool raw_filter(Display* d, XEvent* e, XPointer argument) {
    auto* filter = reinterpret_cast<RawFilter*>(argument);
    if (desktop_raw(e)) return True;
    if (private_raw(e)) {
        if (!state()->input_active && e->xclient.data.l[0] != XI_RawButtonRelease) return True;
        XEvent converted = raw_event(d, *e, false);
        return filter->predicate(d, &converted, filter->argument);
    }
    return filter->predicate(d, e, filter->argument);
}
extern "C" Bool XCheckIfEvent(Display* d, XEvent* e, Predicate predicate, XPointer argument) {
    auto real = original<Bool (*)(Display*, XEvent*, Predicate, XPointer)>("XCheckIfEvent");
    if (!wine_input()) return real(d, e, predicate, argument);
    raw_begin(d);
    RawFilter filter{predicate, argument};
    while (real(d, e, raw_filter, reinterpret_cast<XPointer>(&filter))) {
        if (desktop_raw(e)) {
            if (original<Bool (*)(Display*, XGenericEventCookie*)>("XGetEventData")(d, &e->xcookie))
                original<void (*)(Display*, XGenericEventCookie*)>("XFreeEventData")(d, &e->xcookie);
            continue;
        }
        if (private_raw(e)) {
            if (!state()->input_active && e->xclient.data.l[0] != XI_RawButtonRelease) continue;
            *e = raw_event(d, *e);
        }
        // Wine drops motion events older than its last warp. Ours have no serial, so make them look
        // current.
        if (e->type == MotionNotify && e->xmotion.send_event && e->xmotion.window == Window(state()->source_window)) e->xmotion.serial = NextRequest(d);
        return True;
    }
    return False;
}
extern "C" Bool XGetEventData(Display* d, XGenericEventCookie* cookie) {
    if (wine_input() && cookie->cookie == kRawCookie && cookie->data) return True;
    return original<Bool (*)(Display*, XGenericEventCookie*)>("XGetEventData")(d, cookie);
}
extern "C" void XFreeEventData(Display* d, XGenericEventCookie* cookie) {
    if (wine_input() && cookie->cookie == kRawCookie && cookie->data) return free(cookie->data), void(cookie->data = nullptr);
    original<void (*)(Display*, XGenericEventCookie*)>("XFreeEventData")(d, cookie);
}

using ChangeProperty = int (*)(Display*, Window, Atom, Atom, int, int, const unsigned char*, int);
using ChangeAttributes = int (*)(Display*, Window, unsigned long, XSetWindowAttributes*);
using CreateWindow = Window (*)(Display*, Window, int, int, unsigned, unsigned, unsigned, int, unsigned, Visual*, unsigned long, XSetWindowAttributes*);

// One off-screen 1x1 window per connection, used as the parent of all game windows. XWayland only
// creates surfaces for children of the root window, and some compositors (Hyprland) move those on
// screen. Children of this window have no surface, but Composite can still capture them. It's per
// connection so that closing one only destroys its own windows.
static std::mutex g_boxes_lock;
static std::map<Display*, Window> g_boxes;
static std::set<Window> g_box_windows;
static bool is_box(Window w) {
    const std::lock_guard<std::mutex> hold(g_boxes_lock);
    return g_box_windows.count(w) != 0;
}
static Window box(Display* d) {
    {
        const std::lock_guard<std::mutex> hold(g_boxes_lock);
        if (const auto it = g_boxes.find(d); it != g_boxes.end()) return it->second;
    }
    XSetWindowAttributes a{};
    a.override_redirect = True;
    const Window w = original<CreateWindow>("XCreateWindow")(d, DefaultRootWindow(d), -16000, -16000, 1, 1, 0, CopyFromParent, InputOutput, CopyFromParent,
                                                             CWOverrideRedirect, &a);
    if (const char* token = getenv("CATUI_SEAMLESS_TOKEN"))
        original<ChangeProperty>("XChangeProperty")(d, w, XInternAtom(d, "_CATUI_SEAMLESS_SESSION", False), XA_STRING, 8, PropModeReplace,
                                                    reinterpret_cast<const unsigned char*>(token), int(strlen(token)));
    original<ChangeProperty>("XChangeProperty")(d, w, XInternAtom(d, "_CATUI_SEAMLESS_BOX", False), XA_STRING, 8, PropModeReplace,
                                                reinterpret_cast<const unsigned char*>("1"), 1);
    const unsigned long pid = static_cast<unsigned long>(getpid());
    original<ChangeProperty>("XChangeProperty")(d, w, XInternAtom(d, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace,
                                                reinterpret_cast<const unsigned char*>(&pid), 1);
    // Hyprland gives focus to mapped windows without a type, even override-redirect ones, which
    // took keyboard and gamepad input away from CATui. Utility windows that don't accept input are
    // ignored.
    const Atom utility = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    original<ChangeProperty>("XChangeProperty")(d, w, XInternAtom(d, "_NET_WM_WINDOW_TYPE", False), XA_ATOM, 32, PropModeReplace,
                                                reinterpret_cast<const unsigned char*>(&utility), 1);
    XWMHints hints{};
    hints.flags = InputHint, hints.input = False;
    XSetWMHints(d, w, &hints);
    original<int (*)(Display*, Window)>("XMapWindow")(d, w);
    const std::lock_guard<std::mutex> hold(g_boxes_lock);
    g_boxes[d] = w, g_box_windows.insert(w);
    return w;
}
static Window parent_of(Display* d, Window w) {
    Window root, parent = None, *children = nullptr;
    unsigned n = 0;
    if (!XQueryTree(d, w, &root, &parent, &children, &n)) return None;
    if (children) XFree(children);
    return parent;
}
// Child of the root window or of our off-screen parent.
static bool top_level(Display* d, Window w) {
    if (!state() || is_box(w)) return false;
    const Window parent = parent_of(d, w);
    return parent && (parent == DefaultRootWindow(d) || is_box(parent));
}
// Where a window is placed: the origin of its parent, or off-screen if it's still a child of the
// root.
static void keep(Display* d, Window w, int& x, int& y) { x = y = is_box(parent_of(d, w)) ? 0 : -16000; }

// Override-redirect alone doesn't stop the focus shortcuts of some compositors (Hyprland). Utility
// windows can't be focused.
static void add_utility(Display* d, Window w) {
    const Atom property = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False), utility = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    Atom actual;
    int format;
    unsigned long count, left;
    unsigned char* data = nullptr;
    std::vector<Atom> types;
    if (XGetWindowProperty(d, w, property, 0, 64, False, XA_ATOM, &actual, &format, &count, &left, &data) == Success && data && format == 32)
        types.assign(reinterpret_cast<Atom*>(data), reinterpret_cast<Atom*>(data) + count);
    if (data) XFree(data);
    if (std::find(types.begin(), types.end(), utility) != types.end()) return;
    types.push_back(utility);
    original<ChangeProperty>("XChangeProperty")(d, w, property, XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(types.data()), int(types.size()));
}
// Fullscreen and maximized are requests to the window manager, which would resize the window. Wine
// relies on this. Drop those states so the window doesn't cover CATui, and set the size ourselves.
static void wants_screen(Display* d, Window w, const Atom* states, long count) {
    const Atom full = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False), tall = XInternAtom(d, "_NET_WM_STATE_MAXIMIZED_VERT", False),
               wide = XInternAtom(d, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    bool is_full = false, is_tall = false, is_wide = false;
    for (long i = 0; i < count; ++i) is_full |= states[i] == full, is_tall |= states[i] == tall, is_wide |= states[i] == wide;
    if (!is_full && !(is_tall && is_wide)) return;
    const int screen = DefaultScreen(d);
    XResizeWindow(d, w, unsigned(DisplayWidth(d, screen)), unsigned(DisplayHeight(d, screen)));
}
static void skip_taskbar(Display* d, Window w) {
    Atom hidden[] = {XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False), XInternAtom(d, "_NET_WM_STATE_SKIP_PAGER", False)};
    original<ChangeProperty>("XChangeProperty")(d, w, XInternAtom(d, "_NET_WM_STATE", False), XA_ATOM, 32, PropModeReplace, reinterpret_cast<unsigned char*>(hidden), 2);
}

extern "C" Window XCreateWindow(Display* d, Window parent, int x, int y, unsigned width, unsigned height, unsigned border, int depth,
                                unsigned window_class, Visual* visual, unsigned long mask, XSetWindowAttributes* attributes) {
    XSetWindowAttributes safe = attributes ? *attributes : XSetWindowAttributes{};
    if (state() && parent == DefaultRootWindow(d) && window_class != InputOnly) safe.override_redirect = True, mask |= CWOverrideRedirect, parent = box(d), x = y = 0;
    return original<CreateWindow>("XCreateWindow")(d, parent, x, y, width, height, border, depth, window_class, visual, mask, &safe);
}
extern "C" Window XCreateSimpleWindow(Display* d, Window parent, int x, int y, unsigned width, unsigned height, unsigned border, unsigned long border_pixel,
                                      unsigned long background) {
    if (!state() || parent != DefaultRootWindow(d))
        return original<Window (*)(Display*, Window, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long)>("XCreateSimpleWindow")(
            d, parent, x, y, width, height, border, border_pixel, background);
    XSetWindowAttributes a{};
    a.override_redirect = True, a.background_pixel = background, a.border_pixel = border_pixel;
    return original<CreateWindow>("XCreateWindow")(d, box(d), 0, 0, width, height, border, CopyFromParent, InputOutput, CopyFromParent,
                                                   CWOverrideRedirect | CWBackPixel | CWBorderPixel, &a);
}
extern "C" int XChangeProperty(Display* d, Window w, Atom property, Atom type, int format, int mode, const unsigned char* data, int count) {
    auto real = original<ChangeProperty>("XChangeProperty");
    if (state() && type == XA_ATOM && format == 32 && top_level(d, w)) {
        if (property == XInternAtom(d, "_NET_WM_WINDOW_TYPE", False)) {
            std::vector<Atom> types;
            if (data && count > 0) types.assign(reinterpret_cast<const Atom*>(data), reinterpret_cast<const Atom*>(data) + count);
            const Atom utility = XInternAtom(d, "_NET_WM_WINDOW_TYPE_UTILITY", False);
            if (std::find(types.begin(), types.end(), utility) == types.end()) types.push_back(utility);
            return real(d, w, property, type, format, mode, reinterpret_cast<const unsigned char*>(types.data()), int(types.size()));
        }
        // Fullscreen would bring even an off-screen window on top of CATui.
        if (property == XInternAtom(d, "_NET_WM_STATE", False)) {
            if (data && count > 0) wants_screen(d, w, reinterpret_cast<const Atom*>(data), count);
            Atom hidden[] = {XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False), XInternAtom(d, "_NET_WM_STATE_SKIP_PAGER", False)};
            return real(d, w, property, type, 32, PropModeReplace, reinterpret_cast<unsigned char*>(hidden), 2);
        }
    }
    return real(d, w, property, type, format, mode, data, count);
}
static void prepare(Display* d, Window w) {
    if (!top_level(d, w)) return;
    add_utility(d, w);
    const char* token = getenv("CATUI_SEAMLESS_TOKEN");
    if (!token) return;
    const Atom marker = XInternAtom(d, "_CATUI_SEAMLESS_SESSION", False);
    Atom actual;
    int format;
    unsigned long n, left;
    unsigned char* data = nullptr;
    const bool tagged = XGetWindowProperty(d, w, marker, 0, 64, False, XA_STRING, &actual, &format, &n, &left, &data) == Success && n != 0;
    if (data) XFree(data);
    XSetWindowAttributes attributes{};
    attributes.override_redirect = True;
    original<ChangeAttributes>("XChangeWindowAttributes")(d, w, CWOverrideRedirect, &attributes);
    int x, y;
    keep(d, w, x, y);
    original<int (*)(Display*, Window, int, int)>("XMoveWindow")(d, w, x, y);
    if (!tagged) {
        // Works alongside the redirect the compositor has on the root window.
        XCompositeRedirectWindow(d, w, CompositeRedirectAutomatic);
        original<ChangeProperty>("XChangeProperty")(d, w, marker, XA_STRING, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(token), int(strlen(token)));
    }
    skip_taskbar(d, w);
}
extern "C" int XMapWindow(Display* d, Window w) { return prepare(d, w), original<int (*)(Display*, Window)>("XMapWindow")(d, w); }
extern "C" int XMapRaised(Display* d, Window w) { return prepare(d, w), original<int (*)(Display*, Window)>("XMapWindow")(d, w); }
extern "C" int XChangeWindowAttributes(Display* d, Window w, unsigned long mask, XSetWindowAttributes* attributes) {
    if (!attributes) return original<ChangeAttributes>("XChangeWindowAttributes")(d, w, mask, attributes);
    XSetWindowAttributes safe = *attributes;
    if (top_level(d, w)) safe.override_redirect = True, mask |= CWOverrideRedirect;
    return original<ChangeAttributes>("XChangeWindowAttributes")(d, w, mask, &safe);
}
extern "C" int XReparentWindow(Display* d, Window w, Window parent, int x, int y) {
    const bool to_root = state() && parent == DefaultRootWindow(d);
    if (to_root) {
        XSetWindowAttributes attributes{};
        attributes.override_redirect = True;
        original<ChangeAttributes>("XChangeWindowAttributes")(d, w, CWOverrideRedirect, &attributes);
        parent = box(d), x = y = 0;
    }
    const int result = original<int (*)(Display*, Window, Window, int, int)>("XReparentWindow")(d, w, parent, x, y);
    if (to_root) prepare(d, w);
    return result;
}
extern "C" int XMoveWindow(Display* d, Window w, int x, int y) {
    if (top_level(d, w)) keep(d, w, x, y);
    return original<int (*)(Display*, Window, int, int)>("XMoveWindow")(d, w, x, y);
}
extern "C" int XMoveResizeWindow(Display* d, Window w, int x, int y, unsigned width, unsigned height) {
    if (top_level(d, w)) keep(d, w, x, y);
    return original<int (*)(Display*, Window, int, int, unsigned, unsigned)>("XMoveResizeWindow")(d, w, x, y, width, height);
}
extern "C" int XConfigureWindow(Display* d, Window w, unsigned mask, XWindowChanges* changes) {
    XWindowChanges safe = *changes;
    if (top_level(d, w)) keep(d, w, safe.x, safe.y), mask |= CWX | CWY, mask &= ~unsigned(CWStackMode);
    return original<int (*)(Display*, Window, unsigned, XWindowChanges*)>("XConfigureWindow")(d, w, mask, &safe);
}
// Wine uses this for managed windows. It sends the request itself, without calling
// XConfigureWindow.
extern "C" int XReconfigureWMWindow(Display* d, Window w, int screen, unsigned mask, XWindowChanges* changes) {
    if (!changes || !top_level(d, w)) return original<int (*)(Display*, Window, int, unsigned, XWindowChanges*)>("XReconfigureWMWindow")(d, w, screen, mask, changes);
    XWindowChanges safe = *changes;
    keep(d, w, safe.x, safe.y), mask |= CWX | CWY, mask &= ~unsigned(CWStackMode | CWSibling);
    return original<int (*)(Display*, Window, unsigned, XWindowChanges*)>("XConfigureWindow")(d, w, mask, &safe);
}

// Focus, grabs and pointer queries are answered from the shared state.
extern "C" int XSetInputFocus(Display* d, Window w, int revert, Time time) {
    return state() ? 1 : original<int (*)(Display*, Window, int, Time)>("XSetInputFocus")(d, w, revert, time);
}
extern "C" Status XSendEvent(Display* d, Window w, Bool propagate, long mask, XEvent* e) {
    if (state() && e && e->type == ClientMessage &&
        (e->xclient.message_type == XInternAtom(d, "_NET_ACTIVE_WINDOW", False) || e->xclient.message_type == XInternAtom(d, "_NET_WM_STATE", False))) {
        // Mapped windows change their state with a client message: action (1 = add) and up to two
        // states.
        if (e->xclient.message_type == XInternAtom(d, "_NET_WM_STATE", False) && e->xclient.data.l[0] == 1 &&
            top_level(d, e->xclient.window)) {
            const Atom asked[] = {Atom(e->xclient.data.l[1]), Atom(e->xclient.data.l[2])};
            wants_screen(d, e->xclient.window, asked, 2);
        }
        return 1;
    }
    return original<Status (*)(Display*, Window, Bool, long, XEvent*)>("XSendEvent")(d, w, propagate, mask, e);
}
extern "C" int XGetInputFocus(Display* d, Window* w, int* revert) {
    if (auto* s = state(); s && s->source_window) return *w = s->input_active ? Window(s->source_window) : None, *revert = RevertToNone, 1;
    return original<int (*)(Display*, Window*, int*)>("XGetInputFocus")(d, w, revert);
}
extern "C" int XGrabKeyboard(Display* d, Window w, Bool owner, int pointer_mode, int keyboard_mode, Time time) {
    return state() ? GrabSuccess : original<int (*)(Display*, Window, Bool, int, int, Time)>("XGrabKeyboard")(d, w, owner, pointer_mode, keyboard_mode, time);
}
extern "C" int XGrabPointer(Display* d, Window w, Bool owner, unsigned mask, int pointer_mode, int keyboard_mode, Window confine, Cursor cursor, Time time) {
    if (auto* s = state()) {
        if (confine != None) s->pointer_grabbed = 1;
        return GrabSuccess;
    }
    return original<int (*)(Display*, Window, Bool, unsigned, int, int, Window, Cursor, Time)>("XGrabPointer")(d, w, owner, mask, pointer_mode, keyboard_mode, confine, cursor, time);
}
extern "C" int XUngrabPointer(Display* d, Time time) {
    if (auto* s = state()) return s->pointer_grabbed = 0, 1;
    return original<int (*)(Display*, Time)>("XUngrabPointer")(d, time);
}
extern "C" int XIGrabDevice(Display* d, int device, Window window, Time time, Cursor cursor, int mode, int paired_mode, Bool owner, XIEventMask* mask) {
    if (auto* s = state()) {
        raw_begin(d);
        if (device == wine_raw.pointer) s->pointer_grabbed = 1;
        return GrabSuccess;
    }
    return original<int (*)(Display*, int, Window, Time, Cursor, int, int, Bool, XIEventMask*)>("XIGrabDevice")(d, device, window, time, cursor, mode, paired_mode, owner, mask);
}
extern "C" int XIUngrabDevice(Display* d, int device, Time time) {
    if (auto* s = state()) {
        if (device == wine_raw.pointer) s->pointer_grabbed = 0;
        return Success;
    }
    return original<int (*)(Display*, int, Time)>("XIUngrabDevice")(d, device, time);
}
extern "C" int XWarpPointer(Display* d, Window src, Window dst, int sx, int sy, unsigned sw, unsigned sh, int dx, int dy) {
    if (auto* s = state()) {
        if (s->input_active) s->mouse_x = dx, s->mouse_y = dy;
        return 1;
    }
    return original<int (*)(Display*, Window, Window, int, int, unsigned, unsigned, int, int)>("XWarpPointer")(d, src, dst, sx, sy, sw, sh, dx, dy);
}
extern "C" int XIWarpPointer(Display* d, int device, Window src, Window dst, double sx, double sy, unsigned sw, unsigned sh, double dx, double dy) {
    if (auto* s = state()) {
        if (s->input_active) s->mouse_x = int(dx), s->mouse_y = int(dy);
        return Success;
    }
    return original<int (*)(Display*, int, Window, Window, double, double, unsigned, unsigned, double, double)>("XIWarpPointer")(d, device, src, dst, sx, sy, sw, sh, dx, dy);
}
extern "C" int XQueryKeymap(Display* d, char keys[32]) {
    if (auto* s = state()) return memcpy(keys, s->keys, 32), 1;
    return original<int (*)(Display*, char*)>("XQueryKeymap")(d, keys);
}
extern "C" Bool XQueryPointer(Display* d, Window w, Window* root, Window* child, int* rx, int* ry, int* wx, int* wy, unsigned* mask) {
    if (auto* s = state()) {
        *root = DefaultRootWindow(d), *child = None;
        *rx = *wx = s->mouse_x, *ry = *wy = s->mouse_y, *mask = s->buttons;
        return True;
    }
    return original<Bool (*)(Display*, Window, Window*, Window*, int*, int*, int*, int*, unsigned*)>("XQueryPointer")(d, w, root, child, rx, ry, wx, wy, mask);
}

// Same hooks for XCB, used by Qt and a few others.
static bool xcb_top_level(xcb_connection_t* c, xcb_window_t w) {
    if (!state()) return false;
    auto* tree = xcb_query_tree_reply(c, xcb_query_tree(c, w), nullptr);
    const bool result = tree && tree->parent == tree->root;
    free(tree);
    return result;
}
static xcb_atom_t atom(xcb_connection_t* c, const char* name) {
    auto* reply = xcb_intern_atom_reply(c, xcb_intern_atom(c, false, uint16_t(strlen(name)), name), nullptr);
    const xcb_atom_t value = reply ? reply->atom : xcb_atom_t(XCB_ATOM_NONE);
    free(reply);
    return value;
}
using XcbProperty = xcb_void_cookie_t (*)(xcb_connection_t*, uint8_t, xcb_window_t, xcb_atom_t, xcb_atom_t, uint8_t, uint32_t, const void*);
using XcbValues = xcb_void_cookie_t (*)(xcb_connection_t*, xcb_window_t, uint32_t, const void*);
using XcbConfigure = xcb_void_cookie_t (*)(xcb_connection_t*, xcb_window_t, uint16_t, const void*);

extern "C" xcb_void_cookie_t xcb_set_input_focus(xcb_connection_t* c, uint8_t revert, xcb_window_t w, xcb_timestamp_t time) {
    if (state()) return xcb_no_operation(c);
    return original<xcb_void_cookie_t (*)(xcb_connection_t*, uint8_t, xcb_window_t, xcb_timestamp_t)>("xcb_set_input_focus")(c, revert, w, time);
}
extern "C" xcb_void_cookie_t xcb_set_input_focus_checked(xcb_connection_t* c, uint8_t revert, xcb_window_t w, xcb_timestamp_t time) {
    if (state()) return xcb_no_operation_checked(c);
    return original<xcb_void_cookie_t (*)(xcb_connection_t*, uint8_t, xcb_window_t, xcb_timestamp_t)>("xcb_set_input_focus_checked")(c, revert, w, time);
}
static xcb_void_cookie_t send_event(const char* name, bool checked, xcb_connection_t* c, uint8_t propagate, xcb_window_t to, uint32_t mask, const char* e) {
    if (state() && e && (uint8_t(e[0]) & 127) == XCB_CLIENT_MESSAGE) {
        const xcb_atom_t type = reinterpret_cast<const xcb_client_message_event_t*>(e)->type;
        if (type == atom(c, "_NET_ACTIVE_WINDOW") || type == atom(c, "_NET_WM_STATE")) return checked ? xcb_no_operation_checked(c) : xcb_no_operation(c);
    }
    return original<xcb_void_cookie_t (*)(xcb_connection_t*, uint8_t, xcb_window_t, uint32_t, const char*)>(name)(c, propagate, to, mask, e);
}
extern "C" xcb_void_cookie_t xcb_send_event(xcb_connection_t* c, uint8_t propagate, xcb_window_t to, uint32_t mask, const char* e) {
    return send_event("xcb_send_event", false, c, propagate, to, mask, e);
}
extern "C" xcb_void_cookie_t xcb_send_event_checked(xcb_connection_t* c, uint8_t propagate, xcb_window_t to, uint32_t mask, const char* e) {
    return send_event("xcb_send_event_checked", true, c, propagate, to, mask, e);
}
static void with_utility(xcb_connection_t* c, std::vector<xcb_atom_t>& types) {
    const xcb_atom_t utility = atom(c, "_NET_WM_WINDOW_TYPE_UTILITY");
    if (std::find(types.begin(), types.end(), utility) == types.end()) types.push_back(utility);
}
static void xcb_prepare(xcb_connection_t* c, xcb_window_t w) {
    if (!xcb_top_level(c, w)) return;
    auto set = original<XcbProperty>("xcb_change_property");
    const xcb_atom_t type_property = atom(c, "_NET_WM_WINDOW_TYPE");
    std::vector<xcb_atom_t> types;
    if (auto* reply = xcb_get_property_reply(c, xcb_get_property(c, false, w, type_property, XCB_ATOM_ATOM, 0, 64), nullptr)) {
        if (reply->format == 32) {
            auto* values = static_cast<xcb_atom_t*>(xcb_get_property_value(reply));
            types.assign(values, values + size_t(xcb_get_property_value_length(reply)) / sizeof(xcb_atom_t));
        }
        free(reply);
    }
    with_utility(c, types);
    set(c, XCB_PROP_MODE_REPLACE, w, type_property, XCB_ATOM_ATOM, 32, uint32_t(types.size()), types.data());
    const char* token = getenv("CATUI_SEAMLESS_TOKEN");
    if (!token) return;
    const xcb_atom_t marker = atom(c, "_CATUI_SEAMLESS_SESSION");
    auto* tag = xcb_get_property_reply(c, xcb_get_property(c, false, w, marker, XCB_ATOM_STRING, 0, 64), nullptr);
    const bool tagged = tag && xcb_get_property_value_length(tag) > 0;
    free(tag);
    const uint32_t on = 1;
    original<XcbValues>("xcb_change_window_attributes")(c, w, XCB_CW_OVERRIDE_REDIRECT, &on);
    const uint32_t xy[] = {uint32_t(-16000), uint32_t(-16000)};
    original<XcbConfigure>("xcb_configure_window")(c, w, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, xy);
    if (!tagged) {
        xcb_composite_redirect_window(c, w, XCB_COMPOSITE_REDIRECT_AUTOMATIC);
        set(c, XCB_PROP_MODE_REPLACE, w, marker, XCB_ATOM_STRING, 8, uint32_t(strlen(token)), token);
    }
    const xcb_atom_t hidden[] = {atom(c, "_NET_WM_STATE_SKIP_TASKBAR"), atom(c, "_NET_WM_STATE_SKIP_PAGER")};
    set(c, XCB_PROP_MODE_REPLACE, w, atom(c, "_NET_WM_STATE"), XCB_ATOM_ATOM, 32, 2, hidden);
}
static xcb_void_cookie_t property(const char* name, xcb_connection_t* c, uint8_t mode, xcb_window_t w, xcb_atom_t prop, xcb_atom_t type, uint8_t format,
                                  uint32_t count, const void* data) {
    auto real = original<XcbProperty>(name);
    if (type == XCB_ATOM_ATOM && format == 32 && xcb_top_level(c, w)) {
        if (prop == atom(c, "_NET_WM_WINDOW_TYPE")) {
            std::vector<xcb_atom_t> types;
            if (data && count) types.assign(static_cast<const xcb_atom_t*>(data), static_cast<const xcb_atom_t*>(data) + count);
            with_utility(c, types);
            return real(c, mode, w, prop, type, format, uint32_t(types.size()), types.data());
        }
        if (prop == atom(c, "_NET_WM_STATE")) {
            const xcb_atom_t hidden[] = {atom(c, "_NET_WM_STATE_SKIP_TASKBAR"), atom(c, "_NET_WM_STATE_SKIP_PAGER")};
            return real(c, XCB_PROP_MODE_REPLACE, w, prop, type, format, 2, hidden);
        }
    }
    return real(c, mode, w, prop, type, format, count, data);
}
extern "C" xcb_void_cookie_t xcb_change_property(xcb_connection_t* c, uint8_t mode, xcb_window_t w, xcb_atom_t p, xcb_atom_t t, uint8_t f, uint32_t n, const void* d) {
    return property("xcb_change_property", c, mode, w, p, t, f, n, d);
}
extern "C" xcb_void_cookie_t xcb_change_property_checked(xcb_connection_t* c, uint8_t mode, xcb_window_t w, xcb_atom_t p, xcb_atom_t t, uint8_t f, uint32_t n,
                                                         const void* d) {
    return property("xcb_change_property_checked", c, mode, w, p, t, f, n, d);
}
static xcb_void_cookie_t attributes(const char* name, xcb_connection_t* c, xcb_window_t w, uint32_t mask, const void* values) {
    auto real = original<XcbValues>(name);
    if (!xcb_top_level(c, w)) return real(c, w, mask, values);
    uint32_t safe[32];
    unsigned count = 0, index = 0;
    for (unsigned bit = 0; bit < 32; ++bit) {
        const uint32_t flag = uint32_t(1) << bit;
        const uint32_t value = (mask & flag) ? static_cast<const uint32_t*>(values)[index++] : 0;
        if (flag == XCB_CW_OVERRIDE_REDIRECT) safe[count++] = 1;
        else if (mask & flag) safe[count++] = value;
    }
    return real(c, w, mask | XCB_CW_OVERRIDE_REDIRECT, safe);
}
extern "C" xcb_void_cookie_t xcb_change_window_attributes(xcb_connection_t* c, xcb_window_t w, uint32_t mask, const void* values) {
    return attributes("xcb_change_window_attributes", c, w, mask, values);
}
extern "C" xcb_void_cookie_t xcb_change_window_attributes_checked(xcb_connection_t* c, xcb_window_t w, uint32_t mask, const void* values) {
    return attributes("xcb_change_window_attributes_checked", c, w, mask, values);
}
static xcb_void_cookie_t reparent(const char* name, xcb_connection_t* c, xcb_window_t w, xcb_window_t parent, int16_t x, int16_t y) {
    bool to_root = false;
    if (state()) {
        auto* tree = xcb_query_tree_reply(c, xcb_query_tree(c, parent), nullptr);
        to_root = tree && parent == tree->root;
        free(tree);
    }
    if (to_root) {
        const uint32_t on = 1;
        original<XcbValues>("xcb_change_window_attributes")(c, w, XCB_CW_OVERRIDE_REDIRECT, &on);
        x = y = -16000;
    }
    auto result = original<xcb_void_cookie_t (*)(xcb_connection_t*, xcb_window_t, xcb_window_t, int16_t, int16_t)>(name)(c, w, parent, x, y);
    if (to_root) xcb_prepare(c, w);
    return result;
}
extern "C" xcb_void_cookie_t xcb_reparent_window(xcb_connection_t* c, xcb_window_t w, xcb_window_t parent, int16_t x, int16_t y) {
    return reparent("xcb_reparent_window", c, w, parent, x, y);
}
extern "C" xcb_void_cookie_t xcb_reparent_window_checked(xcb_connection_t* c, xcb_window_t w, xcb_window_t parent, int16_t x, int16_t y) {
    return reparent("xcb_reparent_window_checked", c, w, parent, x, y);
}
extern "C" xcb_void_cookie_t xcb_map_window(xcb_connection_t* c, xcb_window_t w) {
    xcb_prepare(c, w);
    return original<xcb_void_cookie_t (*)(xcb_connection_t*, xcb_window_t)>("xcb_map_window")(c, w);
}
extern "C" xcb_void_cookie_t xcb_map_window_checked(xcb_connection_t* c, xcb_window_t w) {
    xcb_prepare(c, w);
    return original<xcb_void_cookie_t (*)(xcb_connection_t*, xcb_window_t)>("xcb_map_window_checked")(c, w);
}
static xcb_void_cookie_t configure(const char* name, xcb_connection_t* c, xcb_window_t w, uint16_t mask, const void* values) {
    auto real = original<XcbConfigure>(name);
    if (!xcb_top_level(c, w)) return real(c, w, mask, values);
    uint32_t safe[7];
    unsigned count = 0, index = 0;
    for (int bit = 0; bit < 7; ++bit) {
        const uint32_t value = (mask & (1 << bit)) ? static_cast<const uint32_t*>(values)[index++] : 0;
        if (bit <= 1) safe[count++] = uint32_t(-16000);
        else if (bit != 6 && (mask & (1 << bit))) safe[count++] = value;
    }
    return real(c, w, uint16_t((mask | 3) & ~XCB_CONFIG_WINDOW_STACK_MODE), safe);
}
extern "C" xcb_void_cookie_t xcb_configure_window(xcb_connection_t* c, xcb_window_t w, uint16_t mask, const void* values) {
    return configure("xcb_configure_window", c, w, mask, values);
}
extern "C" xcb_void_cookie_t xcb_configure_window_checked(xcb_connection_t* c, xcb_window_t w, uint16_t mask, const void* values) {
    return configure("xcb_configure_window_checked", c, w, mask, values);
}

// SDL loads Xlib with dlopen and dlsym, which LD_PRELOAD doesn't cover. RTLD_NEXT depends on the
// return address, so a regular C++ wrapper would make loaders that also hook dlsym (sharun
// AppImages, Eden) find themselves forever. dlsym is a small assembly jump that keeps the caller's
// address, and this function only decides what to return.
struct LookupResult {
    void* symbol;
    Lookup real;
};
extern "C" __attribute__((visibility("hidden"))) LookupResult catui_guard_lookup(void* handle, const char* name) {
    if (handle == RTLD_NEXT) return {nullptr, real_lookup()};
    if (pad_channel()) {
        const int major = lookup(handle, "SDL_NumJoysticks") ? 2 : (lookup(handle, "SDL_GetJoysticks") ? 3 : 0);
        if (void* replacement = catui_sdl_replacement(name, major); replacement && lookup(handle, name)) return sdl_bind(handle), LookupResult{replacement, nullptr};
    }
#define GUARDED(symbol) \
    if (strcmp(name, #symbol) == 0) return {reinterpret_cast<void*>(&symbol), nullptr}
    GUARDED(XMapWindow); GUARDED(XMapRaised); GUARDED(XMoveWindow); GUARDED(XCreateWindow); GUARDED(XCreateSimpleWindow); GUARDED(XChangeProperty);
    GUARDED(xcb_change_property); GUARDED(xcb_change_property_checked);
    GUARDED(XCheckIfEvent); GUARDED(XGetEventData); GUARDED(XFreeEventData); GUARDED(XISelectEvents);
    GUARDED(XUngrabPointer); GUARDED(XIGrabDevice); GUARDED(XIUngrabDevice); GUARDED(XIWarpPointer);
    GUARDED(XcursorImageLoadCursor); GUARDED(XCreatePixmapCursor); GUARDED(XDefineCursor); GUARDED(XFreeCursor);
    GUARDED(XFixesHideCursor); GUARDED(XFixesShowCursor);
    GUARDED(XMoveResizeWindow); GUARDED(XConfigureWindow); GUARDED(XReconfigureWMWindow); GUARDED(XSetInputFocus); GUARDED(XSendEvent);
    GUARDED(XChangeWindowAttributes); GUARDED(XReparentWindow);
    GUARDED(XGrabKeyboard); GUARDED(XGrabPointer); GUARDED(XWarpPointer); GUARDED(XQueryKeymap); GUARDED(XQueryPointer); GUARDED(XGetInputFocus);
    GUARDED(xcb_map_window); GUARDED(xcb_map_window_checked); GUARDED(xcb_configure_window); GUARDED(xcb_configure_window_checked);
    GUARDED(xcb_set_input_focus); GUARDED(xcb_set_input_focus_checked); GUARDED(xcb_send_event); GUARDED(xcb_send_event_checked);
    GUARDED(xcb_change_window_attributes); GUARDED(xcb_change_window_attributes_checked);
    GUARDED(xcb_reparent_window); GUARDED(xcb_reparent_window_checked);
#undef GUARDED
    return {nullptr, real_lookup()};
}

#if defined(__x86_64__)
asm(R"(
.text
.global dlsym
.type dlsym,@function
dlsym:
    sub $24, %rsp
    mov %rdi, 0(%rsp)
    mov %rsi, 8(%rsp)
    call catui_guard_lookup
    mov 0(%rsp), %rdi
    mov 8(%rsp), %rsi
    add $24, %rsp
    test %rax, %rax
    jnz 1f
    jmp *%rdx
1:  ret
.size dlsym, .-dlsym
)");
#elif defined(__aarch64__)
asm(R"(
.text
.global dlsym
.type dlsym,%function
dlsym:
    stp x29, x30, [sp, #-32]!
    stp x0, x1, [sp, #16]
    bl catui_guard_lookup
    mov x16, x1
    mov x17, x0
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #32
    cbnz x17, 1f
    br x16
1:  mov x0, x17
    ret
.size dlsym, .-dlsym
)");
#else
#error "the guard needs a dlsym jump for this architecture"
#endif
