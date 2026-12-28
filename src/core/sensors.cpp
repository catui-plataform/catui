#include "core/sensors.hpp"

#include <SDL3/SDL_loadso.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/platform.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#elif defined(__linux__)
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#endif

namespace catui {

const Reading& Reading::made_up() {
    static const Reading r = [] {
        Reading m;
        m.serial = 1;
        m.gpu = 87, m.gpu_temp = 64, m.gpu_mhz = 1340, m.gpu_watts = 118, m.vram = 3.2f, m.vram_total = 8, m.fan = 1450;
        m.cpu = 34, m.cpu_temp = 58, m.cpu_mhz = 4200, m.threads = {82, 41, 23, 12, 55, 30, 18, 9}, m.ram = 11.4f, m.ram_total = 31.9f;
        m.game_cpu = 21, m.game_ram = 1.8f;
        return m;
    }();
    return r;
}

namespace {

#if defined(_WIN32) || defined(__linux__)
// NVIDIA's own library (NVML), if the driver is installed. On Linux it has nothing in /sys.
class Nvidia {
public:
    ~Nvidia() {
        if (device_) call<int (*)()>("nvmlShutdown")();
        if (library_) SDL_UnloadObject(library_);
    }
    bool open() {
#ifdef _WIN32
        library_ = SDL_LoadObject("nvml.dll");
#else
        library_ = SDL_LoadObject("libnvidia-ml.so.1");
#endif
        if (!library_) return false;
        const auto init = call<int (*)()>("nvmlInit_v2"), stop = call<int (*)()>("nvmlShutdown");
        const auto get = call<int (*)(unsigned, void**)>("nvmlDeviceGetHandleByIndex_v2");
        if (!init || !stop || !get || init() != 0) return false;
        if (get(0, &device_) != 0) return device_ = nullptr, stop(), false;
        return true;
    }
    void read(Reading& r) const {
        struct { unsigned gpu, memory; } use{};
        struct { unsigned long long total, free, used; } memory{};
        unsigned v = 0;
        if (ask("nvmlDeviceGetUtilizationRates", &use)) r.gpu = float(use.gpu);
        if (ask("nvmlDeviceGetMemoryInfo", &memory)) r.vram = float(double(memory.used) / kGiB), r.vram_total = float(double(memory.total) / kGiB);
        if (ask("nvmlDeviceGetPowerUsage", &v)) r.gpu_watts = float(v) / 1000;
        if (ask("nvmlDeviceGetFanSpeed", &v)) r.fan = float(v), r.fan_percent = true;
        if (ask("nvmlDeviceGetTemperature", 0, &v)) r.gpu_temp = float(v);
        if (ask("nvmlDeviceGetClockInfo", 0, &v)) r.gpu_mhz = float(v);
    }
    static constexpr double kGiB = 1024.0 * 1024 * 1024;

private:
    template <class F>
    F call(const char* name) const { return reinterpret_cast<F>(SDL_LoadFunction(library_, name)); }
    bool ask(const char* name, void* out) const {
        const auto f = call<int (*)(void*, void*)>(name);
        return f && f(device_, out) == 0;
    }
    bool ask(const char* name, int which, unsigned* out) const {
        const auto f = call<int (*)(void*, int, unsigned*)>(name);
        return f && f(device_, which, out) == 0;
    }
    SDL_SharedObject* library_ = nullptr;
    void* device_ = nullptr;
};
#endif

#ifdef __linux__
// Files in /proc and /sys don't report their real size, so read until EOF.
std::string read_live(const fs::path& file) {
    std::string out;
    if (const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC); fd >= 0) {
        char part[4096];
        for (ssize_t n; (n = ::read(fd, part, sizeof part)) > 0;) out.append(part, size_t(n));
        close(fd);
    }
    return out;
}
float number_in(const fs::path& file, float unit = 1) {
    if (file.empty()) return kUnknown;
    const std::string text = read_live(file);
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    return end == text.c_str() ? kUnknown : float(v / double(unit));
}
fs::path if_there(const fs::path& file) {
    std::error_code ec;
    return fs::exists(file, ec) ? file : fs::path{};
}
std::vector<fs::path> inside(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    std::sort(out.begin(), out.end());
    return out;
}

class Computer {
public:
    Computer() {
        nvidia_ = nvidia_card_.open();
        if (!nvidia_) find_card();
        for (const fs::path& h : inside("/sys/class/hwmon")) {
            const std::string name = read_live(h / "name");
            for (const char* of_cpu : {"coretemp", "k10temp", "zenpower", "cpu_thermal"})
                if (name.rfind(of_cpu, 0) == 0 && cpu_temp_.empty()) cpu_temp_ = if_there(h / "temp1_input");
        }
        find_zones();
        for (int i = 0; i < int(sysconf(_SC_NPROCESSORS_CONF)); ++i)
            if (fs::path f = if_there("/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpufreq/scaling_cur_freq"); !f.empty()) clocks_.push_back(f);
    }

