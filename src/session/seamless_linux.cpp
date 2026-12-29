// Seamless on Linux: runs an external program (PC game, Proton, emulator) off-screen in XWayland
// and shows its window in CATui. The guard library (session/guard) keeps its windows off the
// desktop. Composite keeps each window in a GPU buffer, which is passed to the presenter as a
// dmabuf (DRI3) without any copies. If the GPU can't share it, XShm copies it to shared memory and
// the presenter swaps the colors.
// Input is sent to the game window as X events, and the guard answers its queries about the
// keyboard and mouse. No desktop devices are touched.
#include "session/session.hpp"

#if defined(__linux__) && !defined(__ANDROID__)
#include <X11/Xatom.h>
#include <X11/Xlib-xcb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/dri3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "core/platform.hpp"
#include "session/seamless_state.hpp"

extern char** environ;

namespace catui {
namespace {

int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Processes of a session: its process group, plus the ones that left it (Wine) but still have our
// token in their environment.
bool has_token(pid_t pid, const std::string& token) {
    if (pid <= 1 || token.empty()) return false;
    std::ifstream file("/proc/" + std::to_string(pid) + "/environ", std::ios::binary);
    const std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string needle = "CATUI_SEAMLESS_TOKEN=" + token;
    for (size_t at = 0; at < data.size();) {
        const size_t end = data.find('\0', at);
        if (end == std::string::npos) break;
        if (data.compare(at, end - at, needle) == 0) return true;
        at = end + 1;
    }
    return false;
}
std::vector<pid_t> processes_of(const std::string& token, pid_t except = -1) {
    std::vector<pid_t> out;
    if (DIR* dir = opendir("/proc")) {
        while (dirent* e = readdir(dir)) {
            char* end = nullptr;
            const long pid = strtol(e->d_name, &end, 10);
            if (*end || pid <= 1 || pid == getpid() || pid == except) continue;
            if (has_token(pid_t(pid), token)) out.push_back(pid_t(pid));
        }
        closedir(dir);
    }
    return out;
}
bool signal_all(const std::string& token, int sig, pid_t except = -1) {
    bool ok = true;
    for (pid_t pid : processes_of(token, except))
        if (has_token(pid, token) && kill(pid, sig) != 0 && errno != ESRCH) ok = false;
    return ok;
}

// Game windows can disappear at any time. Count the errors of our connections and forward the rest.
Display* g_display = nullptr;
std::atomic<Display*> g_watch{nullptr};
int g_errors = 0;
XErrorHandler g_previous = nullptr;
int on_x_error(Display* d, XErrorEvent* e) {
    if (d == g_display) return ++g_errors, 0;
    if (d == g_watch.load()) return 0;
    return g_previous ? g_previous(d, e) : 0;
}

// Watches the root window from its own thread and connection. If a game window gets past the guard
// and shows up on screen, it's moved away immediately. This can't depend on the session being
// updated, since Unity games may go fullscreen while still loading.
// It also records the time of every new frame, for the performance stats and frame generation,
// while the session sees at most one per CATui frame. This uses XDamage because XWayland only
// reports Present events once per second for off-screen windows.
class Watch {
public:
    Watch(std::string token, pid_t group) : token_(std::move(token)), group_(group), thread_([this] { run(); }) {}
    ~Watch() { stop_ = true, thread_.join(); }
    void measure(Window w) { window_ = w; }
    double came() const { return came_; }  // Time of the last frame, in seconds (steady clock).
    void cut() { cut_ = true; }
    void take_pictures(std::vector<float>& since) {  // Returns the frame times in seconds.
        since.clear();
        std::lock_guard hold(lock_);
        since.swap(pictures_);
    }

private:
    using Clock = std::chrono::steady_clock;
    // Damage events this close together belong to the same frame.
    static constexpr float kSame = 0.001f;
    void picture() {
        const Clock::time_point now = Clock::now();
        const float since = std::chrono::duration<float>(now - last_).count();
        const bool counted = !cut_.exchange(false);
        if (counted && since < kSame) return;
        last_ = now, came_ = std::chrono::duration<double>(now.time_since_epoch()).count();
        if (!counted) return;
        std::lock_guard hold(lock_);
        if (pictures_.size() < 4096) pictures_.push_back(since);
    }
    void run() {
        Display* d = XOpenDisplay(nullptr);
        if (!d) return;
        g_watch = d;
        const Window root = DefaultRootWindow(d);
        XSelectInput(d, root, SubstructureNotifyMask);
        const Atom marker = XInternAtom(d, "_CATUI_SEAMLESS_SESSION", False), pid_atom = XInternAtom(d, "_NET_WM_PID", False);
        auto ours = [&](Window w) {
            Atom actual;
            int format;
            unsigned long n, left;
            unsigned char* data = nullptr;
            bool yes = XGetWindowProperty(d, w, marker, 0, 64, False, XA_STRING, &actual, &format, &n, &left, &data) == Success && data &&
                       std::string(reinterpret_cast<char*>(data), n) == token_;
            if (data) XFree(data), data = nullptr;
            if (!yes && XGetWindowProperty(d, w, pid_atom, 0, 1, False, XA_CARDINAL, &actual, &format, &n, &left, &data) == Success && data && n == 1) {
                const pid_t pid = pid_t(*reinterpret_cast<unsigned long*>(data));
                yes = pid > 1 && ((group_ > 1 && getpgid(pid) == group_) || has_token(pid, token_));
            }
            if (data) XFree(data);
            return yes;
        };
        int damage_event = 0, code = 0;
        const bool damages = XDamageQueryExtension(d, &damage_event, &code);
        Window measured = None;
        Damage damage = None;
        while (!stop_) {
            if (const Window want = damages ? window_.load() : None; want != measured) {
                if (damage) XDamageDestroy(d, damage), damage = None;
                if (want) damage = XDamageCreate(d, want, XDamageReportNonEmpty);
                measured = want, cut_ = true;
                XFlush(d);
            }
            if (!XPending(d)) {
                pollfd p{ConnectionNumber(d), POLLIN, 0};
                poll(&p, 1, 50);
                continue;
            }
            XEvent e;
            XNextEvent(d, &e);
            if (damages && e.type == damage_event + XDamageNotify) {
                if (!damage || reinterpret_cast<const XDamageNotifyEvent&>(e).damage != damage) continue;
                XDamageSubtract(d, damage, None, None), XFlush(d);
                picture();
                continue;
            }
            Window w = None;
            int x = 0, y = 0;
            if (e.type == ConfigureNotify && e.xconfigure.event == root) w = e.xconfigure.window, x = e.xconfigure.x, y = e.xconfigure.y;
            else if (e.type == MapNotify && e.xmap.event == root) {
                XWindowAttributes a{};
                if (!XGetWindowAttributes(d, e.xmap.window, &a)) continue;
                w = e.xmap.window, x = a.x, y = a.y;
            }
            if (!w || (x < -10000 && y < -10000) || !ours(w)) continue;
            XMoveWindow(d, w, -16000, -16000);
            XFlush(d);
            log("seamless: a window of the game came onto the screen at %d, %d: sent back", x, y);
        }
        g_watch = nullptr;
        XCloseDisplay(d);
    }
    const std::string token_;
    const pid_t group_;
    std::atomic<bool> stop_{false}, cut_{true};
    std::atomic<double> came_{0};
    std::atomic<Window> window_{None};
    Clock::time_point last_{};
    std::mutex lock_;  // Protects pictures_.
    std::vector<float> pictures_;
    std::thread thread_;  // Must be last, the thread uses the members above.
};

constexpr uint32_t fourcc(char a, char b, char c, char d) { return uint32_t(a) | uint32_t(b) << 8 | uint32_t(c) << 16 | uint32_t(d) << 24; }
constexpr uint64_t kModInvalid = 0x00ffffffffffffffull;

// Converts SDL_Scancode (USB HID) to evdev. X11 keycodes are evdev + 8.
int evdev_of(int sc) {
    static const uint8_t letters[] = {30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44};
    // 0x28..0x39
    static const uint8_t from_enter[] = {28, 1, 14, 15, 57, 12, 13, 26, 27, 43, 43, 39, 40, 41, 51, 52, 53, 58,
                                         59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 87, 88,  // F1..F12
                                         // 0x46..0x52
                                         99, 70, 119, 110, 102, 104, 111, 107, 109, 106, 105, 108, 103,
                                         // keypad, 0x53..0x65
                                         69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71, 72, 73, 82, 83, 86, 127};
    static const uint8_t mods[] = {29, 42, 56, 125, 97, 54, 100, 126};  // 0xe0..0xe7
    if (sc >= 4 && sc <= 0x1d) return letters[sc - 4];
    if (sc >= 0x1e && sc <= 0x26) return sc - 0x1e + 2;
    if (sc == 0x27) return 11;
    if (sc >= 0x28 && sc <= 0x65) return from_enter[sc - 0x28];
    if (sc >= 0xe0 && sc <= 0xe7) return mods[sc - 0xe0];
    return 0;
}

class Seamless final : public Session {
public:
    ~Seamless() override { stop(); }

