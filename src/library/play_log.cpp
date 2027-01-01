#include "library/play_log.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/kept.hpp"
#include "core/profiles.hpp"

namespace catui {

// we can't see when the other app was closed, so longer than this was probably a phone left aside
static constexpr int64_t kLongestAway = 6 * 3600;

static fs::path log_file() { return profile_config_dir() / "played.json"; }

void PlayLog::load() {
    if (from_ == profile_config_dir()) return;
    from_ = profile_config_dir(), games_.clear(), ++changes_;
    const Json j = read_kept(log_file());
    for (const auto& [game, p] : j["games"].obj()) games_[game] = {std::max<int64_t>(0, p["seconds"].as_int()), std::max<int64_t>(0, p["last"].as_int())};
    away_ = j["away"]["game"].str_or(""), away_since_ = j["away"]["since"].as_int();
    saves_read_ = j["saves_read"].as_bool(false);
}

void PlayLog::save() const {
    Json j = Json::object();
    j["saves_read"] = saves_read_;
    if (!away_.empty()) j["away"] = Json(Json::Object{{"game", away_}, {"since", away_since_}});
    j["games"] = Json::object();
    for (const auto& [game, p] : games_) j["games"][game] = Json(Json::Object{{"seconds", p.seconds}, {"last", p.last}});
    write_kept(log_file(), j);
}

Played PlayLog::of(const Game& game) {
    load();
    Played out;
    if (const auto it = games_.find(game.path.string()); it != games_.end()) out = it->second;
    if (const auto it = steam_.find(game.steam); game.steam && it != steam_.end())
        out = {std::max(out.seconds, it->second.seconds), std::max(out.last, it->second.last)};
    return out;
}

void PlayLog::add(const fs::path& game, double seconds) {
    load();
    Played& p = games_[game.string()];
    p.seconds += std::llround(seconds), p.last = std::time(nullptr);
    ++changes_, save();
}

void PlayLog::left(const fs::path& game) {
    load();
    away_ = game.string(), away_since_ = std::time(nullptr);
    save();
}

void PlayLog::back(bool opened) {
    load();
    if (away_.empty()) return;
    const std::string game = std::exchange(away_, {});
    const int64_t time = std::time(nullptr) - away_since_;
    if (opened) add(game, time > 0 && time <= kLongestAway ? double(time) : 0);
    else save();
}

bool PlayLog::wants_saves() { return load(), !saves_read_; }

void PlayLog::take_saves(const std::vector<GameSaves>& saves) {
    load();
    for (const GameSaves& s : saves)
        if (!s.game.empty() && s.time > 0) games_.try_emplace(s.game.string(), Played{0, s.time});
    saves_read_ = true, ++changes_, save();
}

void PlayLog::set_steam(const std::vector<SteamGame>& games) {
    steam_.clear(), ++changes_;
    for (const SteamGame& g : games)
        if (g.last) steam_[g.id] = {g.minutes * 60, g.last};
}

}  // namespace catui
