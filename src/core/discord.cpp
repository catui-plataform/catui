#include "core/discord.hpp"

#include <cstring>

#include "core/json.hpp"

namespace catui {
namespace {

// Application ID from the Godot version (src/discord_rpc.gd).
constexpr const char* kApplication = "1526495705605341185";
constexpr double kAgain = 5;
constexpr int kLinks = 10;  // One socket per running Discord client (stable, canary...).
enum Op { Handshake = 0, Frame = 1, Close = 2, Ping = 3, Pong = 4 };

// Subfolders used by the Flatpak and Snap versions.
const std::vector<std::string>& packaged() {
    static const std::vector<std::string> all = {"app/com.discordapp.Discord", "app/com.discordapp.DiscordCanary", "snap.discord",
                                                 "app/dev.vencord.Vesktop", ".flatpak/dev.vencord.Vesktop/xdg-run"};
    return all;
}

}  // namespace

void Discord::show(std::optional<Activity> activity) {
    if (activity == want_) return;
    want_ = std::move(activity), dirty_ = true;
    if (ready_) send();
}

void Discord::tick(double now) {
    if (now < next_) return;
    next_ = now + (link_.is_open() ? 1 : kAgain);
    if (link_.is_open()) return read();
    if (!want_) return;
    for (int i = 0; i < kLinks && !link_.is_open(); ++i) link_.open("discord-ipc-" + std::to_string(i), packaged());
    if (!link_.is_open()) return;
    ready_ = false, in_.clear(), dirty_ = true;
    Json hello = Json::object();
    hello["v"] = 1, hello["client_id"] = kApplication;
    frame(Handshake, hello.dump());
}

void Discord::frame(int op, const std::string& json) {
    std::string bytes(8 + json.size(), '\0');
    const uint32_t head[2] = {uint32_t(op), uint32_t(json.size())};
    std::memcpy(bytes.data(), head, 8);
    std::memcpy(bytes.data() + 8, json.data(), json.size());
    if (!link_.send(bytes)) ready_ = false;
}

void Discord::read() {
    if (!link_.receive(in_)) return void(ready_ = false);
    while (in_.size() >= 8) {
        uint32_t head[2];
        std::memcpy(head, in_.data(), 8);
        // Not a Discord socket.
        if (head[1] > (1u << 20)) return link_.close(), void(ready_ = false);
        if (in_.size() < 8 + head[1]) return;
        const std::string body = in_.substr(8, head[1]);
        in_.erase(0, 8 + head[1]);
        if (head[0] == Ping) frame(Pong, body);
        else if (head[0] == Close) {
            log("discord: %s", body.c_str());
            return link_.close(), void(ready_ = false);
        } else if (head[0] == Frame) {
            Json j;
            try {
                j = Json::parse(body);
            } catch (const std::exception&) {
                continue;
            }
            if (j["evt"].str_or("") == "READY") ready_ = true, send();
            else if (j["evt"].str_or("") == "ERROR") log("discord: %s", j["data"]["message"].str_or("error").c_str());
        }
    }
}

void Discord::send() {
    if (!dirty_ || !link_.is_open()) return;
    Json args = Json::object();
    args["pid"] = process_id();
    if (want_) {  // Discord rejects empty strings.
        const Activity& a = *want_;
        Json activity = Json::object(), assets = Json::object(), times = Json::object();
        if (!a.details.empty()) activity["details"] = a.details;
        if (!a.state.empty()) activity["state"] = a.state;
        for (auto [key, value] : {std::pair{"large_image", &a.large_image}, {"large_text", &a.large_text}, {"small_image", &a.small_image},
                                  {"small_text", &a.small_text}})
            if (!value->empty()) assets[key] = *value;
        // 2 = Details. See "Status Display Types" in the Discord docs.
        if (a.named) activity["status_display_type"] = 2;
        if (assets.size()) activity["assets"] = assets;
        if (a.start) times["start"] = a.start, activity["timestamps"] = times;
        if (!a.party.empty()) {
            Json party = Json::object(), size = Json::array();
            size.push(a.party_size), size.push(a.party_most);
            party["id"] = a.party, party["size"] = size, activity["party"] = party;
        }
        args["activity"] = activity;
    }
    Json command = Json::object();
    command["cmd"] = "SET_ACTIVITY", command["args"] = args, command["nonce"] = std::to_string(++nonce_);
    frame(Frame, command.dump());
    if (link_.is_open()) dirty_ = false;
}

}  // namespace catui