    void read(Reading& r, const std::vector<int>& game) {
        if (nvidia_) nvidia_card_.read(r);
        else {
            constexpr float gib = float(Nvidia::kGiB);
            r.gpu = number_in(busy_), r.gpu_temp = number_in(temp_, 1000), r.gpu_watts = number_in(power_, 1e6f), r.fan = number_in(fan_);
            r.gpu_mhz = number_in(clock_, clock_unit_), r.vram = number_in(vram_, gib), r.vram_total = number_in(vram_total_, gib);
        }
        r.cpu_temp = number_in(cpu_temp_, 1000);
        for (const fs::path& f : clocks_)
            if (const float mhz = number_in(f, 1000); known(mhz) && !(r.cpu_mhz >= mhz)) r.cpu_mhz = mhz;
        read_memory(r);
        const double passed = read_processor(r);
        read_game(r, game, passed);
    }

private:
    // Picks the GPU with the most dedicated memory. AMD exposes everything, Intel only its clock
    // and a few sensors.
    void find_card() {
        float most = -1;
        for (const fs::path& card : inside("/sys/class/drm")) {
            const std::string name = card.filename().string();
            if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos) continue;
            const fs::path device = card / "device";
            const float memory = number_in(device / "mem_info_vram_total");
            if (known(most) && most >= (known(memory) ? memory : 0)) continue;
            most = known(memory) ? memory : 0;
            busy_ = if_there(device / "gpu_busy_percent"), vram_ = if_there(device / "mem_info_vram_used"), vram_total_ = if_there(device / "mem_info_vram_total");
            temp_ = power_ = fan_ = clock_ = fs::path();
            for (const fs::path& h : inside(device / "hwmon")) {
                temp_ = if_there(h / "temp1_input"), fan_ = if_there(h / "fan1_input"), clock_ = if_there(h / "freq1_input"), clock_unit_ = 1e6f;
                power_ = if_there(h / "power1_average");
                if (power_.empty()) power_ = if_there(h / "power1_input");
            }
            if (clock_.empty()) clock_ = if_there(card / "gt_act_freq_mhz"), clock_unit_ = 1;
            if (clock_.empty()) clock_ = if_there(device / "tile0/gt0/freq0/act_freq"), clock_unit_ = 1;
        }
    }

    // Android devices and ARM boards have thermal zones instead of hwmon.
    void find_zones() {
        for (const fs::path& zone : inside("/sys/class/thermal")) {
            const std::string type = read_live(zone / "type");
            if (cpu_temp_.empty() && type.find("cpu") != std::string::npos) cpu_temp_ = if_there(zone / "temp");
            if (!nvidia_ && temp_.empty() && type.find("gpu") != std::string::npos) temp_ = if_there(zone / "temp");
        }
    }

    static void read_memory(Reading& r) {
        const std::string text = read_live("/proc/meminfo");
        auto kib = [&](const char* key) {
            const size_t at = text.find(key);
            return at == std::string::npos ? 0.0 : std::strtod(text.c_str() + at + std::strlen(key), nullptr);
        };
        const double total = kib("MemTotal:"), left = kib("MemAvailable:");
        if (total > 0) r.ram_total = float(total / 1048576), r.ram = float((total - left) / 1048576);
    }

