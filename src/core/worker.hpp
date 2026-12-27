#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace catui {

// runs jobs in order on its own thread
class Worker {
public:
    Worker() = default;
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    ~Worker() { stop(); }
    void add(std::function<void()> job);
    void wait();
    void stop();  // drops the jobs not started

private:
    void run();
    std::mutex lock_;
    std::condition_variable wake_, idle_;
    std::deque<std::function<void()>> jobs_;
    bool busy_ = false, stop_ = false;
    std::thread thread_;
};

}  // namespace catui
