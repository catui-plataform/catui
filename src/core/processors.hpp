// Some emulators move every other thread of the process to the slow processors, to leave the fast
// ones to the game, and don't undo it when paused. This gives them back to our threads while the
// interface is what the player sees.
#pragma once
#include <map>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#endif

namespace catui {

class Processors {
public:
    void begin();  // Call it before opening a game: the threads that exist now are ours.
    void use_all(double now);  // Every frame. Checks again from time to time.
    void give_back();  // The game is in front again.

private:
#if defined(__linux__)
    std::vector<pid_t> ours_;
    std::map<pid_t, cpu_set_t> moved_;  // What the emulator chose.
#endif
    double next_ = 0;
};

}  // namespace catui