    // Usage since the last reading. Returns the total number of ticks elapsed.
    double read_processor(Reading& r) {
        const std::string text = read_live("/proc/stat");
        std::vector<Ticks> now;
        for (const char* at = text.c_str(); std::strncmp(at, "cpu", 3) == 0;) {
            const char* end = std::strchr(at, '\n');
            if (!end) break;
            at = std::strchr(at, ' ');
            Ticks t;
            for (int i = 0; i < 8; ++i) {  // user nice system idle iowait irq softirq steal
                char* next = nullptr;
                const double v = std::strtod(at, &next);
                at = next, t.all += v;
                if (i == 3 || i == 4) t.idle += v;
            }
            now.push_back(t);
            at = end + 1;
        }
        double passed = 0;
        if (now.size() == ticks_.size())
            for (size_t i = 0; i < now.size(); ++i) {
                const double all = now[i].all - ticks_[i].all, idle = now[i].idle - ticks_[i].idle;
                const float percent = all > 0 ? std::clamp(float(100 * (all - idle) / all), 0.f, 100.f) : 0.f;
                if (i) r.threads.push_back(percent);
                else r.cpu = percent, passed = all;
            }
        // Most Android devices don't let apps read /proc/stat. The usage of the game still works.
        if (now.empty()) {
            const auto time = std::chrono::steady_clock::now();
            if (read_at_ != std::chrono::steady_clock::time_point{})
                passed = std::chrono::duration<double>(time - read_at_).count() * double(sysconf(_SC_CLK_TCK)) * double(sysconf(_SC_NPROCESSORS_CONF));
            read_at_ = time;
        }
        ticks_ = std::move(now);
        return passed;
    }

    void read_game(Reading& r, const std::vector<int>& game, double passed) {
        std::map<int, double> now;
        double used = 0, pages = 0;
        for (int pid : game) {
            const std::string at = "/proc/" + std::to_string(pid), stat = read_live(at + "/stat"), memory = read_live(at + "/statm");
            const size_t name = stat.rfind(')');
            if (name == std::string::npos) continue;
            double ticks = 0;
            const char* p = stat.c_str() + name + 1;
            for (int field = 3; *p && field <= 15; ++field) {
                while (*p == ' ') ++p;
                if (field >= 14) ticks += std::strtod(p, nullptr);
                while (*p && *p != ' ') ++p;
            }
            now[pid] = ticks;
            if (const auto was = spent_.find(pid); was != spent_.end()) used += std::max(0.0, ticks - was->second);
            // size resident shared. Subtract shared memory so it's not counted twice.
            char* rest = nullptr;
            std::strtod(memory.c_str(), &rest);
            const double resident = std::strtod(rest, &rest), shared = std::strtod(rest, &rest);
            pages += std::max(0.0, resident - shared);
        }
        if (!now.empty()) r.game_ram = float(pages * double(sysconf(_SC_PAGESIZE)) / Nvidia::kGiB);
        if (!now.empty() && !spent_.empty() && passed > 0) r.game_cpu = std::clamp(float(100 * used / passed), 0.f, 100.f);
        spent_ = std::move(now);
    }

    struct Ticks { double all = 0, idle = 0; };
    std::vector<Ticks> ticks_;
    std::chrono::steady_clock::time_point read_at_;  // Only used without /proc/stat.
    std::map<int, double> spent_;
    Nvidia nvidia_card_;
    bool nvidia_ = false;
    fs::path busy_, temp_, power_, fan_, clock_, vram_, vram_total_, cpu_temp_;
    float clock_unit_ = 1;
    std::vector<fs::path> clocks_;
};
#elif defined(_WIN32)
// Counters of Windows, as in the Task Manager. A path has a * where there are several of a thing.
class Counters {
public:
    Counters() { if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) query_ = nullptr; }
    ~Counters() { if (query_) PdhCloseQuery(query_); }
    Counters(const Counters&) = delete;
    PDH_HCOUNTER add(const std::wstring& path) {
        PDH_HCOUNTER out = nullptr;
        return query_ && PdhAddEnglishCounterW(query_, path.c_str(), 0, &out) == ERROR_SUCCESS ? out : nullptr;
    }
    void collect() { if (query_) PdhCollectQueryData(query_); }
    // Calls use(name, value) for each one. Returns false if there is none.
    template <class F> bool each(PDH_HCOUNTER counter, F use) {
        constexpr DWORD kind = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
        DWORD size = 0, n = 0;
        if (!counter || PdhGetFormattedCounterArrayW(counter, kind, &size, &n, nullptr) != PDH_STATUS(PDH_MORE_DATA)) return false;
        room_.resize(size / sizeof(PDH_FMT_COUNTERVALUE_ITEM_W) + 1);
        if (PdhGetFormattedCounterArrayW(counter, kind, &size, &n, room_.data()) != ERROR_SUCCESS) return false;
        for (DWORD i = 0; i < n; ++i) use(room_[i].szName, room_[i].FmtValue.doubleValue);
        return n > 0;
    }

