#include "core/profiles.hpp"

#include <algorithm>
#include <cstdlib>

#include "core/json.hpp"

namespace catui {

static std::string g_folder;  // Relative to profiles/. Empty for the root profile.

fs::path profile_folder(const Profile& p) { return p.root ? config_dir() : config_dir() / "profiles" / p.id; }
fs::path profile_config_dir() { return g_folder.empty() ? config_dir() : config_dir() / "profiles" / g_folder; }
fs::path profile_data_dir() { return g_folder.empty() ? data_dir() : data_dir() / "profiles" / g_folder; }

static fs::path index_file() { return config_dir() / "profiles.json"; }

static std::vector<Profile> listed(const Json& j) {
    std::vector<Profile> all;
    if (!j["profiles"].is_array()) return all;
    for (const Json& p : j["profiles"].arr()) {
        Profile it{p["id"].str_or(""), p["name"].str_or(""), {}, p["root"].as_bool(false)};
        Avatar& a = it.avatar;
        a.face = int(p["face"].as_int()), a.fur = int(p["fur"].as_int()), a.marks = int(p["marks"].as_int());
        a.color = int(p["color"].as_int()), a.back = int(p["back"].as_int()), a.picture = p["picture"].as_bool(false);
        it.banner = int(p["banner"].as_int());
        it.xp = std::max(0, int(p["xp"].as_int()));
        if (!it.id.empty()) all.push_back(it);
    }
    return all;
}

void Profiles::refresh() {
    std::vector<Profile> now;
    try {
        const std::string text = read_text(index_file());
        if (text.empty()) return;
        now = listed(Json::parse(text));
    } catch (const std::exception& e) {
        return log("profiles.json: %s", e.what());
    }
    if (const Profile* me = active()) {
        const auto it = std::find_if(now.begin(), now.end(), [&](const Profile& p) { return p.id == me->id; });
        if (it != now.end()) *it = *me;
        else now.push_back(*me);
    }
    all_ = std::move(now);
}

void Profiles::load() {
    all_.clear(), active_.clear();
    Json j;
    try {
        if (std::string text = read_text(index_file()); !text.empty()) j = Json::parse(text);
    } catch (const std::exception& e) {
        log("profiles.json: %s", e.what());
    }
    if (j["profiles"].is_array()) {
        all_ = listed(j);
        if (!all_.empty()) use(j["last"].str_or(all_[0].id));
        return;
    }
    std::string text = read_text(config_dir() / "config.json");
    if (text.empty()) return;
    std::string name;
    try {
        name = Json::parse(text)["player"].str_or("");
    } catch (const std::exception&) {
    }
    if (name.empty()) {
        name = user_name();
        if (name.empty()) name = "player";
    }
    all_.push_back({"player", name, {}, true});
    use("player");
    save();
}

void Profiles::save() const {
    Profiles all = *this;
    all.refresh(), all.write();
}

void Profiles::write() const {
    Json j = Json::object();
    j["last"] = active_;
    j["profiles"] = Json::array();
    for (const Profile& p : all_) {
        Json it = Json::object();
        const Avatar& a = p.avatar;
        it["id"] = p.id, it["name"] = p.name, it["face"] = a.face, it["fur"] = a.fur, it["marks"] = a.marks, it["color"] = a.color, it["back"] = a.back;
        if (a.picture) it["picture"] = true;
        if (p.root) it["root"] = true;
        if (p.banner) it["banner"] = p.banner;
        if (p.xp) it["xp"] = p.xp;
        j["profiles"].push(it);
    }
    const std::string text = j.dump(2) + "\n";
    write_file(index_file(), text.data(), text.size());
}

const Profile* Profiles::active() const {
    const int i = active_index();
    return i < 0 ? nullptr : &all_[size_t(i)];
}

int Profiles::active_index() const {
    for (size_t i = 0; i < all_.size(); ++i)
        if (all_[i].id == active_) return int(i);
    return -1;
}

void Profiles::use(const std::string& id) {
    for (const Profile& p : all_)
        if (p.id == id) {
            active_ = id, g_folder = p.root ? "" : p.id;
            return;
        }
}

const Profile& Profiles::add(const std::string& name, const Avatar& avatar, int banner) {
    refresh();
    // Name the folder after the profile, adding a number if it's taken.
    std::string base;
    for (char ch : name)
        if (std::isalnum(static_cast<unsigned char>(ch))) base += char(std::tolower(static_cast<unsigned char>(ch)));
    if (base.empty()) base = "player";
    std::string id = base;
    for (int n = 2; std::any_of(all_.begin(), all_.end(), [&](const Profile& p) { return p.id == id; }); ++n) id = base + std::to_string(n);
    all_.push_back({id, name, avatar, false, banner});
    use(id);
    save();
    return all_.back();
}

Level level_of(int xp) {
    Level l;
    for (xp = std::max(0, xp); xp >= l.need; l.level++, l.need += 50) xp -= l.need;
    l.into = xp;
    return l;
}

void Profiles::gain(int xp) {
    for (Profile& p : all_)
        if (p.id == active_) p.xp = std::max(0, p.xp + xp);
    save();
}

void Profiles::remove(const std::string& id) {
    refresh();
    const auto it = std::find_if(all_.begin(), all_.end(), [&](const Profile& p) { return p.id == id; });
    if (it == all_.end()) return;
    const Profile gone = *it;
    all_.erase(it);
    active_.clear(), g_folder.clear();
    if (!all_.empty()) use(all_.front().id);
    write();
    finish_writes();
    std::error_code ec;
    if (gone.root) {
        for (const char* file : {"home.json", "page.json", "art.json", "avatar.png", "banner.png"}) fs::remove(config_dir() / file, ec);
        for (const char* folder : {"saves", "states", "mods"}) fs::remove_all(data_dir() / folder, ec);
    // Make sure we only delete a folder inside profiles/.
    } else if (fs::path(gone.id).filename() == gone.id && gone.id != "." && gone.id != "..")
        fs::remove_all(config_dir() / "profiles" / gone.id, ec), fs::remove_all(data_dir() / "profiles" / gone.id, ec);
}

void Profiles::update(const Profile& changed) {
    for (Profile& p : all_)
        if (p.id == changed.id) p = changed;
    save();
}

}  // namespace catui
