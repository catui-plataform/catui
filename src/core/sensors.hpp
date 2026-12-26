// Hardware monitoring: GPU, CPU, memory and how much of them the game uses. Some GPU sensors are
// slow to read, so a thread polls them twice per second. It only runs while something calls read().
#pragma once
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace catui {

inline constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();
inline bool known(float v) { return !std::isnan(v); }

struct Reading {
    int serial = 0;  // Incremented on every reading. 0 if there is none yet.
    float gpu = kUnknown, gpu_temp = kUnknown, gpu_mhz = kUnknown, gpu_watts = kUnknown;
    float vram = kUnknown, vram_total = kUnknown;  // GiB
    float fan = kUnknown;
    bool fan_percent = false;
    float cpu = kUnknown, cpu_temp = kUnknown, cpu_mhz = kUnknown;  // cpu_mhz is the fastest thread.
    std::vector<float> threads;  // Usage of each thread, in percent.
    float ram = kUnknown, ram_total = kUnknown;  // GiB
    // Percent of the whole CPU, and GiB of private memory.
    float game_cpu = kUnknown, game_ram = kUnknown;
    static const Reading& made_up();  // Fixed values, used when rendering without a window.
};

class Sensors {
public:
    // Returns the PIDs of the game (Session::processes). Called from the sensor thread.
    using Processes = std::function<std::vector<int>()>;
    Sensors();
    ~Sensors();
    // Returns the last reading and keeps the thread running.
    Reading read(const Processes& game = nullptr);

private:
    struct Reader;
    std::unique_ptr<Reader> reader_;
};

}  // namespace catui
