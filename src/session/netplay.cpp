#include "session/netplay.hpp"

#include <algorithm>
#include <chrono>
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
constexpr int kMostLead = 8, kDeepest = 16, kMostDelay = 10;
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
bool same(const Players& a, const Players& b) { return std::equal(a.begin(), a.end(), b.begin(), [](const PadState& x, const PadState& y) { return same(x, y); }); }

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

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
    j["run"] = run, j["game"] = game, j["system"] = system, j["rom"] = rom, j["core"] = core, j["options"] = chosen, j["tags"] = tags, j["own"] = own;
    return j;
}
Netplay::Start Netplay::Start::from(const Json& j) {
    Start s{j["run"].str_or(""), j["game"].str_or(""), j["system"].str_or(""), j["rom"].str_or(""), j["core"].str_or(""), {}, j["tags"].as_bool(), j["own"].as_bool()};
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
        if (std::exchange(direct_, direct) != direct) recent_.clear();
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
        if ((text[0] == 'p' || text[0] == 'i') && text[1] == ' ') return heard_pads(g, text);
        const std::vector<std::string> w = split(text, 4);
        if (w.size() < 2 || w[1] != start_.run) return;
        if (w[0] == "can") {
            g.at = w.size() > 2 && w[2] == "1" ? Guest::Opens : Guest::Out, g.since = time_;
            g.heard = g.acked = g.sent = g.tag = -1, g.tagged = false, g.pads.clear(), g.early.clear(), g.now = {};
            if (g.at == Guest::Out) refused_.push_back({from, w.size() > 3 ? w[3] : ""});
        }
        else if (w[0] == "ready") g.at = Guest::Ready;
        else if (w[0] == "got" && g.at == Guest::Given) g.at = Guest::In, g.pads.clear(), g.early.clear(), g.tag = -1, g.now = {}, g.last = time_;
        else if (w[0] == "lost" && time_ - g.given > 1.5) g.at = Guest::Ready, ++resyncs_;
        else if (w[0] == "left") g.at = Guest::Out, g.now = {};
        return;
    }
    if (from != host_) return;
    arrived_ = time_;
    if ((text[0] == 'f' || text[0] == 'g') && text[1] == ' ') return heard_frames(text);
    const std::vector<std::string> w = split(text, 7);
    if (w.size() < 2 || w[1] != start_.run) return;
    if (w[0] == "stop") end_ = End::Closed;
    else if (w[0] == "state" && w.size() == 7) {
        // state <run> <frame> <size> <parts> <seats> <core>
        seats_ = std::clamp(int(number(w[5])), 1, kPlayers);
        state_.clear(), had_ = 0, state_at_ = number(w[2]), size_ = size_t(std::clamp<int64_t>(number(w[3]), 0, int64_t(kLargest))), parts_ = size_t(std::clamp<int64_t>(number(w[4]), 0, 4000));
        // Keep playing until all of it is here. An older host may have left out frames before it, and
        // the server doesn't send them again.
        marks_.clear(), load_ = false;
        if (begun_ && !direct_ && state_at_ > sure_) begun_ = false, log_.clear();
    } else if (w[0] == "part" && w.size() >= 3 && state_at_ >= 0 && had_ < parts_) {
        state_ += from_base64(w[2]);
        if (++had_ == parts_) load_ = true;
    } else if (w[0] == "mark" && w.size() >= 4) {
        if (marks_.size() < 64) marks_[number(w[2])] = std::strtoull(w[3].c_str(), nullptr, 16);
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
    std::vector<uint8_t> whole = session.snapshot();
    if (whole.empty()) return void(g.at = Guest::Out);
    const size_t size = whole.size();
    packer_.add([out = packed_, id, run = start_.run, about = std::to_string(seats_) + " " + session.kind(), at = std::to_string(frame_), whole = std::move(whole)] {
        const std::string text = base64(packed(whole));
        const size_t parts = (text.size() + kPart - 1) / kPart;
        std::vector<std::string> lines{"state " + run + " " + at + " " + std::to_string(whole.size()) + " " + std::to_string(parts) + " " + about};
        // The chunk size is a multiple of 4, so each part is valid base64.
        for (size_t i = 0; i < parts; ++i) lines.push_back("part " + run + " " + text.substr(i * kPart, kPart));
        const std::lock_guard hold(out->lock);
        out->all.push_back({id, std::move(lines)});
    });
    if (size < 65536) packer_.wait();
    g.at = Guest::Given, g.given = time_;
    // Someone who already plays keeps getting every frame.
    if (g.sent < 0) g.acked = g.sent = frame_ - 1;
}