private:
    PDH_HQUERY query_ = nullptr;
    std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> room_;
};

// AMD's own library (ADL), part of the driver: the clock and the power, which Windows doesn't tell.
// Its use of the card is that of an instant, so the average of Windows is better.
class Amd {
public:
    ~Amd() {
        if (context_) call<int (*)(void*)>("ADL2_Main_Control_Destroy")(context_);
        if (library_) SDL_UnloadObject(library_);
    }
    bool open() {
        library_ = SDL_LoadObject("atiadlxx.dll");
        if (!library_) return false;
        const auto start = call<int (*)(void*(__stdcall*)(int), int, void**)>("ADL2_Main_Control_Create");
        const auto count = call<int (*)(void*, int*)>("ADL2_Adapter_NumberOfAdapters_Get");
        const auto active = call<int (*)(void*, int, int*)>("ADL2_Adapter_Active_Get");
        if (!start || !count || !active || !call<int (*)(void*)>("ADL2_Main_Control_Destroy")) return false;
        if (start([](int size) { return std::malloc(size_t(size)); }, 1, &context_) != 0) return context_ = nullptr, false;
        int n = 0;
        if (count(context_, &n) != 0) return false;
        for (int i = 0; i < n && card_ < 0; ++i)
            if (int on = 0; active(context_, i, &on) == 0 && on) card_ = i;
        return card_ >= 0;
    }
    void read(Reading& r) const {
        // Cards since Vega. The numbers are those of ADL_PMLOG_SENSORS.
        struct { int size = 0; struct { int known, value; } all[256] = {}; int more[64] = {}; } log;
        const auto recent = call<int (*)(void*, int, void*)>("ADL2_New_QueryPMLogData_Get");
        if (recent && recent(context_, card_, &log) == 0) {
            const auto take = [&](int which, float& into) { if (log.all[which].known) into = float(log.all[which].value); };
            return take(1, r.gpu_mhz), take(8, r.gpu_temp), take(14, r.fan), take(23, r.gpu_watts);
        }
        // Polaris. Clocks in 10 kHz, power in 1/256 W.
        int state[64] = {}, watts = 0;
        const auto now = call<int (*)(void*, int, void*)>("ADL2_OverdriveN_PerformanceStatus_Get");
        if (now && now(context_, card_, state) == 0) r.gpu_mhz = float(state[0]) / 100;
        const auto power = call<int (*)(void*, int, int, int*)>("ADL2_Overdrive6_CurrentPower_Get");
        if (power && power(context_, card_, 0, &watts) == 0) r.gpu_watts = float(watts) / 256;
    }

private:
    template <class F>
    F call(const char* name) const { return reinterpret_cast<F>(SDL_LoadFunction(library_, name)); }
    SDL_SharedObject* library_ = nullptr;
    void* context_ = nullptr;
    int card_ = -1;
};

