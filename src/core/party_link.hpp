// Party and friends over the network. The connection to the server (catui-server, a separate
// repository) is handled by a child process, catui_party (party_net.cpp), so CATui never blocks on
// the network or links against curl.
// They exchange one JSON object per line.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/party.hpp"
#include "core/shared_page.hpp"

struct SDL_Process;

namespace catui {

inline constexpr const char* kPartyProgram = "catui_party";
inline constexpr const char* kPartyServer = "wss://api.catui.xyz";
// Overrides the server address. Used by the tests.
inline constexpr const char* kPartyServerVariable = "CATUI_PARTY_SERVER";
constexpr int kPartyCode = 6, kPartySaid = 200;

// Wrapper around the catui_party process.
class PartyProcess {
public:
    PartyProcess() = default;
    PartyProcess(const PartyProcess&) = delete;
    PartyProcess& operator=(const PartyProcess&) = delete;
    ~PartyProcess() { stop(); }
    // to: "new", a party code, "me", "account", "saves" or "achievements".
    bool start(const std::string& to, const std::string& key);
    void stop();
    bool runs() const { return process_; }
    // Anything that doesn't fit in the pipe is sent on the next call.
    bool write(const std::string& line);
    bool read(std::vector<std::string>& lines);  // Returns false once the process has exited.

private:
    void flush();
    SDL_Process* process_ = nullptr;
    std::string in_, out_;
};

// Friends of the player and messages from them. Reconnects automatically.
class FriendsLink {
public:
    enum class What { Said, Called, Asked, Befriended, Answer };
    struct News {
        What what;
        Friend from;
        // Message text, party code of an invite, or the result of a request (src/index.js of
        // catui-server).
        std::string text;
        bool friends = false;  // Result of a friend request, not of a message.
    };
    bool open(const std::string& key) { return link_.start("me", key); }
    void close();
    bool on() const { return link_.runs(); }
    bool known() const { return known_; }
    // Sends our profile card to our friends, if it changed. seen is the version of the card we have
    // (core/account).
    void tell(const Friend& me, int banner, int refuses, int seen);
    void befriend(const std::string& name) { order("befriend", "name", name); }
    void befriend_address(const std::string& address) { order("befriend", "address", address); }
    void accept(const std::string& address) { order("accept", "address", address); }
    void refuse(const std::string& address) { order("refuse", "address", address); }
    void unfriend(const std::string& address) { order("unfriend", "address", address); }
    void say(const std::string& address, const std::string& text) { order("say", "to", address, "text", text); }
    void call(const std::string& address, const std::string& code) { order("invite", "to", address, "code", code); }
    // Custom pictures are sent as raw pixels, so we never decode an image file from another
    // computer.
    static constexpr int kSide = 32;
    static std::string mark_of(const std::string& pixels);
    // Sets our picture, if it changed. Pass empty strings for none.
    void show(const std::string& mark, const std::string& pixels);
    // nullptr until the picture arrives
    const std::string* picture_of(const Friend& f);
    // Sends our profile page. The server asks for the pieces it doesn't have, and take_kept returns
    // its hash once everything was stored.
    void publish(SharedPage page);
    bool publishing() const { return !sending_.of.empty(); }
    std::string take_kept() { return std::exchange(kept_, {}); }
    // Requests the page of a friend, if we don't have it or it changed. Call it while it's visible.
    void visit(const Friend& f);
    // Returns nullptr until it arrives. While a new version is on its way, this is the old one.
    const SharedPage* page_of(const Friend& f) const;
    void make_up_page(const std::string& address, SharedPage page);
    // Adds simulated friends (ui/pretend). Requests to them are never sent.
    void make_up(std::vector<Friend> friends, std::vector<Friend> asks);
    struct Order {
        std::string what, to, text;
    };
    std::vector<Order> take_made_up();
    std::vector<News> update();
    // Profile card stored on the server, if it is newer than ours.
    struct Card {
        int version = 0;
        std::optional<Friend> newer;
        int banner = 0, refuses = 0;
        bool discord = false;
        std::string name;  // Account name.
        int rename = 0;  // Seconds until it can be changed.
        std::vector<std::string> tags;
    };
    std::optional<Card> take_card() { return std::exchange(card_, {}); }
    // What the account keeps for the other devices of the player (ui/account_sync). Its versions, by
    // name, or nothing if the server doesn't have it. Cleared when it's lost.
    const std::map<std::string, int>& saved_versions() const { return saved_versions_; }
    void ask_saved(const Json& what) { known_ ? void(link_.write(what.dump())) : void(); }
    std::vector<Json> take_saved() { return std::exchange(saved_, {}); }  // Its answers.
    // Saves another device sent to the account: name and version.
    std::vector<std::pair<std::string, int>> take_new_saves() { return std::exchange(new_saves_, {}); }
    bool took_over() { return std::exchange(over_, false); }
    const std::string& address() const { return address_; }  // Empty until known.
    const std::string& name() const { return name_; }
    const std::vector<Friend>& friends() const { return friends_; }
    const std::vector<Friend>& asks() const { return asks_; }
    const Friend* find(const std::string& address) const;

private:
    std::string shown_;
    struct Picture {
        std::string pixels;
        uint64_t next = 0;  // ms
        int tries = 0;
    };
    std::map<std::string, Picture> pictures_;  // by hash
    void lost();
    void order(const char* type, const char* a, const std::string& av, const char* b = nullptr, const std::string& bv = "");
    void sort();
    SharedPage sending_;
    std::string kept_;
    struct Visit {
        std::string asked;  // Hash of the page that was requested last.
        std::optional<SharedPage> page;
        uint64_t used = 0;
    };
    static constexpr size_t kVisits = 8;
    std::map<std::string, Visit> visits_;  // By address.
    uint64_t uses_ = 0;
    PartyProcess link_;
    bool known_ = false, over_ = false;
    std::map<std::string, int> saved_versions_;
    std::vector<Json> saved_;
    std::vector<std::pair<std::string, int>> new_saves_;
    std::optional<Card> card_;
    std::string name_, told_, address_;
    std::vector<Friend> friends_, asks_, made_up_, made_up_asks_;
    std::vector<Order> made_up_orders_;
};

class PartyLink {
public:
    enum class State { Off, Opening, On, Lost };
    enum class End { None, NoSuch, Full, Often, Spent, Offline };