    bool start(const Launch& launch, std::string& error) {
        wine_ = launch.wine;
        if (!getenv("DISPLAY")) return error = tr("precisa do XWayland (ou X11) pra rodar este jogo", "this game needs XWayland (or X11)"), false;
        static bool installed = false;
        if (!installed) installed = true, g_previous = XSetErrorHandler(on_x_error);
        x_ = XOpenDisplay(nullptr);
        if (!x_) return error = tr("não deu pra abrir o XWayland", "could not open XWayland"), false;
        g_display = x_;
        int event, code, major = 0, minor = 4;
        if (!XCompositeQueryExtension(x_, &event, &code) || !XCompositeQueryVersion(x_, &major, &minor) || (major == 0 && minor < 2) ||
            !XDamageQueryExtension(x_, &damage_event_, &code))
            return error = "X: Composite 0.2 + Damage", false;
        shm_ = XShmQueryExtension(x_);
        xcb_ = XGetXCBConnection(x_);
        // xcb closes the connection if we use an extension that doesn't exist.
        const xcb_query_extension_reply_t* dri3 = xcb_get_extension_data(xcb_, &xcb_dri3_id);
        if (auto* v = !dri3 || !dri3->present ? nullptr : xcb_dri3_query_version_reply(xcb_, xcb_dri3_query_version(xcb_, 1, 2), nullptr)) {
            dri3_ = v->major_version >= 1, dri3_planes_ = v->major_version > 1 || v->minor_version >= 2;
            free(v);
        }
        // Do this before starting the game, so we don't miss any window.
        XSelectInput(x_, DefaultRootWindow(x_), SubstructureNotifyMask);

        const int made = memfd_create("catui-seamless", MFD_CLOEXEC);
        state_fd_ = made < 0 ? -1 : fcntl(made, F_DUPFD_CLOEXEC, 256);
        if (made >= 0) close(made);
        if (state_fd_ < 0 || ftruncate(state_fd_, sizeof(SharedState)) != 0) return error = "memfd", false;
        void* page = mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, state_fd_, 0);
        if (page == MAP_FAILED) return error = "mmap", false;
        state_ = new (page) SharedState{};
        state_->magic = kStateMagic;
        uint64_t nonce[2];
        if (getrandom(nonce, sizeof nonce, 0) != sizeof nonce) return error = "getrandom", false;
        token_ = std::to_string(nonce[0]) + std::to_string(nonce[1]);

        const fs::path guard = self_path().parent_path() / "libcatui_guard.so";
        const int opened = open(guard.c_str(), O_RDONLY | O_CLOEXEC);
        guard_fd_ = opened < 0 ? -1 : fcntl(opened, F_DUPFD_CLOEXEC, 256);
        if (opened >= 0) close(opened);
        if (guard_fd_ < 0) return error = tr("falta o libcatui_guard.so ao lado do CATui", "libcatui_guard.so is missing beside CATui"), false;

