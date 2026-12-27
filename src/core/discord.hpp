// Discord Rich Presence, over the local IPC socket. Uses the same application as the Godot version,
// so its images are already uploaded. Never blocks. If Discord is not running, it tries again every
// few seconds.
#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "core/platform.hpp"

namespace catui {

struct Activity {
    std::string details, state;
    std::string large_image, large_text;
    std::string small_image, small_text;
    bool named = false;  // Show "Playing <details>" instead of the application name.
    int64_t start = 0;
    std::string party = "";
    int party_size = 0, party_most = 0;
    bool operator==(const Activity&) const = default;
};

class Discord {
public:
    void show(std::optional<Activity> activity);  // Pass nullopt to clear the activity.
    void tick(double now);  // Call once per frame, with the app time in seconds.

private:
    void frame(int op, const std::string& json);
    void read();
    void send();
    LocalLink link_;
    std::string in_;
    bool ready_ = false;
    std::optional<Activity> want_;
    bool dirty_ = true;
    double next_ = 0;
    int nonce_ = 0;
};

}  // namespace catui
