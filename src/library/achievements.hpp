// RetroAchievements: the account of the profile, which games have achievements, and the ones earned while
// a core runs. Uses rcheevos, whose requests go through catui_party (core/achievements_net), so nothing
// waits on the network. The password is only used to sign in, the token is what is kept.
// What is earned is written to disk before it's sent, so it isn't lost if the connection or CATui goes away.
// Everything runs on the main thread except for what goes to worker_, and the frames of a core that emulates in a
// thread of its own (Session::on_frame): what happens in them waits for update() in done_.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/party_link.hpp"
#include "core/worker.hpp"
#include "library/library.hpp"

struct rc_client_t;
struct rc_client_event_t;
struct rc_api_request_t;

namespace catui {

class Session;

struct Achievement {
    uint32_t id = 0;
    std::string title, text;  // In English, they are written by the community.
    std::string badge;  // Name of its picture, see Achievements::badge.
    int points = 0;
    float rarity = 0;  // Percentage of the players who have it.
    bool won = false, hardcore = false;
    int now = 0, of = 0;  // Progress. of is 0 if it has none.
    int part = 0;  // Index in AchievementSet::parts.
};

struct AchievementCount {
    int won = 0, of = 0;
    bool whole() const { return of > 0 && won >= of; }
};

struct Leaderboard {
    uint32_t id = 0;
    std::string title, text;
    int part = 0;
};

// The server chooses the subsets, by the file of the game and what the player set on the site. They are all
// earned at once.
struct AchievementSet {
    struct Part {
        uint32_t id = 0, game = 0;  // game: the one its unlocks are asked by.
        std::string title;  // Empty for the main set.
    };
    std::vector<Achievement> all;
    std::vector<Leaderboard> boards;
    std::vector<Part> parts;  // The main set first, if the file has it.
    AchievementCount count(int part) const;
    int points(int part) const;
    int points_won(int part) const;
};

// The best of a leaderboard, and the player in it.
struct BoardTop {
    struct Entry {
        std::string name, score;
        int rank = 0;
    };
    std::optional<Entry> best, mine;
    int of = 0;
};

struct AchievementRules {
    bool hardcore = false;
    bool encore = false;  // The ones already earned can be earned again.
    bool unofficial = false;  // Also the ones still being tested.
    bool on = true;
};

class Achievements {
public:
    Achievements();
    Achievements(const Achievements&) = delete;
    Achievements& operator=(const Achievements&) = delete;
    ~Achievements();

    // The server only accepts hardcore from the programs it has approved, and CATui isn't one of them yet.
    // Until then it's only for trying it (F8).
    static constexpr bool kApproved = false;
    static inline bool trying = false;
    static bool has_hardcore() { return kApproved || trying; }

    // Account. trouble has the reason after a failed enter().
    bool in() const { return !token_.empty(); }
    bool entering() const { return entering_; }
    const std::string& name() const { return name_; }
    int points() const { return points_; }
    void enter(const std::string& name, const std::string& password);
    void leave();
    std::string trouble;

    // Only the consoles and cores that RetroAchievements accepts.
    static bool supports(const Game& game);
    static bool runs_on(const std::string& core);
    std::optional<AchievementCount> count(const Game& game) const;  // Empty if it has none, or not known yet.
    const AchievementSet* set(const Game& game) const;  // Null until it's known, see want().
    void want(const Game& game, bool again = false);  // Brings its achievements, from the disk first.
    std::string page(const Game& game) const;  // On the site, where the subsets are chosen. Empty if it has none.
    const BoardTop* board(uint32_t id) const;  // Null until it's here, see want_board().
    void want_board(uint32_t id);
    fs::path badge(const std::string& name);  // Downloads it. Empty until it's here.
    // Everything is asked for only once, even if it fails, until this is called.
    void refresh() { asked_progress_.clear(), asked_library_.clear(), asked_sets_.clear(), boards_.clear(), settled_ = false; }
    bool busy() const { return !waiting_.empty(); }
    unsigned changes() const { return changes_; }  // Of counts and sets.
    unsigned badges() const { return badges_; }  // Incremented when one arrives.

    // The open game. Call frame() after each one the core runs. memory: the one of an earlier frame, by
    // Session::keep_memory.
    void open(const Game& game, Session& session, const AchievementRules& rules);
    void close(const Session* of = nullptr);  // Only if it's the one open, when given.
    void frame(const std::vector<uint8_t>* memory = nullptr);
    bool playing() const { return game_; }  // False until the game is identified.
    void reset();
    // For the emulators that earn them by themselves (PCSX2). Call it before opening one.
    void lend(const Game& game, const AchievementRules& rules);
    // No states are loaded, no options it refuses are changed, and the game can't be paused again right
    // away. True from the start, before the game is identified.
    bool hardcore() const { return session_ && hardcore_; }
    void follow(const AchievementRules& rules);  // While it runs. Turning hardcore on starts it over.
    bool can_pause();  // Only call it to pause.
    std::string refuses(const std::string& key, const std::string& value) const;  // See Session::refuses_hardcore.
    std::vector<uint8_t> state() const;  // Progress of each one, to keep beside a save state.
    void restore(const std::vector<uint8_t>& state);  // Empty starts them over.