        std::map<std::string, std::string> env;
        for (char** item = environ; *item; ++item) {
            const std::string s = *item;
            if (const size_t at = s.find('='); at != std::string::npos) env[s.substr(0, at)] = s.substr(at + 1);
        }
        for (const auto& [k, v] : launch.env) env[k] = v;
        // Don't let the program take focus, even on Wayland.
        env.erase("XDG_ACTIVATION_TOKEN"), env.erase("DESKTOP_STARTUP_ID");
        env.erase("SDL_VIDEO_FORCE_EGL");
        // Force X11 for this program only.
        env["QT_QPA_PLATFORM"] = "xcb", env["SDL_VIDEODRIVER"] = "x11", env["SDL_VIDEO_DRIVER"] = "x11", env["GDK_BACKEND"] = "x11", env["GLFW_PLATFORM"] = "x11";
        env["SHARUN_ALLOW_LD_PRELOAD"] = "1";  // Otherwise sharun AppImages drop LD_PRELOAD.
        env["DISABLE_AUTO_UPDATES"] = "1";
        // Its window never has focus, but it still has to read gamepads.
        env["SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"] = "1";
        if (launch.pads > 0 && (launch.sdl == 2 || launch.sdl == 3)) {
            // Virtual controllers. SDL_DYNAMIC_API points to the guard, and SDL only sees the
            // devices we create.
            state_->pads.count = std::min<int>(launch.pads, int(kPadPorts)), state_->pads.major = launch.sdl;
            env.erase("SDL_DYNAMIC_API"), env.erase("SDL3_DYNAMIC_API");
            env[launch.sdl == 2 ? "SDL_DYNAMIC_API" : "SDL3_DYNAMIC_API"] = "/proc/self/fd/" + std::to_string(kGuardFd);
            std::string only;
            // These IDs must match the ones used by the guard.
            for (unsigned port = 0; port < kPadPorts; ++port) only += (port ? ",0x1209/0xca0" : "0x1209/0xca0") + std::to_string(port);
            // Disable HIDAPI so real controllers are never opened. It would change the mode of a
            // DualSense while CATui is using it.
            env["SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT"] = only, env["SDL_JOYSTICK_HIDAPI"] = "0";
        }
        // Off-screen XWayland windows may never get a vblank, so vsync has to be off.
        env["vblank_mode"] = "0", env["__GL_SYNC_TO_VBLANK"] = "0", env["MESA_VK_WSI_PRESENT_MODE"] = "immediate";
        env["CATUI_SEAMLESS_TOKEN"] = token_;
        env["CATUI_SEAMLESS_WORKDIR"] = (launch.workdir.empty() ? launch.program.parent_path() : launch.workdir).string();
        // LD_PRELOAD is split at spaces. A descriptor also works for paths with spaces.
        std::string preload = "/proc/self/fd/" + std::to_string(kGuardFd);
        // Proton's launcher closes inherited descriptors, so the guard has to find them through
        // CATui.
        if (wine_) {
            const std::string mine = "/proc/" + std::to_string(getpid()) + "/fd/";
            preload = mine + std::to_string(guard_fd_);
            env["CATUI_SEAMLESS_STATE_PATH"] = mine + std::to_string(state_fd_);
            env["CATUI_SEAMLESS_WINE_INPUT"] = "1";
            // Limit the frame rate to the monitor's by default. An off-screen swap chain without
            // vsync would use all of the GPU.
            const std::string rate = std::to_string(int(std::lround(launch.refresh >= 30 ? launch.refresh : 60)));
            if (!env.count("VKD3D_FRAME_RATE")) env["VKD3D_FRAME_RATE"] = rate;
            if (!env.count("DXVK_FRAME_RATE")) env["DXVK_FRAME_RATE"] = rate;
        }
        env["CATUI_GUARD_PRELOAD"] = preload;  // The supervisor only sets it for the game.

        std::vector<std::string> strings;
        for (const auto& [k, v] : env) strings.push_back(k + "=" + v);
        std::vector<char*> envp;
        for (std::string& s : strings) envp.push_back(s.data());
        envp.push_back(nullptr);
        // Use the running binary, even if it was replaced by a newer build.
        std::vector<std::string> command{"/proc/self/exe", "seamless-host", std::to_string(getpid()), launch.program.string()};
        command.insert(command.end(), launch.args.begin(), launch.args.end());
        std::vector<char*> argv;
        for (std::string& s : command) argv.push_back(s.data());
        argv.push_back(nullptr);

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, state_fd_, kStateFd);
        posix_spawn_file_actions_adddup2(&actions, guard_fd_, kGuardFd);
        const std::string log_file = (data_dir() / "logs" / "seamless.log").string();
        std::error_code ec;
        fs::create_directories(data_dir() / "logs", ec);
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
        const int spawned = posix_spawn(&host_, argv[0], &actions, nullptr, argv.data(), envp.data());
        posix_spawn_file_actions_destroy(&actions);
        if (spawned) return host_ = -1, error = std::string("posix_spawn: ") + strerror(spawned), false;
        for (int i = 0; i < 2000 && !state_->child_pid && !state_->exited; ++i) usleep(1000);
        group_ = state_->child_pid;
        if (group_ <= 1 || state_->launch_errno || state_->exited)
            return error = tr("não deu pra abrir o programa: ", "could not run the program: ") + std::string(strerror(state_->launch_errno ? state_->launch_errno : ECHILD)), false;
        watch_ = std::make_unique<Watch>(token_, group_);
        started_ = now_ms();
        return true;
    }

