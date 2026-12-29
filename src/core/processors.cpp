#include "core/processors.hpp"

#if defined(__linux__)
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#endif

namespace catui {

#if defined(__linux__)
void Processors::begin() {
    give_back();
    ours_ = {gettid()};
    std::error_code ec;
    for (std::filesystem::directory_iterator it("/proc/self/task", ec), end; !ec && it != end; it.increment(ec))
        if (const pid_t id = std::atoi(it->path().filename().c_str()); id > 0 && id != ours_[0]) ours_.push_back(id);
    next_ = 0;
}

void Processors::use_all(double now) {
    if (ours_.empty()) return;
    cpu_set_t all;
    CPU_ZERO(&all);
    for (int i = 0; i < CPU_SETSIZE; ++i) CPU_SET(i, &all);
    // The emulator moves them again now and then, and the one that draws can't wait.
    const bool every = now >= next_;
    if (every) next_ = now + 0.25;
    for (size_t i = 0; i < (every ? ours_.size() : 1); ++i) {
        cpu_set_t was, is;
        // Always set: the ones in use also change with the load, so what is read says little.
        if (sched_getaffinity(ours_[i], sizeof was, &was) != 0 || sched_setaffinity(ours_[i], sizeof all, &all) != 0 || sched_getaffinity(ours_[i], sizeof is, &is) != 0) continue;
        if (!CPU_EQUAL(&was, &is)) moved_.emplace(ours_[i], was);
    }
}

void Processors::give_back() {
    for (const auto& [id, chosen] : moved_) sched_setaffinity(id, sizeof chosen, &chosen);
    moved_.clear(), next_ = 0;
}
#else
void Processors::begin() {}
void Processors::use_all(double) {}
void Processors::give_back() {}
#endif

}  // namespace catui
