// Keeps the saves of the games in the account of the player, the same on all of their devices. Guests only
// have them on the device. Sent after a game closes, and brought when another device sends a newer one,
// before a game opens at the latest. Nothing is done while a game is open.
// Each set of files (library/save_sets) has a version in the account. This device remembers the version it
// has and how the files were then, so it knows which side changed. If both did, the player chooses.
// The requests go through catui_party (core/saves_net.cpp). See docs/architecture.md, Cloud saves.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/party_link.hpp"
#include "core/worker.hpp"
#include "library/save_sets.hpp"

namespace catui {

class App;
struct Game;

// Off: only on this device. Drawn by draw_cloud (ui/widgets).
enum class CloudSave { Off, Sending, Saved };

class CloudSaves {
public:
    ~CloudSaves() { worker_.wait(); }
    void update(App& app);  // Call once per frame.
    static bool on(const App& app);  // Signed in, and not turned off in the settings.

    // For the screen that opens a game. Call it every frame until it answers Go.
    enum class Gate { Go, Wait, Ask };
    Gate before(App& app, const Game& game);
    bool bringing() const { return step_ == Step::Take || step_ == Step::Put; }
    struct Two {
        std::string name;
        int64_t here = 0, there = 0;  // When each was saved.
        std::string device;  // That sent the one in the account.
        int version = 0;
        std::string hash;
    };
    const Two* asked() const;  // While it's Ask.
    void choose(App& app, bool cloud);  // The other one is kept too, in saves_before() or as the previous version.

    struct About {
        CloudSave state = CloudSave::Off;
        std::string text;
        int64_t time = 0;  // When the last one was saved, here or on another device. 0 if there is none.
    };
    About of(const App& app, const Game& game) const;
    About of(const fs::path& save) const;  // A file or folder of Save::paths.
    uint64_t used() const { return used_; }
    uint64_t most() const { return most_; }  // 0 until known.
    const std::map<std::string, uint64_t>& by_console() const { return by_console_; }  // System::id, its part of used().
    unsigned changes() const { return changes_; }
    void stop() { close(); }  // Before another profile is used, since the worker reads the folders of this one.
    // Of one game, now: also brings back what was deleted on this device, and sends again what was deleted
    // from the account. False if it can't be done now, like with a game open.
    bool sync(App& app, const Game& game);
    bool syncing() const { return !asked_.empty(); }
    bool synced() const { return synced_; }  // Whether the last one worked.
    void look_again() { due_ = true, at_ = 0, ++changes_; }  // After changing the settings.

private:
    enum class Step { Idle, Look, Pack, Send, Take, Put };
    struct Theirs {
        int version = 0;
        std::string hash, device;
        int64_t time = 0;
        uint64_t size = 0;  // With the previous version.
        bool gone = false;
    };
    struct Task {
        enum Kind { Up, Same, Down } kind;  // Same: both changed, but maybe to the same thing.
        std::string name;
        int base = 0;
        bool only_copy = false;
    };
    struct Number {
        std::string console, number, game;
    };
    // Made by worker_.
    struct Work {
        std::atomic<bool> done = false;
        std::vector<SaveSet> sets;
        std::map<std::string, std::string> marks;
        std::vector<Number> numbers;
        bool good = false;
        uint64_t size = 0;
        std::string hash;
        Unpacked unpacked = Unpacked::Failed;
    };
    void open(App& app);
    void close();
    void watch(App& app);
    void begin(App& app);
    void plan(App& app);
    void next(App& app);
    void finish(bool good);
    void fail(App& app, const std::string& error);
    void kept(const std::string& name, int version, const SaveSet& set, const std::string& mark);
    void hear();
    void learn();
    bool is_free(App& app) const;
    bool wanted(const App& app, const std::string& name) const;
    bool turned_off(const App& app, const std::string& name) const;  // In all of its games.
    std::vector<std::string> owners(const std::string& name) const;  // Games it's known to be of.
    bool belongs(const std::string& name, const Game& game) const;
    void set_state(const std::string& name, CloudSave state);
    void save_state() const;

    std::string of_;
    Json state_;  // cloud_saves.json
    Step step_ = Step::Idle;
    bool due_ = false, fresh_ = false, connected_ = false;
    uint64_t at_ = 0, since_ = 0;  // ms
    PartyProcess link_;
    std::optional<Json> reply_;
    std::shared_ptr<Work> work_;
    std::deque<Task> tasks_;
    Task task_{Task::Up, ""};
    std::map<std::string, SaveSet> local_;
    std::map<std::string, std::string> marks_;
    std::map<std::string, Theirs> theirs_;
    std::map<std::string, std::string> stems_;  // "<console>/<stem>" to the path of the game.
    std::set<std::string> consoles_;
    std::vector<Number> numbers_;
    std::map<std::string, std::string> known_numbers_;  // By game. Only for worker_.
    std::map<std::string, CloudSave> states_;
    std::map<std::string, int64_t> times_;
    std::map<std::string, std::vector<std::string>> by_game_;
    std::map<std::string, Two> two_;
    std::set<std::string> told_, waits_;
    unsigned changes_ = 0;
    uint64_t used_ = 0, most_ = 0;
    std::map<std::string, uint64_t> by_console_;
    void count_room();
    bool full_ = false;
    std::string asked_;  // Path of the game of sync().
    bool asking_ = false, synced_ = false;  // asking_: this look is the one of sync().
    std::string gate_, gate_console_;
    bool gate_done_ = false;
    struct Session {
        std::string game, console;
        int64_t since = 0;
    };
    std::optional<Session> playing_, played_;
    Worker worker_;
};

}  // namespace catui
