// Time played and last time each game was played, per profile (played.json).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "library/saves.hpp"

namespace catui {

struct Played {
    int64_t seconds = 0;
    int64_t last = 0;  // Unix time. 0 if never played.
};

class PlayLog {
public:
    // Includes what Steam knows about its own games.
    Played of(const Game& game);
    void add(const fs::path& game, double seconds);
    // For games that run in another app (Android). back() counts the time since left(), even if CATui was
    // closed in between. opened is false if that app never appeared.
    void left(const fs::path& game);
    void back(bool opened = true);
    // Games played before this log existed get the date of their saves, once per profile.
    bool wants_saves();
    void take_saves(const std::vector<GameSaves>& saves);
    void set_steam(const std::vector<SteamGame>& games);
    unsigned changes() const { return changes_; }
    void forget() { from_.clear(); }  // Reloads it, after deleting a profile.

private:
    void load();
    void save() const;
    fs::path from_;
    std::map<std::string, Played> games_;
    std::map<int64_t, Played> steam_;
    std::string away_;
    int64_t away_since_ = 0;
    bool saves_read_ = false;
    unsigned changes_ = 0;
};

}  // namespace catui
