#include "session/netplay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/pack.hpp"
#include "core/platform.hpp"

namespace catui {
namespace {

struct Silent final : AudioSink {
    void play(const int16_t*, size_t) override {}
};

constexpr int64_t kMark = 120;
constexpr size_t kPart = 16000, kPacket = 1150;  // Encoded size of a state chunk and of a packet.
constexpr size_t kLargest = 32u << 20;
constexpr double kSilent = 1.5;  // Seconds without anything before a player counts as lost.

void put(std::string& out, uint16_t v) {
    static const char* const kHex = "0123456789abcdef";
    for (int shift = 12; shift >= 0; shift -= 4) out += kHex[v >> shift & 15];
}
bool get(const std::string& in, size_t& at, uint16_t& v) {
    if (at + 4 > in.size()) return false;
    unsigned n = 0;
    for (int i = 0; i < 4; ++i, ++at) {
        const char ch = in[at];
        if (ch >= '0' && ch <= '9') n = n << 4 | unsigned(ch - '0');
        else if (ch >= 'a' && ch <= 'f') n = n << 4 | unsigned(ch - 'a' + 10);
        else return false;
    }
    return v = uint16_t(n), true;
}
// Sticks and triggers are only included if they are not at rest.
void put(std::string& out, const PadState& p) {
    const bool moved = std::any_of(p.sticks.begin(), p.sticks.end(), [](int16_t v) { return v != 0; }) || p.triggers[0] || p.triggers[1];
    out += moved ? ':' : '.';
    put(out, p.buttons);
    if (!moved) return;
    for (const int16_t v : p.sticks) put(out, uint16_t(v));
    for (const int16_t v : p.triggers) put(out, uint16_t(v));
}
bool get(const std::string& in, size_t& at, PadState& p) {
    p = {};
    if (at >= in.size()) return false;
    const char kind = in[at++];
    uint16_t v = 0;
    if ((kind != '.' && kind != ':') || !get(in, at, p.buttons)) return false;
    if (kind == '.') return true;
    for (int16_t& s : p.sticks) {
        if (!get(in, at, v)) return false;
        s = int16_t(v);
    }
    for (int16_t& t : p.triggers) {
        if (!get(in, at, v)) return false;
        t = int16_t(v);
    }
    return true;
}
// Analog sticks are never perfectly still and every change has to be sent. Apply a dead zone and
// round the rest to steps too small to notice.
PadState rested(PadState p) {
    for (int16_t& s : p.sticks) s = std::abs(int(s)) < 5200 ? int16_t(0) : int16_t(int(s) / 1024 * 1024);
    for (int16_t& t : p.triggers) t = int(t) < 1600 ? int16_t(0) : int16_t(int(t) / 1024 * 1024);
    return p;
}
bool same(const PadState& a, const PadState& b) { return a.buttons == b.buttons && a.sticks == b.sticks && a.triggers == b.triggers; }

std::vector<std::string> split(const std::string& text, size_t most) {
    std::vector<std::string> out;
    size_t at = 0;
    while (out.size() + 1 < most) {
        const size_t space = text.find(' ', at);
        if (space == std::string::npos) break;
        out.push_back(text.substr(at, space - at)), at = space + 1;
    }
    out.push_back(text.substr(at));
    return out;
}
int64_t number(const std::string& s) { return std::strtoll(s.c_str(), nullptr, 10); }

}  // namespace

Json Netplay::Start::json() const {
    Json j = Json::object(), chosen = Json::object();
    for (const auto& [key, value] : options) chosen[key] = value;
    j["run"] = run, j["game"] = game, j["system"] = system, j["rom"] = rom, j["core"] = core, j["options"] = chosen;
    return j;
}
Netplay::Start Netplay::Start::from(const Json& j) {
    Start s{j["run"].str_or(""), j["game"].str_or(""), j["system"].str_or(""), j["rom"].str_or(""), j["core"].str_or(""), {}};
    if (j["options"].is_object())
        for (const auto& [key, value] : j["options"].obj())
            if (value.is_string() && s.options.size() < 400) s.options[key] = value.as_string();
    return s;
}

std::string rom_mark(const std::filesystem::path& file) {
    const auto data = read_file(file);
    if (!data) return "";
    char text[48];
    std::snprintf(text, sizeof text, "%zx-%016llx", data->size(), static_cast<unsigned long long>(fingerprint(data->data(), data->size())));
    return text;
}

Netplay::Netplay(Start start, std::string host, Send send) : start_(std::move(start)), host_(std::move(host)), send_(std::move(send)) {
    if (!host_.empty()) tell(host_, "can " + start_.run + " 1"), send_("+" + host_);
}
Netplay::~Netplay() {
    if (end_ == End::None) hosts() ? tell("*", "stop " + start_.run) : tell(host_, "left " + start_.run);
    send_("-");
}

void Netplay::party(int mine, const std::vector<Member>& others) {
    mine_ = std::clamp(mine, 0, kPlayers - 1);
    if (!hosts()) {
        if (std::none_of(others.begin(), others.end(), [&](const Member& m) { return m.id == host_; }) && end_ == End::None) end_ = End::Gone;
        return;
    }
    std::erase_if(guests_, [&](const auto& g) { return std::none_of(others.begin(), others.end(), [&](const Member& m) { return m.id == g.first; }); });
    for (const Member& m : others) {
        const auto [it, fresh] = guests_.try_emplace(m.id);
        it->second.player = std::clamp(m.player, 0, kPlayers - 1);
        if (!fresh) continue;
        it->second.since = time_;
        send_("+" + m.id), tell(m.id, "start " + start_.json().dump());
    }
}

void Netplay::way(const std::string& id, bool direct, int ms) {
    if (!direct) ms = -1;
    if (hosts()) {
        const auto it = guests_.find(id);
        if (it == guests_.end()) return;
        it->second.ms = ms;
        if (std::exchange(it->second.direct, direct) != direct) it->second.sent = it->second.acked;
    } else if (id == host_) {
        ms_ = ms;
        // This is called for every change of the ping, so keep the buffer that was already found.
        if (std::exchange(direct_, direct) != direct) target_ = direct ? 2 : 4;
        else if (!direct) target_ = std::max(target_, 4);
    }
}

std::optional<int> Netplay::ping(int player) const {
    auto known = [](int ms) { return ms < 0 ? std::nullopt : std::optional<int>(ms); };
    if (!begun_ || player < 0 || player >= kPlayers) return std::nullopt;
    if (!hosts()) {
        if (player != mine_) return known(pings_[size_t(player)]);
        if (time_ - arrived_ > kSilent) return kLost;
        return known(direct_ ? ms_ : pings_[size_t(player)]);
    }
    for (const auto& [id, g] : guests_)
        if (g.player == player && g.at == Guest::In) return time_ - g.last > kSilent ? kLost : known(g.ms);
    return std::nullopt;
}

void Netplay::hear(const std::string& from, const std::string& text) {
    if (text.empty()) return;
    if (hosts()) {
        const auto it = guests_.find(from);
        if (it == guests_.end()) return;
        Guest& g = it->second;
        if (text[0] == 'p' && text[1] == ' ') return heard_pads(g, text);
        const std::vector<std::string> w = split(text, 4);
        if (w.size() < 2 || w[1] != start_.run) return;
        if (w[0] == "can") {
            g.at = w.size() > 2 && w[2] == "1" ? Guest::Opens : Guest::Out, g.since = time_;
            g.heard = g.acked = g.sent = -1, g.pads.clear(), g.now = {};
            if (g.at == Guest::Out) refused_.push_back({from, w.size() > 3 ? w[3] : ""});
        }
        else if (w[0] == "ready") g.at = Guest::Ready;
        else if (w[0] == "got" && g.at == Guest::Given) g.at = Guest::In, g.pads.clear(), g.now = {}, g.last = time_;
        else if (w[0] == "lost" && time_ - g.given > 1.5) g.at = Guest::Ready, ++resyncs_;
        else if (w[0] == "left") g.at = Guest::Out, g.now = {};
        return;
    }
    if (from != host_) return;
    arrived_ = time_;
    if (text[0] == 'f' && text[1] == ' ') return heard_frames(text);
    const std::vector<std::string> w = split(text, 7);
    if (w.size() < 2 || w[1] != start_.run) return;
    if (w[0] == "stop") end_ = End::Closed;
    else if (w[0] == "state" && w.size() == 7) {
        // state <run> <frame> <size> <parts> <seats> <core>
        seats_ = std::clamp(int(number(w[5])), 1, kPlayers);
        state_.clear(), had_ = 0, state_at_ = number(w[2]), size_ = size_t(std::clamp<int64_t>(number(w[3]), 0, int64_t(kLargest))), parts_ = size_t(std::clamp<int64_t>(number(w[4]), 0, 4000));
        std::erase_if(coming_, [&](const auto& f) { return f.first < state_at_; });
        marks_.clear(), here_.clear(), load_ = begun_ = false;
    } else if (w[0] == "part" && w.size() >= 3 && state_at_ >= 0 && had_ < parts_) {
        state_ += from_base64(w[2]);
        if (++had_ == parts_) load_ = true;
    } else if (w[0] == "mark" && w.size() >= 4) {
        if (marks_.size() < 64) marks_[number(w[2])] = std::strtoull(w[3].c_str(), nullptr, 16);
        compare();
        pings_ = unknown_pings();
        for (size_t i = 4; i < w.size(); ++i)
            if (const int player = w[i][0] - '0'; w[i].size() > 2 && w[i][1] == ':' && player >= 0 && player < kPlayers) pings_[size_t(player)] = std::clamp(std::atoi(w[i].c_str() + 2), 0, kLost);
    }
}

void Netplay::opened(Session& session) {
    opened_ = time_;
    if (hosts()) session.seats(seats_ = int(guests_.size()) + 1);
    if (!hosts()) ready_ = true, tell(host_, "ready " + start_.run);
}

std::string Netplay::waited() const {
    for (const auto& [id, g] : guests_)
        if ((g.at == Guest::Asked && time_ - g.since < 4) || g.at == Guest::Opens) return id;
    return "";
}
bool Netplay::waits() const { return hosts() && opened_ >= 0 && time_ - opened_ < 12 && !waited().empty(); }

void Netplay::begin(Session&) { begun_ = true, frame_ = 0, past_.clear(); }

void Netplay::give(const std::string& id, Guest& g, Session& session) {
    std::vector<uint8_t> whole = session.whole();
    if (whole.empty()) return void(g.at = Guest::Out);
    const std::string text = base64(packed(whole));
    const size_t parts = (text.size() + kPart - 1) / kPart;
    tell(id, "state " + start_.run + " " + std::to_string(frame_) + " " + std::to_string(whole.size()) + " " + std::to_string(parts) + " " + std::to_string(seats_) + " " + session.kind());
    // The chunk size is a multiple of 4, so each part is valid base64.
    for (size_t i = 0; i < parts; ++i) tell(id, "part " + start_.run + " " + text.substr(i * kPart, kPart));
    g.at = Guest::Given, g.given = time_, g.acked = g.sent = frame_ - 1;
}

// p <last frame> <last frame acknowledged> <inputs, oldest first>
void Netplay::heard_pads(Guest& g, const std::string& text) {
    const std::vector<std::string> w = split(text, 4);
    if (w.size() != 4) return;
    const int64_t last = number(w[1]);
    // This can go down after sending a new state, because direct packets arrive before those sent
    // through the server.
    if (last > g.heard) {
        g.acked = std::min(number(w[2]), frame_ - 1);
        // The server doesn't measure it, but the age of the last frame they have is about the same.
        if (const float ms = float(frame_ - 1 - g.acked) * 1000 / float(std::max(1.0, fps_)); !g.direct) g.ms = int(g.ms < 0 ? ms : float(g.ms) + (ms - float(g.ms)) * 0.3f);
    }
    g.last = time_;
    std::vector<PadState> all;
    for (size_t at = 0; at < w[3].size() && all.size() < 32;) {
        PadState p;
        if (!get(w[3], at, p)) return;
        all.push_back(p);
    }
    for (size_t i = 0; i < all.size(); ++i)
        if (const int64_t n = last - int64_t(all.size() - 1 - i); n > g.heard) g.pads.push_back(all[i]), g.heard = n;
}

Players Netplay::pads_now(const PadState& mine) {
    Players out{};
    out[size_t(mine_)] = mine;
    for (auto& [id, g] : guests_) {
        if (!g.pads.empty()) {
            g.now = g.pads.front(), g.pads.pop_front();
            // Inputs arrived in a burst. Merge them so no press is lost, without adding lag.
            while (g.pads.size() > 2) {
                const uint16_t pressed = g.now.buttons;
                g.now = g.pads.front(), g.pads.pop_front(), g.now.buttons |= pressed;
            }
        }
        if (g.at == Guest::In && g.player != mine_) out[size_t(g.player)] = g.now;
    }
    return out;
}

// Sends the missing frames to a player. Direct packets can get lost, so they include everything
// that wasn't acknowledged. Through the server only new frames are sent.
void Netplay::stream(const std::string& id, Guest& g) {
    const int64_t first = std::max((g.direct ? g.acked : g.sent) + 1, frame_ - int64_t(past_.size()));
    if (first >= frame_ || (!g.direct && frame_ - first < 2)) return;
    std::string text = "f " + std::to_string(first) + " ";
    int64_t at = first;
    for (; at < frame_ && text.size() < (g.direct ? kPacket : kPart); ++at)
        for (const PadState& p : past_[size_t(at - (frame_ - int64_t(past_.size())))]) put(text, p);
    g.sent = std::max(g.sent, at - 1);
    send_("=" + id + "|" + text);
}

int Netplay::play(Session& session, double dt, int due, const PadState& mine, AudioSink& audio) {
    time_ += dt, fps_ = session.fps();
    const PadState pad = rested(mine);
    if (!hosts()) return say_pads(dt, pad), follow_frames(session, dt, audio);
    if (!begun_) return 0;
    // If there are more players than ports, connect everything the core needs for a multitap.
    int seats = seats_;
    for (const auto& [id, g] : guests_)
        if (g.at == Guest::Ready || g.at == Guest::Given || g.at == Guest::In) seats = std::max(seats, g.player + 1);
    if (seats > seats_) session.seats(seats_ = seats), again();
    for (auto& [id, g] : guests_) {
        if (g.at == Guest::Ready) give(id, g, session);
        else if (g.at == Guest::Given && time_ - g.given > 15) g.at = Guest::Ready;
        else if (g.at == Guest::In && g.acked < frame_ - int64_t(past_.size()) && g.direct) g.at = Guest::Ready;
    }
    for (int i = 0; i < due; ++i) {
        const Players all = pads_now(pad);
        session.step(all, audio);
        past_.push_back(all), ++frame_;
        if (past_.size() > kPast) past_.pop_front();
        if (frame_ % kMark == 0) {
            char text[80];
            marked_ = session.mark();
            std::snprintf(text, sizeof text, "%lld %016llx", static_cast<long long>(frame_), static_cast<unsigned long long>(marked_));
            std::string pings;
            for (const auto& [id, g] : guests_)
                if (const auto ms = ping(g.player)) pings += " " + std::to_string(g.player) + ":" + std::to_string(*ms);
            for (const auto& [id, g] : guests_)
                // Uses the same path as the frames, so direct connections don't use the server.
                // It's fine if one gets lost.
                if (g.at == Guest::In) send_("=" + id + "|mark " + start_.run + " " + text + pings);
        }
    }
    if (!due) return due;
    std::vector<std::pair<const std::string, Guest>*> served;
    for (auto& one : guests_) {
        if (one.second.at != Guest::Given && one.second.at != Guest::In) continue;
        if (one.second.direct) stream(one.first, one.second);
        else served.push_back(&one);
    }
    // Messages on the server are limited, so send a single one to everybody who needs the same
    // frames. The others ignore it.
    while (!served.empty()) {
        const int64_t sent = served.front()->second.sent;
        const auto rest = std::stable_partition(served.begin(), served.end(), [&](const auto* one) { return one->second.sent == sent; });
        stream(rest - served.begin() > 1 ? "*" : served.front()->first, served.front()->second);
        for (auto it = served.begin(); it != rest; ++it) (*it)->second.sent = served.front()->second.sent;
        served.erase(served.begin(), rest);
    }
    return due;
}

void Netplay::say_pads(double dt, const PadState& mine) {
    // Don't miss presses shorter than one sample.
    held_.buttons |= mine.buttons, held_.sticks = mine.sticks, held_.triggers = mine.triggers;
    sample_ += dt, quiet_ += dt;
    if (!begun_ || sample_ < 1 / 60.0) return;
    sample_ = std::min(sample_ - 1 / 60.0, 1 / 60.0);
    const bool changed = !same(held_, last_);
    if (direct_ || changed || quiet_ > 0.25) {
        last_ = held_, quiet_ = 0, ++seq_;
        said_.push_back(held_);
        while (said_.size() > (direct_ ? 8u : 1u)) said_.pop_front();
        std::string text = "p " + std::to_string(seq_) + " " + std::to_string(frame_ + int64_t(coming_.size()) - 1) + " ";
        for (const PadState& p : said_) put(text, p);
        send_("=" + host_ + "|" + text);
    }
    held_ = {}, held_.buttons = mine.buttons;
}

// f <first frame> <input of all players for each frame>
void Netplay::heard_frames(const std::string& text) {
    const std::vector<std::string> w = split(text, 3);
    if (w.size() != 3) return;
    int64_t n = number(w[1]);
    // Ignore frames that leave a gap after the ones we have.
    for (size_t at = 0; at < w[2].size(); ++n) {
        Players all;
        for (PadState& p : all)
            if (!get(w[2], at, p)) return;
        const int64_t next = std::max(frame_, state_at_) + int64_t(coming_.size());
        if (begun_ ? n == next : n >= state_at_) coming_[n] = all;
        if (coming_.size() > kPast * 2) return;
    }
}

int Netplay::follow_frames(Session& session, double dt, AudioSink& audio) {
    if (load_ && ready_) {
        load_ = false;
        const std::vector<uint8_t> whole = unpacked(std::exchange(state_, {}), kLargest);
        session.seats(seats_);
        if (whole.size() != size_ || !session.whole(whole)) return end_ = End::Core, 0;
        // Use the frames received while the state was loading, up to the first gap. The rest is
        // sent again.
        frame_ = state_at_, begun_ = true, lost_ = false, dry_ = 0;
        std::erase_if(coming_, [&](const auto& f) { return f.first < frame_; });
        int64_t up_to = frame_;
        while (coming_.count(up_to)) ++up_to;
        std::erase_if(coming_, [&](const auto& f) { return f.first >= up_to; });
        tell(host_, "got " + start_.run);
    }
    if (!begun_) return 0;
    const double fps = session.fps();
    const int there = int(coming_.size());
    // Run slightly faster or slower to keep `target_` frames buffered. More than that would only
    // add latency.
    owed_ = std::min(owed_ + dt * fps * (1 + std::clamp((there - target_) * 0.015, -0.03, 0.06)), 6.0);
    int due = int(owed_);
    owed_ -= due;
    // Too far behind, so catch up. Happens after joining or if the window was suspended.
    if (there > target_ + 10) due = std::min(there - target_, 16), owed_ = 0;
    if (due && !there) {
        dry_ += dt, calm_ = 0, owed_ = std::min(owed_ + due, 2.0);
        // The buffer ran dry, so frames need more slack.
        if (dry_ > 0.02 && dry_ < 0.02 + 2 * dt) target_ = std::min(target_ + 1, 9);
        return 0;
    }
    if (there) dry_ = 0;
    if ((calm_ += dt) > 20) calm_ = 0, target_ = std::max(target_ - 1, direct_ ? 2 : 4);
    int played = 0;
    Silent silent;
    for (; played < due && !coming_.empty(); ++played) {
        if (frame_ % kMark == 0 && frame_ > state_at_) {
            here_[frame_] = session.mark();
            if (here_.size() > 32) here_.erase(here_.begin());
            compare();
        }
        const auto next = coming_.begin();
        if (std::exchange(spoiled_, false)) next->second[3].buttons ^= 1;
        session.step(next->second, due > 4 && played + 2 < due ? static_cast<AudioSink&>(silent) : audio);
        coming_.erase(next), ++frame_;
    }
    return played;
}

void Netplay::again() {
    for (auto& [id, g] : guests_)
        if (g.at == Guest::In || g.at == Guest::Given) g.at = Guest::Ready;
}

void Netplay::compare() {
    for (auto it = marks_.begin(); it != marks_.end();) {
        const auto mine = here_.find(it->first);
        if (mine == here_.end()) {
            it = it->first < frame_ - 32 * kMark || it->first <= state_at_ ? marks_.erase(it) : std::next(it);
            continue;
        }
        if (mine->second == it->second) marked_ = it->second;
        else if (!lost_ && begun_) lost_ = true, ++resyncs_, tell(host_, "lost " + start_.run);
        it = marks_.erase(it);
    }
}

void Netplay::take_over(const std::string& run) {
    host_.clear(), start_.run = run, end_ = End::None, guests_.clear(), past_.clear(), coming_.clear(), marks_.clear(), here_.clear();
}
void Netplay::follow(const std::string& host, const std::string& run) {
    host_ = host, start_.run = run, end_ = End::None, coming_.clear(), marks_.clear(), here_.clear(), begun_ = false, load_ = false, state_at_ = -1, direct_ = false, ms_ = -1, target_ = 4;
    tell(host_, "can " + run + " 1"), send_("+" + host_), tell(host_, "ready " + run);
}

}  // namespace catui