// The graphics card with the most memory of its own. What Windows knows of any of them, then what
// its driver adds.
class Card {
public:
    explicit Card(Counters& counters) : counters_(counters) {
        Microsoft::WRL::ComPtr<IDXGIFactory1> all;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), &all))) return;
        DXGI_ADAPTER_DESC1 best{};
        Microsoft::WRL::ComPtr<IDXGIAdapter1> one;
        for (UINT i = 0; all->EnumAdapters1(i, one.ReleaseAndGetAddressOf()) == S_OK; ++i)
            if (DXGI_ADAPTER_DESC1 d{}; SUCCEEDED(one->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && (!best.VendorId || d.DedicatedVideoMemory > best.DedicatedVideoMemory)) best = d;
        if (!best.VendorId) return;
        total_ = double(best.DedicatedVideoMemory);
        wchar_t name[64];
        swprintf(name, 64, L"luid_0x%08lX_0x%08lX", (unsigned long)best.AdapterLuid.HighPart, (unsigned long)best.AdapterLuid.LowPart);
        use_ = counters.add(L"\\GPU Engine(*" + std::wstring(name) + L"*engtype_3D)\\Utilization Percentage");
        memory_ = counters.add(L"\\GPU Adapter Memory(" + std::wstring(name) + L"*)\\Dedicated Usage");
        const HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
        struct { LUID id; UINT handle; } open{best.AdapterLuid, 0};
        const auto take = reinterpret_cast<LONG(WINAPI*)(void*)>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid")));
        query_ = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo")));
        if (take && query_ && take(&open) == 0) handle_ = open.handle;
        nvidia_ = best.VendorId == 0x10de && of_nvidia_.open();
        amd_ = best.VendorId == 0x1002 && of_amd_.open();
    }
    ~Card() {
        const auto close = reinterpret_cast<LONG(WINAPI*)(const UINT*)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTCloseAdapter")));
        if (handle_ && close) close(&handle_);
    }
    Card(const Card&) = delete;
    void read(Reading& r) {
        constexpr double gib = 1024.0 * 1024 * 1024;
        double used = 0;  // By each process.
        if (counters_.each(use_, [&](const wchar_t*, double v) { used += v; })) r.gpu = std::clamp(float(used), 0.f, 100.f);
        if (counters_.each(memory_, [&](const wchar_t*, double v) { r.vram = float(v / gib); }) && total_ > 0) r.vram_total = float(total_ / gib);
        // D3DKMT_ADAPTER_PERFDATA and D3DKMT_NODE_PERFDATA (d3dkmthk.h): 0 for what the driver doesn't tell.
        struct { UINT adapter; uint64_t clocks[5]; UINT fan, power, temperature; BYTE state; } now{};
        struct { UINT node, adapter; uint64_t clock, most[2]; UINT volts[3]; uint64_t changes; } engine{};
        if (ask(62, &now, sizeof now)) {
            if (now.temperature) r.gpu_temp = float(now.temperature) / 10;
            fan_ = fan_ || now.fan;  // Many stand still when cool, so 0 says something only after it turned.
            if (fan_) r.fan = float(now.fan);
        }
        if (ask(61, &engine, sizeof engine) && engine.clock > 1'000'000) r.gpu_mhz = float(double(engine.clock) / 1e6);
        if (nvidia_) of_nvidia_.read(r);
        if (amd_) of_amd_.read(r);
    }

private:
    struct Question { UINT handle; int type; void* data; UINT size; };
    using Query = LONG(WINAPI*)(const Question*);
    bool ask(int type, void* into, UINT size) const {
        const Question q{handle_, type, into, size};
        return handle_ && query_(&q) == 0;
    }
    Counters& counters_;
    PDH_HCOUNTER use_ = nullptr, memory_ = nullptr;
    double total_ = 0;
    Query query_ = nullptr;
    UINT handle_ = 0;
    Nvidia of_nvidia_;
    Amd of_amd_;
    bool nvidia_ = false, amd_ = false, fan_ = false;
};

class Computer {  // Windows tells no program the temperature of the processor: it takes a driver.
public:
    void read(Reading& r, const std::vector<int>& game) {
        constexpr double gib = 1024.0 * 1024 * 1024;
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof memory;
        if (GlobalMemoryStatusEx(&memory)) r.ram_total = float(double(memory.ullTotalPhys) / gib), r.ram = float(double(memory.ullTotalPhys - memory.ullAvailPhys) / gib);
        const double passed = read_processor(r);
        counters_.collect(), card_.read(r);
        // The usual clock of each thread, and how far from it each is.
        std::map<std::wstring, double> usual;
        counters_.each(usual_, [&](const wchar_t* name, double v) { usual[name] = v; });
        counters_.each(speed_, [&](const wchar_t* name, double v) {
            const float mhz = float(usual[name] * v / 100);
            if (mhz > 0 && (!known(r.cpu_mhz) || mhz > r.cpu_mhz)) r.cpu_mhz = mhz;
        });
        std::map<int, double> now;
        double used = 0, bytes = 0;
        for (const int pid : game) {
            const HANDLE one = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
            if (!one) continue;
            FILETIME made, ended, kernel, user;
            PROCESS_MEMORY_COUNTERS_EX its{};
            if (GetProcessTimes(one, &made, &ended, &kernel, &user)) {
                now[pid] = ticks(kernel) + ticks(user);
                if (const auto was = spent_.find(pid); was != spent_.end()) used += std::max(0.0, now[pid] - was->second);
            }
            if (K32GetProcessMemoryInfo(one, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&its), sizeof its)) bytes += double(its.PrivateUsage);
            CloseHandle(one);
        }
        if (!now.empty()) r.game_ram = float(bytes / gib);
        if (!now.empty() && !spent_.empty() && passed > 0) r.game_cpu = std::clamp(float(100 * used / passed), 0.f, 100.f);
        spent_ = std::move(now);
    }

