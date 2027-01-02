// A running game. Screens only use this interface: an image, input and what the session supports.
// Libretro cores run inside the app. Seamless runs external programs (PC games, Proton, emulators)
// off-screen and shows their window.
#pragma once
#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace catui {

enum class Pad : uint8_t { B, Y, Select, Start, Up, Down, Left, Right, A, X, L, R, L2, R2, L3, R3, Count };
struct PadState {
    uint16_t buttons = 0;
    // left x, left y, right x, right y (positive is right and down)
    std::array<int16_t, 4> sticks{};
    // left, right (0..32767). L2 and R2 are also set as buttons when pressed past a third.
    std::array<int16_t, 2> triggers{};
    bool held(Pad p) const { return buttons >> int(p) & 1; }
    void set(Pad p, bool on) { buttons = uint16_t(on ? buttons | 1 << int(p) : buttons & ~(1 << int(p))); }
};
// Maximum number of players, player 1 first (Input::players).
inline constexpr int kPlayers = 4;
using Players = std::array<PadState, kPlayers>;

// Frame that is already on the GPU (dmabuf on Linux, Direct3D 11 texture on Windows). The session
// owns the descriptors and keeps them open while the frame is in use.
struct GpuImage {
    int planes = 0;
    int fd[4] = {-1, -1, -1, -1};
    uint32_t offset[4] = {}, stride[4] = {};
    uint32_t fourcc = 0;  // DRM_FORMAT_*
    uint64_t modifier = 0;
    uint64_t id = 0;  // Identifies the buffer, so the presenter can reuse its import.
    std::shared_ptr<void> device, texture;  // Windows only: ID3D11Device and ID3D11Texture2D.
    // Texture in a context that shares with the one of the window, so there is nothing to import. 0
    // for the others.
    uint32_t gl = 0;
};
// Set by the presenter if the GPU supports importing them.
inline std::atomic<bool> gpu_images{false};

struct Frame {
    // 0xAABBGGRR, or 0xAARRGGBB if `bgra` is set. stride is in pixels.
    const uint32_t* pixels = nullptr;
    const GpuImage* gpu = nullptr;
    int width = 0, height = 0, stride = 0;
    bool bgra = false;
    float aspect = 0;  // Display aspect ratio, 0 for square pixels.
    uint64_t serial = 0;
    double at = 0;  // Time of the frame in seconds (steady clock), or 0 if unknown.
    // The system shows it under the window, which only needs a hole there (session/underlay).
    bool below = false;
    bool seen() const { return (pixels || gpu || below) && width > 0 && height > 0; }
    float shape() const { return aspect > 0 ? aspect : height > 0 ? float(width) / float(height) : 0; }
};

class AudioSink {
public:
    virtual ~AudioSink() = default;
    virtual void play(const int16_t* stereo, size_t frames) = 0;
};

struct Desktop {
    std::bitset<512> keys;  // SDL_Scancode
    float x = -1, y = -1;  // Relative to the image, from 0 to 1. Negative when outside.
    uint8_t buttons = 0;  // 1 left, 2 middle, 4 right
    int wheel = 0;  // Notches since the last frame, positive is away from the user.
    float left = 0, top = 0, right = 0, bottom = 0;  // Where the image is in the window, from 0 to 1. Empty if not drawn yet.
};

// Option declared by the core or emulator itself, so we don't need a list for each one.
struct GameOption {
    std::string key, group, label, info;  // group: key in `groups`, may be empty.
    std::vector<std::pair<std::string, std::string>> values;
    std::string value, fallback;
    bool shown = true;
};
struct GameOptions {
    std::vector<std::pair<std::string, std::string>> groups;
    std::vector<GameOption> all;
};

bool says_yes(const std::string& value);
bool is_switch(const GameOption& o);  // True if the values are a yes and a no. Shown as a toggle.
// Shaders the core is building, which can make the game stop for a moment (catui_libretro.h).
struct Shaders {
    unsigned count = 0;
    unsigned total = 0;  // Known while a game opens, count of them are ready.
};
Shaders shaders_building();

// How large a game is shown at first (Settings::view).
enum class GameShape {
    Console,  // in a panel
    Screen,  // as large as possible, for those that already have the size of a screen, like the Switch
    Program,  // the same, and always: its window is rendered for the full screen
};

// Options grouped in the order given by the core. Ungrouped options go first (empty name), those
// with an undeclared group last ("?").
std::vector<std::pair<std::string, std::vector<const GameOption*>>> by_group(const GameOptions& options);
// Options of a core that generates frames by itself with Lossless Scaling. Set from the FrameGenLook of the
// game (core_lossless), found by the end of their keys: _frame_gen (the multiplier), _frame_gen_target,
// _frame_gen_flow. Any other is shown as it is. They only do LSFG 3.1, CATui does 4.
inline constexpr const char* kLosslessGroup = "lossless";
// Loads the core without a game to read its options. Run this in a separate process (catui
// core-options), the core may crash.
GameOptions declared_options(const std::filesystem::path& core);

struct Launch {
    std::filesystem::path game, core, save, state;
    std::map<std::string, std::string> options;
    // External program (Seamless). Empty for libretro cores.
    std::filesystem::path program, workdir;
    std::vector<std::string> args;
    std::vector<std::pair<std::string, std::string>> env;
    bool wine = false;  // Proton needs special handling for inherited descriptors and mouse input.
    // Number of virtual controllers (session/guard/sdl_pads.hpp) and the SDL version of the
    // program, 2 or 3. With 0 pads it reads the real controllers.
    int pads = 0, sdl = 0;
    // Windows: folder of a game that may be opened by Steam, not by us: its new processes are part of the
    // session. through: always, `program` is Steam (library/steam).
    std::filesystem::path within;
    bool through = false;
    double wait = 90;
    double refresh = 60;  // Refresh rate of the monitor, used to limit Proton games.
    bool seamless() const { return !program.empty(); }
};

