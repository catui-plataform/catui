// Online account linked to a profile: name, avatar, experience, friends and the profile page
// (ui/page_share), and the saves (ui/cloud_saves). Games are never uploaded. Players without an account are guests, and
// the server keeps nothing about them.
// Requests go through catui_party (account_net.cpp). Only the session token is stored on disk,
// never the password.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "core/json.hpp"
#include "core/party_link.hpp"
#include "core/platform.hpp"

namespace catui {

struct Account {
    std::string token;  // Session token. Empty for guests.
    std::string name;  // Account name, not the profile name.
    bool discord = false;
    bool password = true;  // False for accounts created with Discord, until a password is set.
    // Version of the profile card we have. The server sends a newer one if there is one.
    int version = 0;
    std::string page;  // Hash of the profile page we last sent. Empty if there is none.
    int64_t rename_at = 0;  // Unix time when the name can be changed again.
    std::vector<std::string> tags;
    int rename_wait() const;  // In seconds, 0 if it can be changed now.
    bool in() const { return !token.empty(); }
    void load();
    void save() const;
};

constexpr int kAccountName = 16, kLeastPassword = 8, kPassword = 40, kRecovery = 16;

class AccountLink {
public:
    struct Answer {
        // register, enter, recover, discord, name, password, rename, untie, leave or forget.
        std::string did;
        // Empty on success. Otherwise: taken, name (invalid or missing, `like` has a suggestion),
        // wrong, wait, soon, often, denied (on the Discord page), late, tied, off, offline...
        std::string error;
        int seconds = 0;
        std::string like;
        std::string recovery;  // Password recovery code. Only sent once.
        bool made = false;
        Account account;
        std::optional<Friend> card;
        int banner = 0;
        std::string picture;
    };
    void make(const std::string& name, const std::string& password) { ask("", "register", {{"name", name}, {"password", password}}); }
    void enter(const std::string& name, const std::string& password) { ask("", "enter", {{"name", name}, {"password", password}}); }
    void recover(const std::string& name, const std::string& code, const std::string& password) { ask("", "recover", {{"name", name}, {"recovery", code}, {"password", password}}); }
    // Signs in or registers with Discord. Open the URL returned by take_page() in the browser.
    void discord();
    // Links Discord to the account. The password is required, so a stolen session can't be used to
    // keep access to the account.
    void tie(const Account& to, const std::string& password) { ask(to.token, "discord", {{"portuguese", portuguese()}, {"name", to.name}, {"password", password}}); }
    void name(const std::string& chosen);
    bool knows() const { return link_.runs(); }
    // Accounts without a password have to confirm through Discord.
    void change(const Account& of, const std::string& old, const std::string& password) {
        ask(of.token, "password", {{"name", of.name}, {"old", old}, {"password", password}, {"browser", !of.password}, {"portuguese", portuguese()}});
    }
    // Ends the other sessions. Accounts without a password have to confirm through Discord.
    void rename(const Account& of, const std::string& to, const std::string& password) {
        ask(of.token, "rename", {{"name", of.name}, {"to", to}, {"password", password}, {"browser", !of.password}, {"portuguese", portuguese()}});
    }
    void untie(const std::string& token) { ask(token, "untie", {}); }
    // Deletes everything the server has about the account. Accounts without a password have to
    // confirm through Discord.
    void forget(const Account& of, const std::string& password) {
        ask(of.token, "forget", {{"name", of.name}, {"password", password}, {"browser", !of.password}, {"portuguese", portuguese()}});
    }
    void leave(const std::string& token) { ask(token, "leave", {}); }
    void stop() { link_.stop(), waits_ = false; }
    bool waits() const { return waits_; }
    std::optional<Answer> update();
    struct Page {
        std::string url, app;  // app: the same in the app of Discord, or empty.
    };
    Page take_page() { return std::exchange(page_, {}); }

private:
    void ask(const std::string& key, const char* what, Json::Object with);
    bool write(const char* what, Json::Object with);
    PartyProcess link_;
    bool waits_ = false;
    Page page_;
};

}  // namespace catui
