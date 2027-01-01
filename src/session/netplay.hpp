// Netplay for all party members. Everyone runs the same core and game. The host never waits: guests
// send their input, the host applies it on the frame it arrives and sends back the input of all
// players for every frame. Since cores are deterministic, only input has to be sent, plus a full
// save state when someone joins.
// With a direct connection, guests run ahead of the host: their input is tagged with the frame it is
// for and arrives just before the host plays it. The input of the others is predicted, and when it
// was wrong those frames are played again from a snapshot. Otherwise (through the server, or a core
// that is too slow for it) guests play the frames of the host a few frames behind.
// The host regularly sends a hash of its memory, and guests that don't match get a new state. The
// host also assigns the player numbers. When someone leaves, the others move up on the same frame
// for everyone.
#pragma once
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/worker.hpp"
#include "session/session.hpp"

namespace catui {

class Netplay {
public:
    struct Start {
        // run: ID of this session. rom: hash of the file (rom_mark). core: core id.
        std::string run, game, system, rom, core;
        // Core options. These have to match for all players.
        std::map<std::string, std::string> options;
        bool tags = true;  // The host understands tagged input. Older versions don't.
        // In the grid of a party (ui/party_grid) everyone plays on their own, so only the game matters.
        // rom may be empty.
        bool own = false;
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

    // Told about the frames that are final, never about the guesses, in order.
    struct Watch {
        // memory: what the frame left (Session::keep_memory), or null if it's still what the session has.
        std::function<void(const std::vector<uint8_t>* memory)> played;
        std::function<void()> jumped;  // A state was loaded.
    };
    // Runs the pending frames. Guests may run more or less than `due` to stay in step with the host.
    // Returns the number of frames played.
    int play(Session& session, double dt, int due, const PadState& mine, AudioSink& audio, const Watch* watch = nullptr);
    // Guest only. How much faster or slower to count the frames that are due, on a screen that doesn't
    // run at the speed of the game. Without it whole frames are added or left out.
    double speed() { return bends_ = true, speed_; }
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
    void follow(const std::string& host, const Start& start);

    int resyncs() const { return resyncs_; }
    uint64_t marked() const { return marked_; }
    int64_t frame() const { return frame_; }
    // Received frames that haven't been played yet.
    int behind() const { return int(std::max<int64_t>(sure_ - frame_, 0)); }
    bool leads() const { return leading_; }  // Guest only. Running ahead of the host.

private:
    struct Guest {
        int player = 0;
        enum At { Asked, Opens, Ready, Given, In, Out } at = Asked;
        std::deque<PadState> pads;
        std::map<int64_t, PadState> early;  // Tagged input for the next frames.
        PadState now;
        int64_t heard = -1, acked = -1, sent = -1, tag = -1;
        bool tagged = false;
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
    void say_pads(double dt, const PadState& mine, bool played);
    int follow_frames(Session& session, double dt, int due, AudioSink& audio);
    void load(Session& session);
    void try_rewind(Session& session, const std::vector<uint8_t>& whole);
    void settle(Session& session);
    void advance(Session& session, AudioSink& audio);
    void choose_lead(double dt);
    double missing(int due) const;
    Players input_of(int64_t frame) const;
    const Players& known(int64_t frame) const { return log_[size_t(frame - (sure_ - int64_t(log_.size())))]; }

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
    // States ready to be sent, by guest. Compressing one takes longer than a frame.
    struct Packed {
        std::mutex lock;
        std::vector<std::pair<std::string, std::vector<std::string>>> all;
    };
    std::shared_ptr<Packed> packed_ = std::make_shared<Packed>();
    Worker packer_;
    void send_packed();
    std::deque<Players> past_;  // Recent frames up to frame_, kept for resending.
    static constexpr size_t kPast = 1800;

    // Guest only, from here on.
    std::deque<Players> log_;  // Input confirmed by the host, for the frames up to sure_.
    int64_t sure_ = 0;
    struct Guess {
        Players used;
        std::vector<uint8_t> before, after;  // after: the memory it left, for watch_.
    };
    std::deque<Guess> guesses_;  // Frames up to frame_ that were played before they were confirmed.
    std::vector<Guess> spare_;  // To reuse their memory.
    const Watch* watch_ = nullptr;  // Only during play().
    void watched(const Session& session, Guess* guess = nullptr);
    std::deque<PadState> own_;  // Our input for the frames up to own_to_, not confirmed yet.
    int64_t own_to_ = 0;
    double clock_ = 0;  // Frames due by our own clock.
    struct Sent {
        int64_t tag = -1;
        double clock = 0;
    };
    std::array<Sent, 256> sent_{};
    // Arrival times in frames of clock_, of our input at the host or of frames here.
    struct Recent {
        std::vector<double> all;
        size_t next = 0;
        void add(double v, size_t most);
        void clear() { all.clear(), next = 0; }
        bool enough() const { return all.size() >= 30; }
        // Lowest value, without the `skip` worst and at most `most` below the usual one.
        double low(size_t skip, double most) const;
    };
    Recent recent_;
    bool leading_ = false, rewinds_ = false, tried_ = false;
    // Some cores differ for a moment after loading a state, so only ask for another one after a few
    // wrong hashes in a row, and more each time it doesn't help.
    static constexpr int kPatience = 2;
    int misses_ = 0, patience_ = kPatience;
    double speed_ = 1;
    bool bends_ = false;
    int most_ = 0, deepest_ = 0;  // Frames we can play again without a hitch, usually and at worst.
    int delay_ = 0;  // Frames of delay on our own input, when the host is too far for most_.
    double resume_ = 0, rest_ = 20;  // When to lead again after being too slow, and the seconds to wait.
    double cost_ = 0, deep_ = 0, delayed_ = 0, nudge_ = 0;  // cost_: seconds to play a guessed frame.
    // Memory hashes by frame, from the host and from us. Either one can arrive first.
    std::map<int64_t, uint64_t> marks_, here_;
    void compare();
    std::string state_;
    size_t parts_ = 0, had_ = 0, size_ = 0;
    int64_t state_at_ = -1;
    bool load_ = false, ready_ = false, lost_ = false, direct_ = false;
    // Last inputs sent. They are repeated in every packet to make up for packet loss.
    std::deque<PadState> said_;
    PadState pad_, held_, last_;  // held_: includes presses since the last input sent.
    int64_t seq_ = 0;
    double sample_ = 0, quiet_ = 0, dry_ = 0;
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
