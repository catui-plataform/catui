#include "core/account.hpp"

#include <algorithm>
#include <ctime>
#include <system_error>
#include <vector>

#include "core/platform.hpp"
#include "core/profiles.hpp"

namespace catui {

static fs::path file() { return profile_config_dir() / "account.json"; }

void Account::load() {
    *this = {};
    try {
        const std::string text = read_text(file());
        if (text.empty()) return;
        const Json j = Json::parse(text);
        token = j["token"].str_or(""), name = j["name"].str_or(""), discord = j["discord"].as_bool(), password = j["password"].as_bool(true), version = int(j["version"].as_int()), page = j["page"].str_or(""), rename_at = int64_t(j["rename_at"].as_int());
        if (j["tags"].is_array())
            for (const Json& tag : j["tags"].arr()) tags.push_back(tag.str_or(""));
    } catch (const std::exception& e) {
        log("account.json: %s", e.what());
    }
}

int Account::rename_wait() const { return int(std::max<int64_t>(0, rename_at - int64_t(std::time(nullptr)))); }

void Account::save() const {
    std::error_code ec;
    if (!in()) return void(fs::remove(file(), ec));
    Json j = Json::object();
    j["token"] = token, j["name"] = name, j["discord"] = discord, j["password"] = password, j["version"] = version, j["page"] = page, j["rename_at"] = rename_at, j["tags"] = Json(Json::Array(tags.begin(), tags.end()));
    const std::string text = j.dump(2);
    if (write_file(file(), text.data(), text.size(), true)) fs::permissions(file(), fs::perms::owner_read | fs::perms::owner_write, ec);
}

bool AccountLink::write(const char* what, Json::Object with) {
    with["do"] = what;
    return waits_ = link_.write(Json(std::move(with)).dump());
}
void AccountLink::ask(const std::string& key, const char* what, Json::Object with) {
    waits_ = true;  // If it failed to start, update() reports it as offline.
    if (link_.start("account", key)) write(what, std::move(with));
    waits_ = true;
}
void AccountLink::discord() { ask("", "discord", {{"portuguese", portuguese()}}); }
void AccountLink::name(const std::string& chosen) { write("name", {{"name", chosen}}), waits_ = true; }

std::optional<AccountLink::Answer> AccountLink::update() {
    if (!waits_) return {};
    std::vector<std::string> lines;
    const bool goes_on = link_.read(lines);
    for (const std::string& line : lines) try {
            const Json j = Json::parse(line);
            if (j["type"].str_or("") == "open") {
                if (const std::string url = j["url"].str_or(""); url.rfind("http", 0) == 0) page_ = {url, j["app"].str_or("")};
                continue;
            }
            if (j["type"].str_or("") != "answer") continue;
            Answer out;
            out.did = j["did"].str_or(""), out.error = j["error"].str_or(""), out.seconds = int(j["seconds"].as_int()), out.like = j["like"].str_or("");
            out.recovery = j["recovery"].str_or(""), out.made = j["made"].as_bool();
            out.account = {j["token"].str_or(""), j["name"].str_or(""), j["discord"].as_bool(), j["password"].as_bool(true), int(j["version"].as_int())};
            if (j["card"].is_object()) out.card = friend_of(j["card"]), out.banner = int(j["card"]["banner"].as_int());
            if (out.picture = from_base64(j["picture"].str_or("")); out.picture.size() != size_t(FriendsLink::kSide * FriendsLink::kSide * 3)) out.picture.clear();
            waits_ = false;
            // Keep the Discord identity until the user has a name, even if a name is taken or the
            // request fails.
            const bool named = out.did == "name" ? !out.error.empty() && out.error != "old" : out.did == "discord" && out.error == "name";
            if (!named) link_.stop();
            return out;
        } catch (const std::exception& e) {
            log("account: %s", e.what());
        }
    if (goes_on) return {};
    stop();
    Answer out;
    return out.error = "offline", out;
}

}  // namespace catui