    // Waits for the first frame. Fails if the program exits, the time runs out or the player
    // cancels.
    bool first_picture(double seconds, std::string& error, const std::atomic<bool>& abandoned) {
        while (!abandoned) {
            pump();
            if (serial_) return true;
            if (state_->exited) return error = tr("o jogo fechou antes de aparecer", "the game closed before it appeared"), false;
            if (now_ms() - started_ > int64_t(seconds * 1000))
                return error = tr("o jogo não abriu uma janela X11 (só Wayland?)", "the game opened no X11 window (Wayland only?)"), false;
            pollfd p{ConnectionNumber(x_), POLLIN, 0};
            poll(&p, 1, 10);
        }
        return error = "abandoned", false;
    }

    double fps() const override { return 0; }
    double sample_rate() const override { return 0; }
    bool running() const override { return state_ && !state_->exited; }
    bool pointer() const override { return !(state_ && state_->cursor_hidden); }
    GameShape shape() const override { return GameShape::Program; }
    std::function<std::vector<int>()> processes() const override {
        return [token = token_] {
            std::vector<int> out;
            for (pid_t pid : processes_of(token)) out.push_back(int(pid));
            return out;
        };
    }
    void take_pictures(std::vector<float>& since) override { watch_->take_pictures(since); }

    void step(const Players& pads, AudioSink&) override {
        if (state_ && state_->pads.count) {  // First controller, in SDL_GamepadButton order.
            const PadState& pad = pads[0];
            static constexpr std::pair<Pad, int> sdl[] = {{Pad::B, 0}, {Pad::A, 1}, {Pad::Y, 2}, {Pad::X, 3}, {Pad::Select, 4}, {Pad::Start, 6},
                {Pad::L3, 7}, {Pad::R3, 8}, {Pad::L, 9}, {Pad::R, 10}, {Pad::Up, 11}, {Pad::Down, 12}, {Pad::Left, 13}, {Pad::Right, 14}};
            uint32_t buttons = 0;
            for (auto [from, to] : sdl) buttons |= pad.held(from) ? 1u << to : 0;
            state_->pads.write(0, buttons, pad.sticks.data(), pad.triggers.data());
            // Log once whether the emulator accepted the controllers.
            if (const int attached = state_->pads.attached; attached != attached_pads_) {
                attached_pads_ = attached;
                if (attached) log(attached > 0 ? "seamless: %d controllers of CATui in the emulator" : "seamless: the emulator could not make the %d controllers of CATui", int(state_->pads.count));
            }
        }
        pump();
    }

    Frame frame() const override {
        Frame f;
        f.width = width_, f.height = height_, f.serial = serial_, f.at = watch_ ? watch_->came() : 0;
        if (gpu_.planes) f.gpu = &gpu_;
        else if (shm_image_ && shm_fresh_) f.pixels = reinterpret_cast<const uint32_t*>(shm_image_->data), f.stride = shm_image_->bytes_per_line / 4, f.bgra = true;
        return f;
    }

    // Reads the image back from X. Only used for stills, like the dock background.
    Frame grab() override {
        if (!window_ || !pixmap_) return {};
        XImage* image = XGetImage(x_, pixmap_, 0, 0, unsigned(width_), unsigned(height_), AllPlanes, ZPixmap);
        if (!image) return {};
        still_.resize(size_t(width_) * size_t(height_));
        auto channel = [](unsigned long pixel, unsigned long mask) -> uint32_t {
            if (!mask) return 0;
            const int shift = __builtin_ctzl(mask);
            return uint32_t(((pixel & mask) >> shift) * 255 / (mask >> shift));
        };
        for (int y = 0; y < height_; ++y)
            for (int x = 0; x < width_; ++x) {
                const unsigned long p = XGetPixel(image, x, y);
                still_[size_t(y) * size_t(width_) + size_t(x)] = channel(p, masks_[0]) | channel(p, masks_[1]) << 8 | channel(p, masks_[2]) << 16 | 0xff000000u;
            }
        XDestroyImage(image);
        Frame f;
        f.pixels = still_.data(), f.width = width_, f.height = height_, f.stride = width_, f.serial = serial_;
        return f;
    }

    void pause(bool on) override {
        if (on == paused_ || group_ <= 1) return;
        if (on) active(false);
        const int sig = on ? SIGSTOP : SIGCONT;
        kill(-group_, sig);
        signal_all(token_, sig, host_);
        paused_ = on;
        if (watch_) watch_->cut();  // Don't count the time while paused as a frame.
        if (!on) active(true);
    }

    void desktop(const Desktop& d) override {
        if (paused_ || !window_ || !state_) return;
        if (!state_->input_active) active(true);
        for (int sc = 0; sc < 512; ++sc)
            if (d.keys[size_t(sc)] != sent_.keys[size_t(sc)]) key(sc, d.keys[size_t(sc)]);
        const int old_x = state_->mouse_x, old_y = state_->mouse_y;
        if (d.x >= 0 && d.y >= 0 && (d.x != sent_.x || d.y != sent_.y)) {
            state_->mouse_x = std::clamp(int(d.x * float(width_)), 0, width_ - 1);
            state_->mouse_y = std::clamp(int(d.y * float(height_)), 0, height_ - 1);
            if (state_->mouse_x != old_x || state_->mouse_y != old_y) motion(state_->mouse_x - old_x, state_->mouse_y - old_y);
        }
        for (int i = 0; i < 3; ++i) {  // Ours are left, middle, right. X11 buttons are 1, 2, 3.
            const uint8_t bit = uint8_t(1 << i);
            if ((d.buttons & bit) != (sent_.buttons & bit)) button(i + 1, d.buttons & bit);
        }
        for (int n = std::abs(d.wheel); n > 0; --n) button(d.wheel > 0 ? 4 : 5, true), button(d.wheel > 0 ? 4 : 5, false);
        sent_ = d;
        XFlush(x_);
    }

private:
    void pump() {
        bool damaged = false, rescan = false;
        while (XPending(x_)) {
            XEvent e;
            XNextEvent(x_, &e);
            if (e.type == damage_event_ + XDamageNotify) damaged = true;
            else if (e.type == MapNotify) rescan |= e.xmap.event != DefaultRootWindow(x_) || discover(e.xmap.window);
            else if (e.type == DestroyNotify || e.type == UnmapNotify) {
                // Use the window that was destroyed or unmapped, not the one reporting it
                // (xany.window).
                const Window w = e.type == DestroyNotify ? e.xdestroywindow.window : e.xunmap.window;
                rescan |= tops_.erase(w) > 0 || w == window_ || watched_.count(w);
                if (e.type == DestroyNotify) watched_.erase(w);
            } else if (e.type == ConfigureNotify)
                rescan |= tops_.count(e.xconfigure.window) || e.xconfigure.window == window_ || watched_.count(e.xconfigure.window);
            else if (e.type == ReparentNotify) rescan |= discover(e.xreparent.window);
        }
        // No window yet. Scan for one occasionally, in case we missed its creation.
        if (!window_ && now_ms() >= scan_at_) {
            scan_at_ = now_ms() + 1000;
            Window root, parent, *children = nullptr;
            unsigned n = 0;
            if (XQueryTree(x_, DefaultRootWindow(x_), &root, &parent, &children, &n))
                for (unsigned i = 0; i < n; ++i) rescan |= discover(children[i]);
            if (children) XFree(children);
        }
        if (rescan) choose(), damaged = true;
        if (damaged && window_ && !paused_) capture();
    }

