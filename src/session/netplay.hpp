// Netplay for all party members. Everyone runs the same core and game. The host never waits: guests
// send their input, the host applies it on the frame it arrives and sends back the input of all
// players for every frame. Guests play those frames a few frames behind. Since cores are
// deterministic, only input has to be sent, plus a full save state when someone joins.
// The host regularly sends a hash of its memory, and guests that don't match get a new state. The
// host also assigns the player numbers. When someone leaves, the others move up on the same frame
// for everyone.
#pragma once
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "session/session.hpp"

namespace catui {

class Netplay {
public:
    struct Start {
        // run: ID of this session. rom: hash of the file (rom_mark). core: core id.
        std::string run, game, system, rom, core;
        // Core options. These have to match for all players.
        std::map<std::string, std::string> options;
        Json json() const;
        static Start from(const Json& j);
    };
    struct Member {
        std::string id;
        int player = 0;
    };
    // Sends a netplay line to catui_party (core/party_net).
    using Send = std::function<void(const std::string& line)>;
    // host: ID of the leader, empty if we are the host.
    Netplay(Start start, std::string host, Send send);
    ~Netplay();

    const Start& start() const { return start_; }
    bool hosts() const { return host_.empty(); }
    const std::string& host() const { return host_; }
    // Updates the party members and their player numbers.
    void party(int mine, const std::vector<Member>& others);
    void hear(const std::string& from, const std::string& text);
    void way(const std::string& id, bool direct, int ms);
    // Round trip in ms between a player and the host, kLost if nothing arrives from them. Empty for
    // the host and while it's unknown.
    static constexpr int kLost = 9999;
    std::optional<int> ping(int player) const;

    // Called before showing the game. Guests wait for the state, the host waits for the others to
    // finish loading.
    void opened(Session& session);
    bool waits() const;  // Host only. Gives up after a few seconds.
    std::string waited() const;
    void begin(Session& session);  // Host only. Starts counting frames.
    bool begun() const { return begun_; }

    // Runs the pending frames: `due` for the host, whatever has arrived for guests. Returns the
    // number of frames played.
    int play(Session& session, double dt, int due, const PadState& mine, AudioSink& audio);
    // Players that couldn't join and the reason: rom, core or busy.
    std::vector<std::pair<std::string, std::string>> refused() { return std::exchange(refused_, {}); }
    // Another game is starting, so don't report the end of this one.
    void retire() { end_ = End::Closed; }
    void spoil() { spoiled_ = true; }
    // Host only. Sends the state to everyone again, after loading a state or resetting.
    void again();
    int player() const { return mine_; }
    bool starved() const { return !hosts() && begun_ && dry_ > 0.4; }
    // Closed by the host, host unreachable, or different core.
    enum class End { None, Closed, Gone, Core, Rom };
    End end() const { return end_; }

    // Continues the game as the new host after the previous one left.
    void take_over(const std::string& run);
    void follow(const std::string& host, const std::string& run);

    int resyncs() const { return resyncs_; }
    uint64_t marked() const { return marked_; }
    int64_t frame() const { return frame_; }
    // Received frames that haven't been played yet.
    int behind() const { return int(coming_.size()); }

private:
    struct Guest {
        int player = 0;
        enum At { Asked, Opens, Ready, Given, In, Out } at = Asked;
        std::deque<PadState> pads;
        PadState now;
        int64_t heard = -1, acked = -1, sent = -1;
        double since = 0, given = -9, last = 0;  // last: when their input last arrived.
        bool direct = false;
        int ms = -1;
    };
    void tell(const std::string& id, const std::string& text) { send_("~" + id + "|" + text); }
    void give(const std::string& id, Guest& g, Session& session);
    void stream(const std::string& id, Guest& g);
    void heard_pads(Guest& g, const std::string& text);
    void heard_frames(const std::string& text);
    Players pads_now(const PadState& mine);
    void say_pads(double dt, const PadState& mine);
    int follow_frames(Session& session, double dt, AudioSink& audio);

    Start start_;
    std::string host_;
    Send send_;
    int mine_ = 0;
    bool begun_ = false;
    End end_ = End::None;
    double time_ = 0, opened_ = -1;
    int64_t frame_ = 0;
    bool spoiled_ = false;

    std::map<std::string, Guest> guests_;  // Host only.
    std::vector<std::pair<std::string, std::string>> refused_;
    std::deque<Players> past_;  // Recent frames up to frame_, kept for resending.
    static constexpr size_t kPast = 1800;

    std::map<int64_t, Players> coming_;  // Guest only.
    // Memory hashes by frame, from the host and from us. Either one can arrive first.
    std::map<int64_t, uint64_t> marks_, here_;
    void compare();
    std::string state_;
    size_t parts_ = 0, had_ = 0, size_ = 0;
    int64_t state_at_ = -1;
    bool load_ = false, ready_ = false, lost_ = false, direct_ = false;
    // Last inputs sent. They are repeated in every packet to make up for packet loss.
    std::deque<PadState> said_;
    PadState held_, last_;
    int64_t seq_ = 0;
    double owed_ = 0, sample_ = 0, quiet_ = 0, dry_ = 0, calm_ = 0;
    int target_ = 2;
    int resyncs_ = 0;
    uint64_t marked_ = 0;
    double fps_ = 0;
    int ms_ = -1;  // Direct connections only.
    double arrived_ = 0;
    std::array<int, kPlayers> pings_ = unknown_pings();  // Guest only, measured by the host.
    static constexpr std::array<int, kPlayers> unknown_pings() { return {-1, -1, -1, -1}; }
    // Number of controllers connected to the game. Must match for everyone, so it's sent with the
    // state.
    int seats_ = 1;
};

std::string rom_mark(const std::filesystem::path& file);

}  // namespace catui
