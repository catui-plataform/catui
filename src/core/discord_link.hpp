// Way to the Discord of this device, in JSON messages. On a computer it's the "discord-ipc-N" socket of the
// program. On Android it's the service of its app (platforms/android/discord_link.cpp). Never blocks.
#pragma once
#include <string>
#include <vector>

#include "core/platform.hpp"

namespace catui {

class DiscordLink {
public:
    DiscordLink() = default;
    DiscordLink(const DiscordLink&) = delete;
    DiscordLink& operator=(const DiscordLink&) = delete;
    ~DiscordLink() { close(); }
    // Returns false if Discord isn't there. It says READY once it accepts the application.
    bool open(const std::string& application);
    bool is_open() const;
    void close();
    bool send(const std::string& json);
    bool receive(std::vector<std::string>& into);  // Returns false if it was closed.

private:
#ifndef __ANDROID__
    bool frame(int op, const std::string& json);
    LocalLink link_;
    std::string in_;
#else
    bool open_ = false;
#endif
};

}  // namespace catui
