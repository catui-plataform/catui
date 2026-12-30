// Party of up to four players. This only tracks who is in it. Members come from the network
// (core/party_link), or are simulated by the debug panel and the `party` command.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/profiles.hpp"
#include "core/tune.hpp"

namespace catui {

// Busy hides all popups. Hidden also stops others from seeing what the player is doing.
enum class Status { Free, Busy, Hidden, Count };

// Requests the player blocks, as a bit mask. Stored in the account and enforced by the server
// (src/index.js of catui-server).
// Friend requests, party invites, sharing the current game, direct connections.
enum Refuses { kNoAsks = 1, kNoCalls = 2, kNoGame = 4, kNoDirect = 8, kAllRefuses = 15 };

inline std::string handle_text(const std::string& name) { return "@" + name; }

struct Friend {
    std::string id, name;
    Avatar avatar;
    int xp = 0;
    Status status = Status::Free;
    std::string playing;  // Empty while in the menus.
    int seat = 0;  // Player index, 0 is the leader. Players move up when someone leaves.
    std::string handle;  // Account name. Empty for guests.
    std::string address;  // Network address. Empty for guests without one.
    std::string picture;  // Hash of a custom picture. Empty if they use a cat.
    bool here = false;  // Friends only: online right now.
    std::string page = "";  // Friends only: hash of their profile page. Empty if there is none.
    std::vector<std::string> tags = {};  // given by the server, like "founder"
    int banner = 0;  // One of profile_banners(). A custom cover comes with the page.
    const std::string& key() const { return address.empty() ? id : address; }
};

struct PartySetup {
    // Coop: one game shared by everyone. Online: the game's own multiplayer (not implemented yet).
    // Grid: the same game for everyone, each one playing their own and seeing the screens of the others
    // (ui/party_grid). The server stores the number.
    enum Mode { Coop, Online, Grid, kModes } mode = Coop;
    std::string game, system;  // Empty if no game was chosen.
    bool operator==(const PartySetup&) const = default;
};

struct Said {
    Friend who;
    std::string text;
    std::string with;  // Key of the friend. Empty for the party chat.
    bool mine = false, news = false;
    std::string hour = "";
    // Set by Party::hear. song: if the text has the code of one. words: the text without it.
    Tune song = {};
    std::string words = "";
    unsigned id = 0;
};

class Party {
public:
    // Messages kept per conversation, only while CATui is open. The party chat is cleared with the
    // party.
    static constexpr size_t kKept = 200;
    const std::vector<Said>& chat() const { return chat_; }
    void hear(Said s);
    PartySetup setup;
    std::string leader;  // Empty if we are the leader.
    int mine = 0;
    void number();
    int unread() const;
    int unread(const std::string& with) const;
    void seen(const std::string& with) { unread_.erase(with); }
    // Conversation with the most recent unread message, or nullptr.
    const std::string* newest_unread() const;
    static constexpr int kMost = 4;
    const std::vector<Friend>& friends() const { return friends_; }
    int count() const { return int(friends_.size()) + 1; }
    bool full() const { return count() >= kMost; }
    Friend* find(const std::string& id);
    bool join(Friend f);  // Returns false if the party is full or they are already in it.
    bool leave(const std::string& id);
    void clear();

private:
    std::vector<Friend> friends_;
    std::vector<Said> chat_;
    unsigned ids_ = 0;
    std::map<std::string, int> unread_;
};

inline const std::string kMadeUp = "~";  // Address prefix of simulated friends (ui/pretend).
Friend made_up_friend(int n);  // Always returns the same friend for the same n.

}  // namespace catui
