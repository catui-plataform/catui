#include "session/closings.hpp"

#include <SDL3/SDL_timer.h>

#include "core/platform.hpp"

namespace catui {

static constexpr uint64_t kRest = 700;  // In ms, longer than the transition to the next screen.

void Closings::add(std::unique_ptr<Session> session) {
    if (!session) return;
    if (!session->can_wait()) return;  // Closed here.
    session->flush(), session->pause(true);
    One& one = all_.emplace_back();
    one.session = std::move(session), one.since = SDL_GetTicks(), ++*left_;
}

bool Closings::advance(One& one, bool now) {
    if (!one.thread.joinable()) {
        if (!now && SDL_GetTicks() - one.since < kRest) return false;
        if (!one.session->detach()) return one.session.reset(), true;
        one.since = SDL_GetTicks();
        one.thread = std::thread([&one] { one.session->unload(), one.unloaded = true; });
    }
    if (!one.unloaded) return false;
    one.thread.join(), one.session.reset();
    log("the game closed in %d ms", int(SDL_GetTicks() - one.since));
    return true;
}

void Closings::update() {
    std::erase_if(all_, [&](One& one) { return advance(one, hurried_) && (--*left_, true); });
    if (all_.empty()) hurried_ = false;
}

void Closings::finish() {
    for (hurried_ = true; update(), !all_.empty(); hurried_ = true) SDL_Delay(1);
}

}  // namespace catui