    std::string text_property(Window w, const char* name) {
        Atom actual;
        int format;
        unsigned long count, left;
        unsigned char* data = nullptr;
        std::string out;
        if (XGetWindowProperty(x_, w, XInternAtom(x_, name, False), 0, 64, False, XA_STRING, &actual, &format, &count, &left, &data) == Success && data && format == 8)
            out.assign(reinterpret_cast<char*>(data), count);
        if (data) XFree(data);
        return out;
    }
    bool owned(Window w) {
        if (text_property(w, "_CATUI_SEAMLESS_SESSION") == token_) return true;
        Atom actual;
        int format;
        unsigned long count, left;
        unsigned char* data = nullptr;
        bool out = false;
        if (XGetWindowProperty(x_, w, XInternAtom(x_, "_NET_WM_PID", False), 0, 1, False, XA_CARDINAL, &actual, &format, &count, &left, &data) == Success && data &&
            count == 1 && format == 32) {
            const pid_t pid = pid_t(*reinterpret_cast<unsigned long*>(data));
            out = pid > 1 && ((group_ > 1 && getpgid(pid) == group_) || has_token(pid, token_));
        }
        if (data) XFree(data);
        return out;
    }
    // Handles a new top-level window from the game. Keeps it off-screen and unfocused, even if the
    // guard missed it.
    bool discover(Window w) {
        if (tops_.count(w)) return true;
        Window root, parent, *children = nullptr;
        unsigned n = 0;
        if (!XQueryTree(x_, w, &root, &parent, &children, &n)) return false;
        if (children) XFree(children);
        if (parent != root || !owned(w)) return false;
        XWindowAttributes a{};
        if (!XGetWindowAttributes(x_, w, &a) || a.c_class == InputOnly) return false;
        tops_.insert(w);
        if (!(a.x < -10000 && a.y < -10000 && a.override_redirect)) {
            XSetWindowAttributes hidden{};
            hidden.override_redirect = True;
            XChangeWindowAttributes(x_, w, CWOverrideRedirect, &hidden);
            XMoveWindow(x_, w, -16000, -16000);
        }
        return true;
    }
    // Finds the largest visible window of the game. Wine renders to a child of its window. Children
    // of the guard's 1x1 parent windows count as top-level windows.
    void inspect(Window w, Window top, int depth, Window& best, Window& best_top, uint64_t& area) {
        XWindowAttributes a{};
        if (!XGetWindowAttributes(x_, w, &a) || a.c_class == InputOnly) return;
        watch(w);
        if (a.map_state != IsViewable) return;
        if (a.width >= 64 && a.height >= 64 && uint64_t(a.width) * uint64_t(a.height) > area) best = w, best_top = top, area = uint64_t(a.width) * uint64_t(a.height);
        const bool box = depth == 0 && !text_property(w, "_CATUI_SEAMLESS_BOX").empty();
        if ((!wine_ && !box) || depth >= 4) return;
        Window root, parent, *children = nullptr;
        unsigned n = 0;
        if (!XQueryTree(x_, w, &root, &parent, &children, &n)) return;
        for (unsigned i = 0; i < n; ++i) inspect(children[i], box ? children[i] : top, depth + 1, best, best_top, area);
        if (children) XFree(children);
    }
    void choose() {
        Window best = None, best_top = None;
        uint64_t area = 0;
        for (Window top : tops_) inspect(top, top, 0, best, best_top, area);
        XWindowAttributes a{};
        if (best && !XGetWindowAttributes(x_, best, &a)) best = None;
        if (best == window_ && (!best || (a.width == width_ && a.height == height_))) return;
        let_go();
        if (!best) return;
        window_ = best, container_ = best_top, width_ = a.width, height_ = a.height;
        masks_[0] = a.visual->red_mask, masks_[1] = a.visual->green_mask, masks_[2] = a.visual->blue_mask;
        if ((best != best_top || text_property(best_top, "_CATUI_SEAMLESS_SESSION") != token_) && redirected_.insert(best).second)
            // Not redirected by the guard.
            XCompositeRedirectWindow(x_, best, CompositeRedirectAutomatic);
        damage_ = XDamageCreate(x_, best, XDamageReportNonEmpty);
        // Wine expects input on the outer window, even when it renders to a child.
        state_->source_window = container_;
        visual_ = a.visual, depth_ = a.depth;
        watch_->measure(best);
        XEvent focus{};
        focus.xfocus.type = FocusIn, focus.xfocus.display = x_, focus.xfocus.window = container_, focus.xfocus.mode = NotifyNormal, focus.xfocus.detail = NotifyNonlinear;
        XSendEvent(x_, container_, False, FocusChangeMask, &focus);
    }
    // Wine's child window may be mapped or resized later on. Listen for changes inside the game
    // windows and look for the largest again.
    void watch(Window w) {
        if (watched_.insert(w).second) XSelectInput(x_, w, StructureNotifyMask | SubstructureNotifyMask);
    }
    void let_go() {
        shm_end();
        gpu_end();
        if (watch_) watch_->measure(None);
        if (damage_) XDamageDestroy(x_, damage_), damage_ = None;
        if (pixmap_) XFreePixmap(x_, pixmap_), pixmap_ = None;
        window_ = container_ = None, width_ = height_ = 0;
    }

