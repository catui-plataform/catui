#include "core/discord.hpp"

#include <map>

#include "core/json.hpp"

namespace catui {
namespace {

// Application ID from the Godot version (src/discord_rpc.gd).
constexpr const char* kApplication = "1526495705605341185";
constexpr double kAgain = 5;
#ifdef __ANDROID__
constexpr bool kPhone = true;
#else
constexpr bool kPhone = false;
#endif

// The app for Android only knows the pictures of the application by their id.
// See https://discord.com/api/v9/oauth2/applications/<kApplication>/assets.
std::string picture(const std::string& name) {
    static const std::map<std::string, std::string> ids = {{"catui_logo", "1586094788589920326"}, {"platform_android", "1588636997335908553"}};
    const auto it = ids.find(name);
    return !kPhone || name.starts_with("http") ? name : it == ids.end() ? "" : it->second;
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
    if (link_.is_open()) {
        read();
        if (kPhone && !want_ && !dirty_) link_.close();  // It keeps the app of Discord awake.
        return;
    }
    if (!want_) return;
    if (link_.open(kApplication)) ready_ = false, dirty_ = true;
}

void Discord::read() {
    std::vector<std::string> said;
    const bool open = link_.receive(said);
    for (const std::string& one : said) try {
            const Json j = Json::parse(one);
            if (j["evt"].str_or("") == "READY") ready_ = true, send();
            else if (j["evt"].str_or("") == "ERROR") log("discord: %s", j["data"]["message"].str_or("error").c_str());
        } catch (const std::exception&) {
        }
    if (!open) ready_ = false;
}

void Discord::send() {
    if (!dirty_ || !link_.is_open()) return;
    Json args = Json::object();
    args["pid"] = kPhone ? 0 : process_id();  // The app can't look at other processes.
    if (want_) {  // Discord rejects empty strings.
        const Activity& a = *want_;
        Json activity = Json::object(), assets = Json::object(), times = Json::object();
        if (kPhone) activity["name"] = "CATui";  // The app doesn't take it from the application.
        if (!a.details.empty()) activity["details"] = a.details;
        if (!a.state.empty()) activity["state"] = a.state;
        for (const auto& [key, value] : {std::pair<const char*, std::string>{"large_image", picture(a.large_image)}, {"large_text", a.large_text}, {"small_image", picture(a.small_image)}, {"small_text", a.small_text}})
            if (!value.empty()) assets[key] = value;
        // 2 = Details. See "Status Display Types" in the Discord docs.
        if (a.named) activity["status_display_type"] = 2;
        if (assets.size()) activity["assets"] = assets;
        if (a.start) times["start"] = a.start * (kPhone ? 1000 : 1), activity["timestamps"] = times;
        if (!a.party.empty()) {
            Json party = Json::object(), size = Json::array();
            size.push(a.party_size), size.push(a.party_most);
            party["id"] = a.party, party["size"] = size, activity["party"] = party;
        }
        args["activity"] = activity;
    } else if (kPhone) args["activity"] = Json();
    Json command = Json::object();
    command["cmd"] = "SET_ACTIVITY", command["args"] = args, command["nonce"] = std::to_string(++nonce_);
    if (link_.send(command.dump())) dirty_ = false;
    else ready_ = false;
}

}  // namespace catui
