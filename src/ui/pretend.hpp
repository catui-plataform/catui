// Simulated friends for the debug panel and the `party` command, to test the friends and party
// features without a server. They reply to messages, accept invites and send their own. Their
// addresses start with ~ (kMadeUp), and messages to them are never sent to the server
// (FriendsLink::order).
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/party.hpp"

namespace catui {

class App;

class Pretend {
public:
    bool on() const { return on_; }
    bool party() const { return party_; }
    void turn(App& app, bool on);
    // "~luna" joins Luna's party. Anything else creates a new one.
    void enter(App& app, const std::string& code);
    void leave() { party_ = false; }
    void heard(App& app);
    void update(App& app);  // Call once per frame.
    // Triggered from the debug panel.
    void call(App& app);
    void ask(App& app);
    void talk(App& app);
    void come_and_go(App& app);
    void change_game(App& app);
    void play(App& app, int n, const std::string& game);  // Friend n opens it.

private:
    void show(App& app);
    void dress(App& app, Friend& f, int n);  // Gives them a profile page.
    void later(App& app, double seconds, std::function<void()> run);
    Friend* find(const std::string& address);
    PartySetup some_game(App& app);
    bool on_ = false, party_ = false;
    int turn_ = 0;  // Who acts next. Not random, so tests are reproducible.
    std::vector<Friend> friends_, asks_;
    struct Due {
        double at;
        std::function<void()> run;
    };
    std::vector<Due> due_;
};

}  // namespace catui