    void capture() {
        const int errors = g_errors;
        // Clear it before reading, so anything drawn from now on triggers a new event.
        XDamageSubtract(x_, damage_, None, None);
        // A Present flip replaces the buffer of the window, so the pixmap has to be named again
        // after every damage event.
        if (pixmap_) XFreePixmap(x_, pixmap_);
        pixmap_ = XCompositeNameWindowPixmap(x_, window_);
        if (dri3_ && gpu_images.load() && export_gpu()) return void(++serial_);
        gpu_end();
        {
            Window root;
            int x, y;
            unsigned w = 0, h = 0, border, depth;
            if (XGetGeometry(x_, pixmap_, &root, &x, &y, &w, &h, &border, &depth)) resized(int(w), int(h));
        }
        if (shm_ && !shm_image_) shm_begin();  // Fallback if the GPU can't share the buffer.
        if (shm_image_ && XShmGetImage(x_, pixmap_, shm_image_, 0, 0, AllPlanes)) return shm_fresh_ = true, void(++serial_);
        XSync(x_, False);
        // The window closed or changed while reading it.
        if (g_errors != errors) let_go(), choose();
    }

    // Exports the buffer with DRI3. The descriptors stay open while the frame is in use. The
    // presenter identifies buffers by their inode.
    bool export_gpu() {
        GpuImage next;
        int w = 0, h = 0;  // Size of the buffer, the window may have been resized since.
        if (dri3_planes_) {
            auto* r = xcb_dri3_buffers_from_pixmap_reply(xcb_, xcb_dri3_buffers_from_pixmap(xcb_, uint32_t(pixmap_)), nullptr);
            if (!r) return false;
            const int* fds = xcb_dri3_buffers_from_pixmap_reply_fds(xcb_, r);
            const uint32_t* strides = xcb_dri3_buffers_from_pixmap_strides(r);
            const uint32_t* offsets = xcb_dri3_buffers_from_pixmap_offsets(r);
            next.planes = std::min<int>(r->nfd, 4);
            for (int i = 0; i < r->nfd; ++i)
                if (i < 4) next.fd[i] = fds[i], next.stride[i] = strides[i], next.offset[i] = offsets[i];
                else close(fds[i]);
            next.modifier = r->modifier;
            next.fourcc = format_of(r->depth, r->bpp);
            w = r->width, h = r->height;
            free(r);
        } else {
            auto* r = xcb_dri3_buffer_from_pixmap_reply(xcb_, xcb_dri3_buffer_from_pixmap(xcb_, uint32_t(pixmap_)), nullptr);
            if (!r) return false;
            next.planes = 1, next.fd[0] = xcb_dri3_buffer_from_pixmap_reply_fds(xcb_, r)[0], next.stride[0] = r->stride;
            next.modifier = kModInvalid, next.fourcc = format_of(r->depth, r->bpp);
            w = r->width, h = r->height;
            free(r);
        }
        struct stat info{};
        if (!next.fourcc || next.planes < 1 || fstat(next.fd[0], &info) != 0) {
            for (int i = 0; i < next.planes; ++i) close(next.fd[i]);
            return false;
        }
        next.id = uint64_t(info.st_ino);
        gpu_end();
        gpu_ = next;
        resized(w, h);
        return true;
    }
    // Games can change their size, Unity ones often start small and then switch to fullscreen.
    void resized(int w, int h) {
        if (w <= 0 || h <= 0 || (w == width_ && h == height_)) return;
        shm_end();
        width_ = w, height_ = h;
    }
    static uint32_t format_of(int depth, int bpp) {
        if (bpp != 32) return 0;
        return depth == 32 ? fourcc('A', 'R', '2', '4') : depth == 30 ? fourcc('X', 'R', '3', '0') : depth == 24 ? fourcc('X', 'R', '2', '4') : 0;
    }
    void gpu_end() {
        for (int i = 0; i < gpu_.planes; ++i) close(gpu_.fd[i]);
        gpu_ = {};
    }

    void shm_begin() {
        shm_image_ = XShmCreateImage(x_, visual_, unsigned(depth_), ZPixmap, nullptr, &segment_, unsigned(width_), unsigned(height_));
        if (!shm_image_ || shm_image_->bits_per_pixel != 32) return shm_end(), void(shm_ = false);
        segment_.shmid = shmget(IPC_PRIVATE, size_t(shm_image_->bytes_per_line) * size_t(height_), IPC_CREAT | 0600);
        if (segment_.shmid < 0) return shm_end();
        segment_.shmaddr = shm_image_->data = static_cast<char*>(shmat(segment_.shmid, nullptr, 0));
        if (segment_.shmaddr == reinterpret_cast<char*>(-1)) return segment_.shmaddr = shm_image_->data = nullptr, shmctl(segment_.shmid, IPC_RMID, nullptr), shm_end();
        segment_.readOnly = False;
        const int errors = g_errors;
        attached_ = XShmAttach(x_, &segment_);
        XSync(x_, False);
        // Freed once both sides detach, even after a crash.
        shmctl(segment_.shmid, IPC_RMID, nullptr);
        if (!attached_ || g_errors != errors) shm_end(), shm_ = false;
    }
    void shm_end() {
        if (attached_) XShmDetach(x_, &segment_), XSync(x_, False);
        attached_ = shm_fresh_ = false;
        if (shm_image_) shm_image_->data = nullptr, XDestroyImage(shm_image_), shm_image_ = nullptr;
        if (segment_.shmaddr) shmdt(segment_.shmaddr);
        segment_ = {};
    }

