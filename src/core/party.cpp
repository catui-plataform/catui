#include "core/party.hpp"

#include <algorithm>

namespace catui {

Friend* Party::find(const std::string& id) {
    const auto it = std::find_if(friends_.begin(), friends_.end(), [&](const Friend& f) { return f.id == id; });
    return it == friends_.end() ? nullptr : &*it;
}

bool Party::join(Friend f) {
    if (full() || find(f.id)) return false;
    friends_.push_back(std::move(f));
    return number(), true;
}

void Party::number() {
    mine = leader.empty() ? 0 : std::min(count(), 2) - 1;
    int next = 0;
    for (Friend& f : friends_) {
        if (next == mine) ++next;
        f.seat = next++;
    }
}

bool Party::leave(const std::string& id) {
    const bool was = std::erase_if(friends_, [&](const Friend& f) { return f.id == id; }) > 0;
    return number(), was;
}

void Party::hear(Said s) {
    if (!s.mine && !s.news) ++unread_[s.with];
    s.id = ++ids_, s.song = Tune::from(s.text, &s.words);
    chat_.push_back(std::move(s));
    if (chat_.size() > kKept) chat_.erase(chat_.begin());
}

void Party::clear() {
    friends_.clear(), unread_.erase(""), setup = {}, leader.clear(), mine = 0;
    std::erase_if(chat_, [](const Said& s) { return s.with.empty(); });
}

int Party::unread() const {
    int n = 0;
    for (const auto& [with, count] : unread_) n += count;
    return n;
}

int Party::unread(const std::string& with) const {
    const auto it = unread_.find(with);
    return it == unread_.end() ? 0 : it->second;
}

const std::string* Party::newest_unread() const {
    const auto it = std::find_if(chat_.rbegin(), chat_.rend(), [&](const Said& s) { return unread(s.with) > 0; });
    return it == chat_.rend() ? nullptr : &it->with;
}

Friend made_up_friend(int n) {
    static const Friend all[] = {
        {"luna", "Luna", {1, 1, 1, 3, 1}, 420}, {"pipoca", "Pipoca", {2, 3, 0, 1, 2}, 90}, {"nina", "Nina", {3, 2, 2, 5, 0}, 1350},
        {"tom", "Tom", {4, 4, 1, 2, 3}, 230}, {"mel", "Mel", {0, 5, 0, 4, 1}, 700}, {"gael", "Gael", {5, 0, 2, 6, 2}, 40},
    };
    constexpr int count = int(std::size(all));
    return all[size_t(((n % count) + count) % count)];
}

}  // namespace catui
