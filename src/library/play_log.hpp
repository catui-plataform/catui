// Time played and last time each game was played, per profile (played.json). With an account, also what was
// played on the other devices (ui/account_sync).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "library/saves.hpp"

namespace catui {

struct Played {
    int64_t seconds = 0;
    int64_t last = 0;  // Unix time. 0 if never played.
};

class PlayLog {
public:
    // Includes the other devices, and what Steam knows about its own games.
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
    // For the account: {"<console>/<game>": {"<device>": [seconds, last]}}. Each device only changes its own
    // numbers, so two of them never have to agree. Without PC games, whose names say little.
    Json shared(const Library& library, const Json& theirs);
    void take(const Json& all);  // What the account has.
    void forget() { from_.clear(); }  // Reloads it, after deleting a profile.

private:
    void load();
    void save() const;
    fs::path from_;
    std::map<std::string, Played> games_;
    std::map<std::string, Played> others_;  // Of the other devices, by game_ref.
    std::string device_;  // Random, only to tell them apart.
    std::map<int64_t, Played> steam_;
    std::string away_;
    int64_t away_since_ = 0;
    int saves_read_ = 0;  // kSavesRead once it was done.
    unsigned changes_ = 0;
};

}  // namespace catui