    // Input is sent as events to the game window, and through the state used by the guard.
    unsigned modifiers() const {
        unsigned mask = state_->buttons;
        static const std::pair<int, unsigned> held[] = {{42, ShiftMask}, {54, ShiftMask}, {29, ControlMask}, {97, ControlMask}, {56, Mod1Mask}, {100, Mod1Mask}, {125, Mod4Mask}, {126, Mod4Mask}};
        for (auto [evdev, bit] : held)
            if (state_->keys[(evdev + 8) / 8] & (1 << ((evdev + 8) % 8))) mask |= bit;
        return mask;
    }
    void key(int scancode, bool down) {
        const int evdev = evdev_of(scancode);
        if (!evdev) return;
        const int code = evdev + 8;
        if (down) state_->keys[code / 8] |= uint8_t(1 << (code % 8));
        else state_->keys[code / 8] &= uint8_t(~(1 << (code % 8)));
        XEvent e{};
        e.xkey.type = down ? KeyPress : KeyRelease, e.xkey.display = x_, e.xkey.window = container_, e.xkey.root = DefaultRootWindow(x_);
        e.xkey.same_screen = True, e.xkey.time = CurrentTime, e.xkey.keycode = unsigned(code), e.xkey.state = modifiers();
        XSendEvent(x_, container_, True, down ? KeyPressMask : KeyReleaseMask, &e);
    }
    XEvent pointer_event(int type) const {
        XEvent e{};
        e.xmotion.type = type, e.xmotion.display = x_, e.xmotion.window = container_, e.xmotion.root = DefaultRootWindow(x_), e.xmotion.same_screen = True;
        e.xmotion.x = e.xmotion.x_root = state_->mouse_x, e.xmotion.y = e.xmotion.y_root = state_->mouse_y;
        e.xmotion.time = Time(now_ms()), e.xmotion.state = modifiers();
        return e;
    }
    void motion(int dx, int dy) {
        XEvent e = pointer_event(MotionNotify);
        XSendEvent(x_, container_, True, PointerMotionMask, &e);
        if (wine_) raw(17, dx, dy, 0);  // XI_RawMotion
    }
    void button(int which, bool down) {
        XEvent e = pointer_event(down ? ButtonPress : ButtonRelease);
        e.xbutton.button = unsigned(which);
        XSendEvent(x_, container_, True, down ? ButtonPressMask : ButtonReleaseMask, &e);
        if (which <= 3) {
            const unsigned bit = unsigned(Button1Mask) << (which - 1);
            state_->buttons = down ? state_->buttons | bit : state_->buttons & ~bit;
        }
        if (wine_) raw(down ? 15 : 16, 0, 0, which);  // XI_RawButtonPress, XI_RawButtonRelease
    }
    // The guard converts these to Raw Input inside Wine, which is what games use for camera
    // control.
    void raw(int type, int dx, int dy, int detail) {
        if (!state_->raw_input_window) return;
        XEvent m{};
        m.xclient.type = ClientMessage, m.xclient.display = x_, m.xclient.window = Window(state_->raw_input_window);
        m.xclient.message_type = XInternAtom(x_, "_CATUI_SEAMLESS_RAW_MOUSE", False), m.xclient.format = 32;
        m.xclient.data.l[0] = type, m.xclient.data.l[1] = dx, m.xclient.data.l[2] = dy, m.xclient.data.l[3] = detail, m.xclient.data.l[4] = long(now_ms());
        XSendEvent(x_, m.xclient.window, False, NoEventMask, &m);
    }
    // Gives or takes focus from the game, releasing all held keys.
    void active(bool on) {
        if (!state_ || bool(state_->input_active) == on) return;
        if (window_) {
            XEvent e{};
            e.xfocus.type = on ? FocusIn : FocusOut, e.xfocus.display = x_, e.xfocus.window = container_, e.xfocus.mode = NotifyNormal, e.xfocus.detail = NotifyNonlinear;
            XSendEvent(x_, container_, False, FocusChangeMask, &e);
        }
        if (on) {
            timespec mono{}, wall{};
            clock_gettime(CLOCK_MONOTONIC, &mono), clock_gettime(CLOCK_REALTIME, &wall);
            state_->input_enabled_monotonic_ms = uint64_t(mono.tv_sec) * 1000 + uint64_t(mono.tv_nsec) / 1000000;
            state_->input_enabled_realtime_ms = uint64_t(wall.tv_sec) * 1000 + uint64_t(wall.tv_nsec) / 1000000;
        } else if (window_) {
            for (int sc = 0; sc < 512; ++sc)
                if (sent_.keys[size_t(sc)]) key(sc, false);
            for (int i = 0; i < 3; ++i)
                if (sent_.buttons & (1 << i)) button(i + 1, false);
            sent_ = {};
            memset(state_->keys, 0, sizeof state_->keys), state_->buttons = 0;
        }
        state_->input_active = on;
        state_->pads.active = on;
        if (x_) XFlush(x_);
    }

    void stop() {
        if (group_ > 1 && state_ && !state_->exited) kill(-group_, SIGCONT);
        if (!token_.empty()) signal_all(token_, SIGCONT, host_), signal_all(token_, SIGTERM, host_);
        if (host_ > 1) {
            kill(host_, SIGTERM);
            int status;
            bool reaped = false;
            for (int i = 0; i < 50 && !reaped; ++i) reaped = waitpid(host_, &status, WNOHANG) != 0 || (usleep(10000), false);
            if (!reaped) {
                if (group_ > 1) kill(-group_, SIGKILL);
                kill(host_, SIGKILL), waitpid(host_, &status, 0);
            }
        }
        if (!token_.empty()) signal_all(token_, SIGKILL);
        watch_.reset();
        if (x_) {
            let_go();
            XSync(x_, False);  // Process pending errors now, while we still handle them.
            g_display = nullptr;
            XCloseDisplay(x_);
        }
        if (state_) munmap(state_, sizeof *state_);
        if (state_fd_ >= 0) close(state_fd_);
        if (guard_fd_ >= 0) close(guard_fd_);
    }

