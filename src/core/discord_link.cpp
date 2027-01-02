#include "core/discord_link.hpp"

#ifndef __ANDROID__
#include <cstring>

#include "core/json.hpp"

namespace catui {
namespace {

constexpr int kLinks = 10;  // One socket per running Discord client (stable, canary...).
enum Op { Handshake = 0, Frame = 1, Close = 2, Ping = 3, Pong = 4 };

// Subfolders used by the Flatpak and Snap versions.
const std::vector<std::string>& packaged() {
    static const std::vector<std::string> all = {"app/com.discordapp.Discord", "app/com.discordapp.DiscordCanary", "snap.discord",
                                                 "app/dev.vencord.Vesktop", ".flatpak/dev.vencord.Vesktop/xdg-run"};
    return all;
}

}  // namespace

bool DiscordLink::is_open() const { return link_.is_open(); }
void DiscordLink::close() { link_.close(); }
bool DiscordLink::send(const std::string& json) { return frame(Frame, json); }

bool DiscordLink::open(const std::string& application) {
    for (int i = 0; i < kLinks && !link_.is_open(); ++i) link_.open("discord-ipc-" + std::to_string(i), packaged());
    if (!link_.is_open()) return false;
    in_.clear();
    Json hello = Json::object();
    hello["v"] = 1, hello["client_id"] = application;
    return frame(Handshake, hello.dump());
}

bool DiscordLink::frame(int op, const std::string& json) {
    std::string bytes(8 + json.size(), '\0');
    const uint32_t head[2] = {uint32_t(op), uint32_t(json.size())};
    std::memcpy(bytes.data(), head, 8);
    std::memcpy(bytes.data() + 8, json.data(), json.size());
    return link_.send(bytes);
}

bool DiscordLink::receive(std::vector<std::string>& into) {
    if (!link_.receive(in_)) return false;
    while (in_.size() >= 8) {
        uint32_t head[2];
        std::memcpy(head, in_.data(), 8);
        // Not a Discord socket.
        if (head[1] > (1u << 20)) return link_.close(), false;
        if (in_.size() < 8 + head[1]) break;
        std::string body = in_.substr(8, head[1]);
        in_.erase(0, 8 + head[1]);
        if (head[0] == Ping) frame(Pong, body);
        else if (head[0] == Frame) into.push_back(std::move(body));
        else if (head[0] == Close) {
            log("discord: %s", body.c_str());
            return link_.close(), false;
        }
    }
    return true;
}

}  // namespace catui
#endif
