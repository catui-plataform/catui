// Performance overlay with the frame rate, frame times and hardware usage, as a panel or a bar.
// Works with any type of session, since it only needs the frame times and `Sensors`. Configured in
// the settings and in the panel of the game (`Stats`).
#pragma once
#include <bitset>
#include <string>
#include <vector>

#include "core/sensors.hpp"
#include "gfx/canvas.hpp"
#include "gfx/frame_gen.hpp"

namespace catui {

class App;

// In display order. For a new one, also update stat_names() and rows() in stats.cpp.
enum class Stat { Fps, Lossless, Lows, FrameTime, Graph, Work, Picture, GpuUse, GpuTemp, GpuClock, GpuPower, GpuFan, Vram, CpuUse, CpuTemp, CpuClock, CpuThreads, Ram, Game, Played, Clock, Count };
using StatSet = std::bitset<size_t(Stat::Count)>;
struct StatName {
    const char *id, *pt, *en, *about_pt, *about_en;
    int part;  // Index into stat_parts().
};
const StatName& name_of(Stat s);
struct StatPart { const char *pt, *en; };
const std::vector<StatPart>& stat_parts();
// True if this computer supports it, or if there is no reading yet.
bool answers(const Reading& r, Stat s);

struct Stats {
    static constexpr int kPlaces = 8, kLevels = 3;
    bool on = false, bar = false;
    int place = 4;  // Index for stats_place(). Defaults to the bottom right.
    float back = 1;
    StatSet shown = level(1);
    static StatSet level(int which);  // 0 basic, 1 detailed, 2 everything.
    int level() const;  // Returns kLevels for a custom selection.
};
struct StatsPlace { const char* id; int x, y; };  // -1 is left or top, 0 center, 1 right or bottom.
const StatsPlace& stats_place(int place);
std::string stats_place_name(int place);
std::string stats_level_name(int level);

// Ring buffer with the duration of each frame, in seconds.
class FrameTimes {
public:
    void add(float seconds);
    size_t size() const { return times_.size(); }
    float ago(size_t n) const { return times_[(next_ + times_.size() - 1 - n) % times_.size()]; }
    float fps() const;
    // Average frame rate of the slowest `share` of frames, like 0.01 for the 1% low.
    float low(float share) const;
    uint64_t added() const { return added_; }

private:
    static constexpr size_t kMost = 4096;
    std::vector<float> times_;
    size_t next_ = 0;
    uint64_t added_ = 0;
};

class StatsPanel {
public:
    struct Of {  // Values provided by the game.
        int width = 0, height = 0;
        float work = kUnknown;  // Time in ms to run a frame. Unknown for external programs.
        double played = 0;
        FrameGenState made{};
    };
    FrameTimes frames;
    // Cached between sensor readings. Only the graph is updated on every frame.
    Rect draw(App& app, Canvas& c, const Reading& now, const Of& of);  // Returns its place.
    // Draws only the panel, for the settings. Returns its size.
    Rect draw_at(App& app, Canvas& c, const Reading& now, const Of& of, int x, int y, int width);

private:
    void ready(App& app, const Reading& now, const Of& of, int width);
    void put(App& app, Canvas& c, int x, int y);
    void make(App& app, const Reading& now, const Of& of, int width);
    void draw_graph(App& app, Canvas& c, const Rect& r) const;
    std::vector<int> key_;
    double made_ = -1;
    Image whole_;
    int w_ = 0, h_ = 0;
    // The canvas below the panel, and the result. If the canvas didn't change, the result is copied
    // instead of blending again.
    Image under_, over_;
    Rect graph_;
};

}  // namespace catui
