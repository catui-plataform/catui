// Closes the games the player left. Unloading a heavy core takes seconds, so it waits, paused, until the
// interface is back at rest, and then it's done in another thread if the core allows it.
#pragma once
#include <atomic>
#include <list>
#include <memory>
#include <thread>

#include "session/session.hpp"

namespace catui {

// Main thread only, except for the counter.
class Closings {
public:
    ~Closings() { finish(); }
    void add(std::unique_ptr<Session> session);
    void update();  // Call it every frame.
    void hurry() { hurried_ = true; }  // Another game waits to open.
    void finish();  // Closes all of them now, and waits for it.
    // How many are left. Only one game can be open, so the next one waits for 0.
    std::shared_ptr<const std::atomic<int>> left() const { return left_; }

private:
    struct One {
        std::unique_ptr<Session> session;
        uint64_t since = 0;
        std::thread thread;
        std::atomic<bool> unloaded = false;
    };
    bool advance(One& one, bool now);  // True once it's closed.
    std::list<One> all_;
    bool hurried_ = false;
    std::shared_ptr<std::atomic<int>> left_ = std::make_shared<std::atomic<int>>(0);
};

}  // namespace catui