    Display* x_ = nullptr;
    xcb_connection_t* xcb_ = nullptr;
    int damage_event_ = 0;
    bool shm_ = false, dri3_ = false, dri3_planes_ = false, wine_ = false, paused_ = false;
    SharedState* state_ = nullptr;
    int state_fd_ = -1, guard_fd_ = -1;
    pid_t host_ = -1, group_ = -1;
    std::unique_ptr<Watch> watch_;
    std::string token_;
    int64_t started_ = 0, scan_at_ = 0;
    // tops_: top-level game windows. redirected_: windows we redirected ourselves.
    std::set<Window> tops_, redirected_, watched_;
    Window window_ = None, container_ = None;
    int width_ = 0, height_ = 0;
    unsigned long masks_[3] = {};
    Visual* visual_ = nullptr;
    int depth_ = 0;
    Pixmap pixmap_ = None;
    Damage damage_ = None;
    GpuImage gpu_;
    XImage* shm_image_ = nullptr;
    XShmSegmentInfo segment_{};
    bool attached_ = false, shm_fresh_ = false;
    std::vector<uint32_t> still_;
    uint64_t serial_ = 0;
    Desktop sent_;
    int attached_pads_ = 0;
};

}  // namespace

std::unique_ptr<Session> open_seamless(const Launch& launch, std::string& error, const std::atomic<bool>& abandoned) {
    auto s = std::make_unique<Seamless>();
    if (!s->start(launch, error) || !s->first_picture(launch.wait, error, abandoned)) return nullptr;
    return s;
}

// Supervisor process. Runs the game in its own process group and kills everything if CATui exits,
// even after a crash. Never touches processes it didn't start, like Steam.
static volatile sig_atomic_t g_stopping = 0;
int seamless_host(int argc, char** argv) {
    if (argc < 2) return 125;
    auto* state = static_cast<SharedState*>(mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, kStateFd, 0));
    if (state == MAP_FAILED || state->magic != kStateMagic) return 125;
    const pid_t frontend = pid_t(strtol(argv[0], nullptr, 10));
    signal(SIGTERM, [](int) { g_stopping = 1; });
    signal(SIGINT, [](int) { g_stopping = 1; });
    prctl(PR_SET_CHILD_SUBREAPER, 1);
    // PR_SET_PDEATHSIG can't be used, since it triggers when the parent thread exits and that's the
    // loading thread. Instead we check if our parent process changes.
    if (getppid() != frontend) return 125;
    int status_pipe[2];
    if (pipe2(status_pipe, O_CLOEXEC) != 0) return 125;
    const pid_t self = getpid();
    const pid_t child = fork();
    if (child == 0) {
        close(status_pipe[0]);
        setpgid(0, 0);
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != self) _exit(125);
        signal(SIGTERM, SIG_DFL), signal(SIGINT, SIG_DFL);
        if (const char* preload = getenv("CATUI_GUARD_PRELOAD")) {  // Only set for the game.
            const char* more = getenv("LD_PRELOAD");
            setenv("LD_PRELOAD", (std::string(preload) + (more && *more ? std::string(":") + more : "")).c_str(), 1);
            unsetenv("CATUI_GUARD_PRELOAD");
        }
        const char* dir = getenv("CATUI_SEAMLESS_WORKDIR");
        if (dir && *dir && chdir(dir) != 0) {
            const int failure = errno;
            (void)!write(status_pipe[1], &failure, sizeof failure);
            _exit(126);
        }
        execv(argv[1], argv + 1);
        const int failure = errno;
        (void)!write(status_pipe[1], &failure, sizeof failure);
        _exit(127);
    }
    close(status_pipe[1]);
    if (child < 0) return state->launch_errno = errno, state->exited = 1, 125;
    setpgid(child, child);
    int failure = 0;
    if (read(status_pipe[0], &failure, sizeof failure) > 0) state->launch_errno = failure;
    close(status_pipe[0]);
    state->child_pid = child;
    int root_status = 0;
    bool root_exited = false;
    while (!g_stopping && getppid() == frontend) {
        int status = 0;
        const pid_t reaped = waitpid(-1, &status, WNOHANG);
        if (reaped == child) root_status = status, root_exited = true;
        if (reaped < 0 && errno == ECHILD) break;
        usleep(10000);
    }
    const char* token_env = getenv("CATUI_SEAMLESS_TOKEN");
    const std::string token = token_env ? token_env : "";
    signal_all(token, SIGCONT), kill(-child, SIGCONT);
    signal_all(token, SIGTERM), kill(-child, SIGTERM);
    for (int i = 0; i < 50; ++i) {
        while (waitpid(-1, nullptr, WNOHANG) > 0) {}
        if (kill(-child, 0) != 0 && processes_of(token).empty()) break;
        usleep(10000);
    }
    signal_all(token, SIGKILL), kill(-child, SIGKILL);
    while (waitpid(-1, nullptr, 0) > 0 || errno == EINTR) {}
    state->exit_code = root_exited ? (WIFEXITED(root_status) ? WEXITSTATUS(root_status) : 128 + WTERMSIG(root_status)) : 143;
    state->exited = 1;
    return 0;
}

}  // namespace catui

#elif !defined(_WIN32)  // See seamless_windows.cpp for Windows.

namespace catui {
std::unique_ptr<Session> open_seamless(const Launch&, std::string& error, const std::atomic<bool>&) {
    error = "Seamless: Linux only, for now";
    return nullptr;
}
int seamless_host(int, char**) { return 125; }
}  // namespace catui

#endif