void Netplay::send_packed() {
    std::vector<std::pair<std::string, std::vector<std::string>>> all;
    {
        const std::lock_guard hold(packed_->lock);
        all.swap(packed_->all);
    }
    for (const auto& [id, lines] : all)
        for (const std::string& line : lines) tell(id, line);
}

// p <number> <last frame acknowledged> <inputs, oldest first>
// i <number> <last frame acknowledged> <frame of the last input> <inputs, oldest first>
void Netplay::heard_pads(Guest& g, const std::string& text) {
    const bool tagged = text[0] == 'i';
    const std::vector<std::string> w = split(text, tagged ? 5 : 4);
    if (w.size() != (tagged ? 5 : 4)) return;
    const int64_t last = number(w[1]);
    // This can go down after sending a new state, because direct packets arrive before those sent
    // through the server.
    if (last > g.heard) {
        g.acked = std::min(number(w[2]), frame_ - 1);
        // The server doesn't measure it, but the age of the last frame they have is about the same.
        if (const float ms = float(frame_ - 1 - g.acked) * 1000 / float(std::max(1.0, fps_)); !g.direct) g.ms = int(g.ms < 0 ? ms : float(g.ms) + (ms - float(g.ms)) * 0.3f);
        g.tagged = tagged;
    }
    g.last = time_;
    std::vector<PadState> all;
    for (size_t at = 0; at < w.back().size() && all.size() < 40;) {
        PadState p;
        if (!get(w.back(), at, p)) return;
        all.push_back(p);
    }
    if (tagged) {
        const int64_t to = number(w[3]);
        if (to > frame_ + 240) return;
        for (size_t i = 0; i < all.size(); ++i)
            if (const int64_t n = to - int64_t(all.size() - 1 - i); n > g.tag) g.early[n] = all[i];
        g.tag = std::max(g.tag, to), g.heard = std::max(g.heard, last);
        return;
    }
    for (size_t i = 0; i < all.size(); ++i)
        if (const int64_t n = last - int64_t(all.size() - 1 - i); n > g.heard) g.pads.push_back(all[i]), g.heard = n;
}

Players Netplay::pads_now(const PadState& mine) {
    Players out{};
    out[size_t(mine_)] = mine;
    for (auto& [id, g] : guests_) {
        uint16_t late = 0;  // Presses for frames that were already played.
        if (g.tagged)
            for (; !g.early.empty() && g.early.begin()->first <= frame_; g.early.erase(g.early.begin())) {
                g.now = g.early.begin()->second;
                if (g.early.begin()->first < frame_) late |= g.now.buttons;
            }
        else if (!g.pads.empty()) {
            g.now = g.pads.front(), g.pads.pop_front();
            // Inputs arrived in a burst. Merge them so no press is lost, without adding lag.
            while (g.pads.size() > 2) {
                const uint16_t pressed = g.now.buttons;
                g.now = g.pads.front(), g.pads.pop_front(), g.now.buttons |= pressed;
            }
        }
        if (g.at == Guest::In && g.player != mine_) out[size_t(g.player)] = g.now, out[size_t(g.player)].buttons |= late;
    }
    return out;
}