    struct Event {
        // Restart: the game has to be reset, hardcore was turned on. Refused: hardcore isn't possible here, text
        // has the option. Complete: text has the subset, if it was one. Board: of a leaderboard, text is empty when it starts, then the score.
        enum Kind { Started, Won, Complete, Progress, Challenge, Board, Restart, Refused, Offline, Online, SignedOut } kind;
        Achievement what;
        AchievementCount count;
        std::string text = "";
    };
    std::vector<Event> take_events() { return std::exchange(events_, {}); }

    // idle: no game is open, so the ones of the library can be identified.
    void update(const std::vector<Game>& games, unsigned library_changes, bool idle);

private:
    using Done = std::function<void(int status, const std::string& body)>;
    struct File {
        int64_t size = 0, time = 0;  // time in seconds
        unsigned console = 0;
        std::string hash;  // Empty if it can't be identified.
    };
    struct Console {
        int64_t asked = 0;
        std::map<std::string, uint32_t> games;  // By hash, 0 for none. Only those of the library.
    };
    // Earned, until the server has it.
    struct Waiting {
        bool board = false, hardcore = false;
        uint32_t id = 0;
        int score = 0;
        std::string hash;  // Of the game.
        int64_t when = 0;
        bool ours = false;  // rc_client tries it again by itself, as long as it's open.
    };
    void load();
    void load_waiting();
    void save_waiting() const;
    std::string seal(const std::string& text) const;
    Done keep_waiting(const std::string& post, Done done);
    void send_waiting();
    void save_account() const;
    void save_progress() const;
    void put_kept(uint32_t game);
    void save_known() const;
    void forget();
    void send(const rc_api_request_t& request, Done done);
    void send(Json request, Done done);
    void hear();
    void work(std::function<std::function<void()>()> job);  // The function it returns runs on the main thread.
    void identify(const std::string& path, unsigned console, std::function<void()> then = {});
    void look(const std::vector<Game>& games);
    void ask_library(unsigned console);
    void ask_progress(unsigned console);
    void ask_set(uint32_t id, const std::string& hash);
    void ask_won(uint32_t id, uint32_t part, bool hardcore);
    uint32_t id_of(const Game& game) const;
    void start();
    void begin(const std::string& hash);
    void opened(int result, const char* error);
    void sync();
    // rc_client_event_t, whose pointers are only good during its call.
    struct Told {
        uint32_t type = 0, subset = 0;
        Achievement what;  // Or the leaderboard.
        AchievementCount place;
        std::string text;
    };
    static Told told_of(const rc_client_event_t& event);
    void happened(const Told& event);
    void frame_apart();
    void later(std::function<void()> job);  // For update().
    void catch_up();
    void keep_user();
    std::string agent() const;

    std::string of_;  // Profile of everything below.
    std::string name_, token_;
    int points_ = 0;
    bool entering_ = false;

    std::map<std::string, File> files_;
    std::map<unsigned, Console> consoles_;
    std::map<uint32_t, AchievementCount> counts_;
    std::map<uint32_t, AchievementSet> sets_;
    std::map<uint32_t, std::map<uint32_t, std::pair<int, int>>> parts_;  // Progress of those not earned yet, by game.
    std::map<uint32_t, std::map<uint32_t, bool>> won_;  // The ones earned, by game. True in hardcore.
    std::set<uint32_t> asked_sets_;
    std::set<unsigned> asked_progress_, asked_library_;
    std::map<std::string, bool> pictures_;  // False while it's being downloaded.
    unsigned changes_ = 0, badges_ = 0, library_ = ~0u;
    std::vector<std::pair<std::string, unsigned>> unseen_;  // Files of the library to identify.
    std::set<std::string> seen_;
    bool working_ = false, settled_ = false;  // settled_: nothing left to ask about the library.

    std::vector<Waiting> earned_;
    uint64_t again_at_ = 0;  // Ticks.
    bool sending_ = false, sent_ = false;
    std::map<uint32_t, std::optional<BoardTop>> boards_;  // Empty while it's being asked for.

    PartyProcess net_;
    std::map<int, Done> waiting_;
    int next_ = 0;
    double quiet_ = 0;

    rc_client_t* client_ = nullptr;
    Session* session_ = nullptr;
    std::string core_, playing_;  // playing_: path of the open game.
    const std::vector<uint8_t>* memory_ = nullptr;  // Only during frame().
    unsigned console_ = 0;
    uint32_t game_ = 0;  // Id of the open game, once it's loaded.
    std::atomic<bool> ran_ = false;
    bool apart_ = false;  // The frames come from the thread of the core.
    mutable std::recursive_mutex engine_;  // client_, game_, session_ and mapped_ while apart_.
    bool mapped_ = false, signing_ = false, hardcore_ = false, wanted_ = false;  // wanted_: last asked for by follow().
    std::vector<Event> events_;

    std::mutex lock_;
    std::vector<std::function<void()>> done_;
    Worker worker_;  // Last, so it stops before the rest is gone.
};

}  // namespace catui
