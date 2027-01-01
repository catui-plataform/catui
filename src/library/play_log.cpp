#include "library/play_log.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <random>

#include "core/kept.hpp"
#include "core/profiles.hpp"
#include "library/home_layout.hpp"

namespace catui {

// we can't see when the other app was closed, so longer than this was probably a phone left aside
static constexpr int64_t kLongestAway = 6 * 3600;

// 2: saves of the cores that weren't matched to their games before
static constexpr int kSavesRead = 2;

static fs::path log_file() { return profile_config_dir() / "played.json"; }

void PlayLog::load() {
    if (from_ == profile_config_dir()) return;
    from_ = profile_config_dir(), games_.clear(), others_.clear(), ++changes_;
    const Json j = read_kept(log_file());
    for (const auto& [game, p] : j["games"].obj()) games_[game] = {std::max<int64_t>(0, p["seconds"].as_int()), std::max<int64_t>(0, p["last"].as_int())};
    away_ = j["away"]["game"].str_or(""), away_since_ = j["away"]["since"].as_int();
    for (const auto& [game, p] : j["others"].obj()) others_[game] = {std::max<int64_t>(0, p["seconds"].as_int()), std::max<int64_t>(0, p["last"].as_int())};
    saves_read_ = j["saves_read"].as_bool(false) ? 1 : int(j["saves_read"].as_int());
    device_ = j["device"].str_or("");
}

void PlayLog::save() const {
    Json j = Json::object();
    j["saves_read"] = saves_read_;
    if (!away_.empty()) j["away"] = Json(Json::Object{{"game", away_}, {"since", away_since_}});
    j["games"] = Json::object();
    for (const auto& [game, p] : games_) j["games"][game] = Json(Json::Object{{"seconds", p.seconds}, {"last", p.last}});
    if (!device_.empty()) j["device"] = device_;
    if (!others_.empty()) j["others"] = Json::object();
    for (const auto& [game, p] : others_) j["others"][game] = Json(Json::Object{{"seconds", p.seconds}, {"last", p.last}});
    write_kept(log_file(), j);
}

Played PlayLog::of(const Game& game) {
    load();
    Played out;
    if (const auto it = games_.find(game.path.string()); it != games_.end()) out = it->second;
    if (const auto it = others_.find(others_.empty() ? "" : game_ref(game)); it != others_.end()) out = {out.seconds + it->second.seconds, std::max(out.last, it->second.last)};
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

bool PlayLog::wants_saves() { return load(), saves_read_ < kSavesRead; }

void PlayLog::take_saves(const std::vector<GameSaves>& saves) {
    load();
    for (const GameSaves& s : saves)
        if (!s.game.empty() && s.time > 0) games_.try_emplace(s.game.string(), Played{0, s.time});
    saves_read_ = kSavesRead, ++changes_, save();
}

Json PlayLog::shared(const Library& library, const Json& theirs) {
    load();
    if (device_.empty()) {
        std::random_device from;
        while (device_.size() < 8) device_ += "0123456789abcdef"[from() & 15];
        save();
    }
    Json all = theirs.is_object() ? Json::parse(theirs.dump()) : Json::object();
    for (const std::vector<Game>* list : {&library.games(), &library.waiting()})
        for (const Game& g : *list) {
            const auto it = games_.find(g.path.string());
            if (it == games_.end() || !g.system || g.pc() || (!it->second.seconds && !it->second.last)) continue;
            Json mine = Json::array();
            mine.push(it->second.seconds), mine.push(it->second.last);
            Json& game = all[game_ref(g)];
            if (!game.is_object()) game = Json::object();
            game[device_] = mine;
        }
    return all;
}

void PlayLog::take(const Json& all) {
    load();
    std::map<std::string, Played> others;
    const int64_t now = std::time(nullptr);
    if (all.is_object())
        for (const auto& [game, devices] : all.obj()) {
            if (!devices.is_object()) continue;
            Played sum;
            for (const auto& [device, one] : devices.obj())
                if (device != device_ && one.is_array() && one.arr().size() == 2)
                    sum = {sum.seconds + std::max<int64_t>(0, one.arr()[0].as_int()), std::max(sum.last, std::min(now, one.arr()[1].as_int()))};
            if (sum.seconds || sum.last) others[game] = sum;
        }
    const auto same = [](const auto& a, const auto& b) { return a.first == b.first && a.second.seconds == b.second.seconds && a.second.last == b.second.last; };
    if (others.size() == others_.size() && std::equal(others.begin(), others.end(), others_.begin(), same)) return;
    others_ = std::move(others), ++changes_, save();
}

void PlayLog::set_steam(const std::vector<SteamGame>& games) {
    steam_.clear(), ++changes_;
    for (const SteamGame& g : games)
        if (g.last) steam_[g.id] = {g.minutes * 60, g.last};
}

}  // namespace catui
