// LSFG frame generation, using the shaders from the player's own copy of Lossless Scaling
// (Lossless.dll from Steam). Nothing from it is distributed with CATui. Works on the output of any
// game. It runs on Vulkan and shares images with the presenter's OpenGL context.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace catui {

struct FrameGenLook {
    bool on = false;
    // Generates enough frames to reach `target`. Otherwise uses `multiplier`.
    bool adaptive = false;
    int multiplier = 2;  // 2 to kMost
    int target = 0;  // Target frame rate in adaptive mode, 0 to use the refresh rate of the monitor.
    int flow = 100;  // Resolution used for motion estimation, in percent, from kFlowLeast to 100.
    // LSFG version, 4 or 3 (3.1). Falls back to the other one if it's missing (lossless_model).
    int model = 4;
    // Uses the lighter shaders of 3.1. Version 4 has none, so it estimates motion at half the
    // resolution.
    bool performance = false;
    // Frame rate limit for the game itself, 0 for none. Only for Windows games (Launch::refresh).
    int limit = 0;
    std::filesystem::path dll;  // Lossless.dll, empty to disable frame generation.
    static constexpr int kMost = 20, kFlowLeast = 25, kFlowStep = 5;
    bool operator==(const FrameGenLook&) const = default;
};

struct FrameGenState {
    enum Kind { Off, Starting, Working, Failed } kind = Off;
    float base = 0, shown = 0;  // Frames per second rendered by the game and shown on screen.
    float gpu_ms = 0;
    std::string error;
};

// Checks if the Vulkan shaders of a model are available: in Lossless.dll for 3.1, or lsfg-vk.dll
// next to it for 4. Older versions only have the Windows ones. The result is cached for each file.
bool lossless_has(const std::filesystem::path& dll, int model);
inline bool lossless_has_shaders(const std::filesystem::path& dll) { return lossless_has(dll, 3) || lossless_has(dll, 4); }
inline int lossless_model(const std::filesystem::path& dll, int wanted) { return lossless_has(dll, wanted) ? wanted : wanted == 4 ? 3 : 4; }

// Decides when each frame is shown. Output is delayed by one game frame, so there is always a next
// one to interpolate to.
class FrameGenPace {
public:
    void reset() { *this = {}; }
    void came(double at);
    // Position between the last two game frames to show now, from 0 to 1. Returns nullopt if
    // nothing changed.
    std::optional<float> next(double now, const FrameGenLook& look, double refresh);
    double last() const { return last_; }
    bool warm() const { return count_ >= 3; }

private:
    double before_ = 0, last_ = 0, interval_ = 0, shown_at_ = 0;
    int count_ = 0, step_ = -1;
    bool changed_ = false;  // A new frame arrived, but hasn't been used yet.
    float shown_ = -1;
};

// Shared images (RGBA8): two inputs, written alternately with the game's frames, and the generated
// outputs. Also exports file descriptors for the memory and semaphores. The caller takes ownership
// of them.
class FrameGen {
public:
    static constexpr int kInputs = 2, kFlights = 3;
    struct Shared {
        int fd = -1;
        uint64_t size = 0;
    };
    // Slow because it compiles shaders, so call it from a thread. uuid identifies the GPU used by
    // OpenGL. Returns nullptr and sets the error on failure.
    static std::unique_ptr<FrameGen> make(int width, int height, const FrameGenLook& look,
                                          const std::array<uint8_t, 16>& uuid, std::string& error);
    ~FrameGen();
    Shared input(int i);
    Shared output(int i);
    // Semaphore signaled by OpenGL when it's done writing the inputs and reading the outputs.
    int ready_fd(int flight);
    int done_fd(int flight);
    // Submits the work for one frame. If `fresh`, inputs[count % 2] has a new game frame. With a
    // phase, generates the frame at that position into outputs[flight]. Returns false if the
    // submission failed.
    bool run(int flight, uint64_t count, bool fresh, std::optional<float> phase);
    float gpu_ms() const;
    int width() const;
    int height() const;

private:
    struct Impl;
    explicit FrameGen(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace catui