private:
    struct Thread { LARGE_INTEGER idle, kernel, user, dpc, interrupt; ULONG interrupts; };
    static double ticks(const FILETIME& t) { return double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); }
    // Usage since the last reading. Returns the total time elapsed.
    double read_processor(Reading& r) {
        using Ask = LONG(WINAPI*)(int, void*, ULONG, ULONG*);
        static const Ask ask = reinterpret_cast<Ask>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
        std::vector<Thread> now(64);
        ULONG size = 0;
        // 8 = SystemProcessorPerformanceInformation
        if (!ask || ask(8, now.data(), ULONG(now.size() * sizeof(Thread)), &size) < 0) return 0;
        now.resize(size / sizeof(Thread));
        double passed = 0, worked = 0;
        if (now.size() == threads_.size())
            for (size_t i = 0; i < now.size(); ++i) {
                const Thread &a = threads_[i], &b = now[i];
                const double all = double(b.kernel.QuadPart - a.kernel.QuadPart + b.user.QuadPart - a.user.QuadPart), work = all - double(b.idle.QuadPart - a.idle.QuadPart);
                r.threads.push_back(all > 0 ? std::clamp(float(100 * work / all), 0.f, 100.f) : 0.f);
                passed += all, worked += work;
            }
        if (passed > 0) r.cpu = std::clamp(float(100 * worked / passed), 0.f, 100.f);
        static_assert(sizeof(Thread) == 48);
        threads_ = std::move(now);
        return passed;
    }
    std::vector<Thread> threads_;
    std::map<int, double> spent_;
    Counters counters_;
    Card card_{counters_};
    PDH_HCOUNTER speed_ = counters_.add(L"\\Processor Information(*)\\% Processor Performance"), usual_ = counters_.add(L"\\Processor Information(*)\\Processor Frequency");
};
#else
class Computer {
public:
    void read(Reading&, const std::vector<int>&) {}
};
#endif

}  // namespace

struct Sensors::Reader {
    using Clock = std::chrono::steady_clock;
    static constexpr auto kEvery = std::chrono::milliseconds(500), kLeaves = std::chrono::milliseconds(3000);
    std::mutex lock;
    std::condition_variable wake;
    Reading last;
    Processes game;
    Clock::time_point asked = Clock::now();
    bool stop = false, gone = false;
    std::thread thread{[this] {
        Computer computer;
        std::vector<int> processes;
        for (int turn = 0;; ++turn) {
            std::unique_lock hold(lock);
            if (turn) wake.wait_for(hold, kEvery, [this] { return stop; });
            if (stop || Clock::now() - asked > kLeaves) return void(gone = true);
            const Processes who = game;
            hold.unlock();
            // Finding the processes means scanning all of /proc, so do it less often.
            if (turn % 4 == 0 || processes.empty()) processes = who ? who() : std::vector<int>{};
            Reading now;
            computer.read(now, processes);
            hold.lock();
            now.serial = last.serial + 1, last = std::move(now);
        }
    }};
    ~Reader() {
        { std::lock_guard hold(lock); stop = true; }
        wake.notify_all(), thread.join();
    }
};

Sensors::Sensors() = default;
Sensors::~Sensors() = default;

Reading Sensors::read(const Processes& game) {
    if (reader_) {
        std::unique_lock hold(reader_->lock);
        if (!reader_->gone) {
            reader_->asked = Reader::Clock::now(), reader_->game = game;
            return reader_->last;
        }
    }
    reader_.reset();
    reader_ = std::make_unique<Reader>();
    std::lock_guard hold(reader_->lock);
    reader_->game = game;
    return {};
}

}  // namespace catui