    // Joins a party, or creates one if code is empty. key is the session token, empty for guests.
    bool open(const std::string& code, const std::string& key);
    void leave();
    void tell(const Friend& me);
    // Sends a message to the party, or to a single member. It shows up in take_said() once the
    // server has relayed it.
    void say(const std::string& text, const std::string& to = "");
    void set(const PartySetup& setup);  // Only the leader can change this.
    // Call once per frame. Returns true if the members, the code or the state changed.
    bool update();

    State state() const { return state_; }
    bool on() const { return state_ != State::Off; }
    const std::string& code() const { return code_; }
    const PartySetup& setup() const { return setup_; }
    const std::string& leader() const { return leader_; }  // Empty if we are the leader.
    const std::vector<Friend>& others() const { return others_; }
    struct Words {
        std::string id, text;  // Empty if it was sent by us.
        std::string with;  // Empty for the party chat.
    };
    std::vector<Words> take_said();
    int mine() const { return mine_; }  // Our player index, 0 is the leader.
    // Raw netplay lines, see core/party_net.cpp for the format.
    void raw(const std::string& line) { state_ == State::On ? void(link_.write(line)) : void(); }
    std::vector<std::string> take_raw() { return std::exchange(raw_, {}); }
    End took_end();

private:
    bool hear(const std::string& line);
    PartyProcess link_;
    State state_ = State::Off;
    End end_ = End::None;
    std::string code_, told_, me_, leader_;
    PartySetup setup_;
    std::vector<Words> said_;
    std::vector<std::string> raw_;
    int mine_ = 0;
    std::vector<Friend> others_;
};

Friend friend_of(const Json& card);
std::string party_key();  // random 16 digit ID
std::string guest_name();  // Random name for players without an account, like guest1234.
// Normalizes a typed party code. Returns an empty string if it's not valid.
std::string party_code(std::string_view typed);

}  // namespace catui