class Session {
public:
    virtual ~Session() = default;
    std::shared_ptr<void> holds;  // Released when the session closes, like the lock of an emulator.
    virtual double fps() const = 0;  // 0 if the program runs at its own pace.
    virtual double sample_rate() const = 0;  // 0 if the program plays its own audio.
    virtual void step(const Players& pads, AudioSink& audio) = 0;
    virtual Frame frame() const = 0;
    virtual bool running() const = 0;

    // PIDs of the game, for the performance stats. Can be called from another thread, even after
    // the session is closed.
    virtual std::function<std::vector<int>()> processes() const = 0;
    // Frame times since the last call, for programs that run at their own pace.
    virtual void take_pictures(std::vector<float>& since) { since.clear(); }

    // The core emulates in its own threads and step() only takes the last picture, which may be the same
    // as before. New ones change Frame::serial.
    virtual bool own_threads() const { return false; }

    virtual bool can_save_state() const { return false; }
    virtual bool save_state(const std::filesystem::path&) { return false; }
    virtual bool load_state(const std::filesystem::path&) { return false; }
    virtual void reset() {}
    // Used by netplay: full state, core name and version, a hash of the memory to detect desyncs,
    // and the number of players.
    // snapshot: `reuse` is an old one, to avoid allocating.
    virtual std::vector<uint8_t> snapshot([[maybe_unused]] std::vector<uint8_t> reuse = {}) { return {}; }
    virtual bool restore(const std::vector<uint8_t>&) { return false; }
    virtual bool can_rewind() const { return false; }  // Snapshots are quick enough to take one every frame.
    virtual std::string kind() const { return ""; }
    virtual uint64_t mark() { return 0; }
    virtual void seats(int) {}
    virtual void flush([[maybe_unused]] bool wait = true) {}
    virtual void pause(bool) {}  // Called when the dock opens. External programs are suspended.
    virtual void desktop(const Desktop&) {}
    // Used to close it (Closings). can_wait: it can stay paused for a moment first.
    // detach: leaves everything that belongs to the main thread, or returns false if it has to be closed
    // there. After it, unload does the slow part in any thread, and nothing else is called but the destructor.
    virtual bool can_wait() const { return false; }
    virtual bool detach() { return false; }
    virtual void unload() {}
    virtual bool pointer() const { return true; }
    // Memory of the console for RetroAchievements, by its console id (rc_consoles.h). share_memory returns false if
    // the core shares none, or not yet. peek returns how many bytes it could read.
    virtual bool share_memory([[maybe_unused]] unsigned console) { return false; }
    virtual uint32_t peek([[maybe_unused]] uint32_t address, [[maybe_unused]] uint8_t* to, [[maybe_unused]] uint32_t size) const { return 0; }
    // For cores that emulate in a thread of their own: calls `each` from it after every frame of the game, while the
    // memory can be read. Returns false if the frames are the ones of step(). Without `each` it stops, and once it
    // returns nothing is called any more.
    virtual bool on_frame(std::function<void()> /*each*/) { return false; }
    // Copies all of it, in the order of its addresses.
    virtual void keep_memory(std::vector<uint8_t>& to) const { to.clear(); }
    // What hardcore doesn't allow in this core: the label of one of its options, or "core" for the whole core
    // on that console. Empty if it's fine. With a key, only asks about that value of it.
    virtual std::string refuses_hardcore([[maybe_unused]] unsigned console, [[maybe_unused]] const std::string& key = "", [[maybe_unused]] const std::string& value = "") const { return ""; }
    // Asks to show the game's own window instead of frame(), so nothing has to be drawn. Called every
    // frame, returns true while that window is what the player sees.
    virtual bool show_alone(bool) { return false; }
    virtual bool alone() const { return false; }
    // show_alone works here, so avoid drawing something small over the game all the time.
    virtual bool goes_alone() const { return false; }
    // The game draws straight to the screen in full screen, so no frame will come: only show_alone shows it.
    virtual bool shows_itself() const { return false; }
    // Lets the game be shown under the window, at this place in pixels of the window, or null to get its
    // frames as usual. Called every frame. Frame::below says when it is.
    struct Place {
        int x, y, w, h;
    };
    virtual void show_below(const Place*) {}
    // Shows a small part of the interface with the game that is below, without using the graphics card. See
    // Underlay::patch.
    virtual bool show_patch(const uint32_t* /*from*/, int /*stride*/, int /*w*/, int /*h*/, const Place& /*to*/) { return false; }
    virtual GameShape shape() const { return GameShape::Console; }
    virtual Frame grab() { return frame(); }  // Image as pixels, even if it lives on the GPU. Slow.
    virtual const GameOptions* options() const { return nullptr; }
    virtual void set_option(const std::string&, const std::string&) {}
    // Renders one more frame to preview a changed option, without advancing the game if the core can go back. Same as
    // grab() if not supported.
    virtual Frame preview() { return grab(); }
};

// Returns nullptr and sets `error` on failure.
std::unique_ptr<Session> open_libretro(const Launch& launch, std::string& error);
// Blocks until the first frame, or until `abandoned` is set.
std::unique_ptr<Session> open_seamless(const Launch& launch, std::string& error, const std::atomic<bool>& abandoned);
// Entry point of `catui seamless-host`, the supervisor of an external program.
int seamless_host(int argc, char** argv);

}  // namespace catui
