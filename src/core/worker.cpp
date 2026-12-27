#include "core/worker.hpp"

#include <utility>

namespace catui {

void Worker::add(std::function<void()> job) {
    const std::lock_guard hold(lock_);
    if (stop_) return;
    jobs_.push_back(std::move(job));
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    wake_.notify_one();
}

void Worker::wait() {
    std::unique_lock hold(lock_);
    idle_.wait(hold, [&] { return jobs_.empty() && !busy_; });
}

void Worker::stop() {
    {
        const std::lock_guard hold(lock_);
        stop_ = true, jobs_.clear();
    }
    wake_.notify_one();
    if (thread_.joinable()) thread_.join();
}

void Worker::run() {
    std::unique_lock hold(lock_);
    for (;;) {
        wake_.wait(hold, [&] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        std::function<void()> job = std::move(jobs_.front());
        jobs_.pop_front(), busy_ = true;
        hold.unlock();
        job(), job = nullptr;
        hold.lock();
        busy_ = false;
        if (jobs_.empty()) idle_.notify_all();
    }
}

}  // namespace catui