// Sends the missing frames to a player. Direct packets can get lost, so they include everything
// that wasn't acknowledged. Through the server only new frames are sent.
void Netplay::stream(const std::string& id, Guest& g) {
    const int64_t first = std::max((g.direct ? g.acked : g.sent) + 1, frame_ - int64_t(past_.size()));
    if (first >= frame_ || (!g.direct && frame_ - first < 2)) return;
    std::string text = (g.tagged && g.direct ? "g " : "f ") + std::to_string(first) + " ";
    if (g.tagged && g.direct) text += std::to_string(g.tag) + " ";
    int64_t at = first;
    for (; at < frame_ && text.size() < (g.direct ? kPacket : kPart); ++at)
        for (const PadState& p : past_[size_t(at - (frame_ - int64_t(past_.size())))]) put(text, p);
    g.sent = std::max(g.sent, at - 1);
    send_("=" + id + "|" + text);
}

// Called after each step. A guess is only told once it's confirmed (settle).
void Netplay::watched(const Session& session, Guess* guess) {
    if (guess && watch_) session.keep_memory(guess->after);
    else if (guess) guess->after.clear();
    else if (watch_) watch_->played(nullptr);
}

int Netplay::play(Session& session, double dt, int due, const PadState& mine, AudioSink& audio, const Watch* watch) {
    time_ += dt, fps_ = session.fps(), watch_ = watch;
    const PadState pad = pad_ = rested(mine);
    if (!hosts()) {
        // Don't miss presses shorter than one frame.
        held_.buttons |= pad.buttons, held_.sticks = pad.sticks, held_.triggers = pad.triggers;
        const int played = follow_frames(session, dt, due, audio);
        return say_pads(dt, pad, played > 0), played;
    }
    if (!begun_) return 0;
    // If there are more players than ports, connect everything the core needs for a multitap.
    int seats = seats_;
    for (const auto& [id, g] : guests_)
        if (g.at == Guest::Ready || g.at == Guest::Given || g.at == Guest::In) seats = std::max(seats, g.player + 1);
    if (seats > seats_) session.seats(seats_ = seats), again();
    for (auto& [id, g] : guests_) {
        if (g.at == Guest::Ready) give(id, g, session);
        else if (g.at == Guest::Given && time_ - g.given > 15) g.at = Guest::Ready;
        else if (g.at == Guest::In && g.acked < frame_ - int64_t(past_.size()) && g.direct) g.at = Guest::Ready, g.sent = -1;
    }
    send_packed();
    for (int i = 0; i < due; ++i) {
        const Players all = pads_now(pad);
        session.step(all, audio), watched(session);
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

void Netplay::say_pads(double dt, const PadState& mine, bool played) {
    sample_ += dt, quiet_ += dt;
    if (!begun_) return;
    const std::string ack = " " + std::to_string(sure_ - 1) + " ";
    if (leading_) {
        said_.clear(), sample_ = 0;
        if (!played && quiet_ < 1 / 30.0) return;
        quiet_ = 0;
        // Everything that isn't confirmed is repeated in every packet, to make up for packet loss.
        std::string text = "i " + std::to_string(++seq_) + ack + std::to_string(own_to_ - 1) + " ";
        for (size_t i = own_.size() - std::min<size_t>(own_.size(), 36); i < own_.size(); ++i) put(text, own_[i]);
        return send_("=" + host_ + "|" + text);
    }
    if (sample_ < 1 / 60.0) return;
    sample_ = std::min(sample_ - 1 / 60.0, 1 / 60.0);
    const bool changed = !same(held_, last_);
    if (direct_ || changed || quiet_ > 0.25) {
        last_ = held_, quiet_ = 0, ++seq_;
        said_.push_back(held_);
        while (said_.size() > (direct_ ? 8u : 1u)) said_.pop_front();
        std::string text = "p " + std::to_string(seq_) + ack;
        for (const PadState& p : said_) put(text, p);
        send_("=" + host_ + "|" + text);
    }
    held_ = {}, held_.buttons = mine.buttons;
}

// f <first frame> <input of all players for each frame>
// g <first frame> <frame of our last input the host has> <input of all players for each frame>
void Netplay::heard_frames(const std::string& text) {
    const bool tagged = text[0] == 'g';
    const std::vector<std::string> w = split(text, tagged ? 4 : 3);
    if (w.size() != (tagged ? 4 : 3)) return;
    int64_t n = number(w[1]);
    if (!begun_ && log_.empty()) sure_ = n;
    // Ignore frames that leave a gap after the ones we have.
    for (size_t at = 0; at < w.back().size(); ++n) {
        Players all;
        for (PadState& p : all)
            if (!get(w.back(), at, p)) return;
        if (n != sure_) continue;
        if (begun_ && std::exchange(spoiled_, false)) all[3].buttons ^= 1;
        log_.push_back(all), ++sure_;
        if (log_.size() > kPast * 2) log_.pop_front();
    }
    if (!tagged || !leading_) return;
    const int64_t tag = number(w[2]);
    if (const Sent& sent = sent_[size_t(tag & 255)]; tag >= 0 && sent.tag == tag) recent_.add(sent.clock - double(n - 1), 300);
}

void Netplay::Recent::add(double v, size_t most) {
    if (all.size() < most) return all.push_back(v);
    all[next++ % all.size()] = v;
}
double Netplay::Recent::low(size_t skip, double most) const {
    std::vector<double> sorted = all;
    const auto low = sorted.begin() + long(std::min(skip, sorted.size() - 1)), middle = sorted.begin() + long(sorted.size() / 2);
    std::nth_element(sorted.begin(), middle, sorted.end());
    const double usual = *middle;
    std::nth_element(sorted.begin(), low, sorted.end());
    return std::max(*low, usual - most);
}

void Netplay::load(Session& session) {
    load_ = false;
    const std::vector<uint8_t> whole = unpacked(std::exchange(state_, {}), kLargest);
    session.seats(seats_);
    if (whole.size() != size_ || !session.restore(whole)) return void(end_ = End::Core);
    if (!std::exchange(tried_, true)) try_rewind(session, whole);
    // The frames received while the state was loading are played right away. If some are missing,
    // the host sends them again.
    if (state_at_ < sure_ - int64_t(log_.size()) || state_at_ > sure_) log_.clear(), sure_ = state_at_;
    frame_ = state_at_, begun_ = true, lost_ = false, misses_ = 0, dry_ = 0;
    guesses_.clear(), here_.clear();
    if (watch_) watch_->jumped();
    tell(host_, "got " + start_.run);
}

// Checks if the core plays the same frames again from a snapshot, and how long it takes.
void Netplay::try_rewind(Session& session, const std::vector<uint8_t>& whole) {
    if (!session.can_rewind()) return;
    constexpr int kFrames = 8;
    Silent silent;
    std::array<uint64_t, kFrames> marks[2];
    for (int i = 0; i < kFrames / 2; ++i) session.step({}, silent);
    const std::vector<uint8_t> from = session.snapshot();
    for (int turn = 0; turn < 2; ++turn) {
        const double began = seconds();
        for (uint64_t& mark : marks[turn]) {
            spare_.resize(1), spare_[0].before = session.snapshot(std::move(spare_[0].before));
            session.step({}, silent), mark = session.mark();
        }
        cost_ = (seconds() - began) / kFrames;
        if (!session.restore(turn ? whole : from)) return void(end_ = End::Core);
    }
    rewinds_ = marks[0] == marks[1];
}

Players Netplay::input_of(int64_t frame) const {
    if (frame < sure_) return known(frame);
    Players all = log_.empty() ? Players{} : log_.back();
    if (const int64_t at = frame - (own_to_ - int64_t(own_.size())); at >= 0 && at < int64_t(own_.size())) all[size_t(mine_)] = own_[size_t(at)];
    return all;
}

// Compares the frames that were guessed with the ones confirmed since, and plays them again if they
// were wrong.
void Netplay::settle(Session& session) {
    const int64_t first = frame_ - int64_t(guesses_.size());
    Silent silent;
    bool wrong = false;
    for (int64_t f = first; f < frame_; ++f) {
        Guess& guess = guesses_[size_t(f - first)];
        if (!wrong) {
            if (f >= sure_) break;
            if (same(guess.used, known(f))) continue;
            wrong = session.restore(guess.before);
        } else if (f >= sure_) guess.before = session.snapshot(std::move(guess.before));
        if (f % kMark == 0) here_[f] = session.mark();
        session.step(guess.used = input_of(f), silent), watched(session, &guess);
    }
    for (int64_t f = first; f < std::min(sure_, frame_); ++f) {
        if (watch_ && !guesses_.front().after.empty()) watch_->played(&guesses_.front().after);
        spare_.push_back(std::move(guesses_.front())), guesses_.pop_front();
    }
    while (!own_.empty() && own_to_ - int64_t(own_.size()) < sure_) own_.pop_front();
    compare();
}

void Netplay::advance(Session& session, AudioSink& audio) {
    if (leading_) {
        const int64_t tag = frame_ + delay_;
        if (own_to_ < frame_ || own_to_ > tag + kDeepest) own_.clear(), own_to_ = frame_;
        // Nothing is added after the delay got shorter, so keep the buttons for the next one.
        for (const bool added = own_to_ <= tag; added && own_to_ <= tag;) {
            own_.push_back(held_), sent_[size_t(own_to_ & 255)] = {own_to_, clock_};
            if (++own_to_ > tag) held_ = pad_;
        }
    }
    const Players all = input_of(frame_);
    const double began = seconds();
    const bool guessed = frame_ >= sure_;
    if (guessed) {
        Guess guess;
        if (!spare_.empty()) guess = std::move(spare_.back()), spare_.pop_back();
        guess.used = all, guess.before = session.snapshot(std::move(guess.before));
        guesses_.push_back(std::move(guess));
    }
    if (frame_ % kMark == 0 && frame_ > state_at_) {
        here_[frame_] = session.mark();
        if (here_.size() > 32) here_.erase(here_.begin());
    }
    session.step(all, audio), ++frame_, watched(session, guessed ? &guesses_.back() : nullptr);
    cost_ += (std::min(seconds() - began, cost_ * 4 + 1e-5) - cost_) * 0.02;
}

void Netplay::choose_lead(double dt) {
    const double frame = 1 / fps_, away = std::max(ms_, 0) / 1000.0 * fps_ + 2;
    most_ = int(std::clamp(0.6 * frame / std::max(cost_, 1e-6), 0.0, double(kMostLead)));
    deepest_ = int(std::clamp(1.5 * frame / std::max(cost_, 1e-6), double(most_), double(kDeepest)));
    // Too slow. The computer may be busy with something else, so try again later.
    if (leading_ && most_ < 1) resume_ = time_ + rest_, rest_ *= 2;
    const bool leads = direct_ && ms_ >= 0 && start_.tags && rewinds_ && time_ >= resume_ && most_ >= (leading_ ? 1 : 2);
    auto delay = [&] { return int(std::clamp(std::ceil(deep_ - most_), 0.0, double(kMostDelay))); };
    if (leads != leading_) {
        leading_ = leads, recent_.clear(), own_.clear(), own_to_ = frame_, nudge_ = delayed_ = 0;
        deep_ = away, delay_ = leads ? delay() : 0;
        if (!leads) spare_.clear();
    }
    if (!leading_) return;
    deep_ += (double(frame_ + delay_ - sure_) - deep_) * 0.03;
    if ((delayed_ += dt) < 1) return;
    if (deep_ - delay_ > most_ + 0.5 && delay_ < kMostDelay) ++delay_, delayed_ = 0;
    else if (deep_ - delay_ < most_ - 1 && delay_ > 0) --delay_, delayed_ = 0;
}

// Frames we have to run in addition to those due by our clock. Negative if we have to wait.
double Netplay::missing(int due) const {
    const double ahead = double(frame_) - clock_, there = double(sure_ - frame_);
    if (leading_) {
        // Our input should reach the host just before it's needed, at least 97% of the time.
        const double spare = delay_ + (recent_.enough() ? recent_.low(recent_.all.size() * 3 / 100, 4) + ahead : -there - std::ceil(ms_ * fps_ / 1000) - 1);
        return spare < 0 ? -spare : std::min(1 - spare, 0.0);
    }
    // Frames left after playing the current one. Half of one is kept if we can correct less than a
    // whole one.
    const double spare = (recent_.enough() ? recent_.low(recent_.all.size() / 300, 8) - ahead - due : there - due - (direct_ ? 1 : 3)) - (bends_ ? 0.5 : 0);
    return spare < 0 ? spare : std::clamp(spare - 1, 0.0, std::max(there - due, 0.0));
}

int Netplay::follow_frames(Session& session, double dt, int due, AudioSink& audio) {
    if (load_ && ready_) load(session);
    if (!begun_ || end_ == End::Core || due <= 0) return 0;
    choose_lead(dt);
    settle(session);
    if (!leading_) recent_.add(double(sure_) - clock_, 600);
    // We stopped for a moment, so what we know about the arrival times is no longer valid.
    if (recent_.enough() && double(sure_ - frame_) > (leading_ ? 2 : recent_.low(0, 8) - double(frame_) + clock_ + 12)) recent_.clear();
    const double more = missing(due);
    int steps = due;
    // Small differences are spread out, so they can't be seen. Large ones happen after joining or if
    // the window was suspended.
    if (more >= (recent_.enough() ? 8 : 2)) steps += int(std::min(more, 16.0)), nudge_ = 0;
    else if (more == 0 || bends_) nudge_ = 0;
    else if (nudge_ += due * std::clamp(more * 0.02, -0.04, 0.08); std::fabs(nudge_) >= 1) steps += nudge_ > 0 ? 1 : -1, nudge_ = 0;
    const int64_t there = sure_ + (leading_ ? deepest_ : 0) - frame_;
    if (there > 0) dry_ = 0;
    // The host stopped for a while, so what we know about its clock is no longer valid.
    else if ((dry_ += dt) > 0.25) recent_.clear();
    steps = int(std::clamp<int64_t>(steps, 0, std::max<int64_t>(there, 0)));
    Silent silent;
    for (int i = 0; i < steps; ++i) advance(session, steps > 4 && i + 2 < steps ? static_cast<AudioSink&>(silent) : audio);
    clock_ += due / (std::exchange(bends_, false) ? speed_ : 1);
    speed_ = 1 + std::clamp(more * 0.02, -0.04, 0.08);
    return steps;
}

void Netplay::again() {
    for (auto& [id, g] : guests_)
        if (g.at == Guest::In || g.at == Guest::Given) g.at = Guest::Ready;
}

void Netplay::compare() {
    for (auto it = marks_.begin(); it != marks_.end();) {
        const auto mine = here_.find(it->first);
        if (mine == here_.end() || it->first > sure_) {
            it = it->first < frame_ - 32 * kMark || it->first <= state_at_ ? marks_.erase(it) : std::next(it);
            continue;
        }
        if (mine->second == it->second) marked_ = it->second, misses_ = 0, patience_ = std::max(patience_ - 1, kPatience);
        else if (++misses_ >= patience_ && !lost_) {
            // The last state didn't help, so the snapshots of this core may not be complete.
            if (leading_ && patience_ > kPatience) rewinds_ = false;
            lost_ = true, ++resyncs_, misses_ = 0, patience_ = std::min(patience_ * 2, 32), tell(host_, "lost " + start_.run);
        }
        it = marks_.erase(it);
    }
}

void Netplay::take_over(const std::string& run) {
    host_.clear(), start_.run = run, start_.tags = true, end_ = End::None, guests_.clear(), past_.clear();
    leading_ = false, log_.clear(), guesses_.clear(), marks_.clear(), here_.clear();
}
void Netplay::follow(const std::string& host, const Start& start) {
    host_ = host, start_.run = start.run, start_.tags = start.tags, end_ = End::None, begun_ = leading_ = load_ = direct_ = false, state_at_ = ms_ = -1;
    log_.clear(), guesses_.clear(), recent_.clear(), marks_.clear(), here_.clear();
    tell(host_, "can " + start_.run + " 1"), send_("+" + host_), tell(host_, "ready " + start_.run);
}

}  // namespace catui
