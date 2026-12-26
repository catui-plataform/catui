#include "library/app_art.hpp"

#include "core/json.hpp"
#include "library/media.hpp"

namespace catui {

const AppArt::Found& AppArt::of(const launcher::DeviceApp& app) const {
    static const Found none;
    const auto it = known_.find(app.id);
    return it == known_.end() ? none : it->second;
}

Game AppArt::as_game(const launcher::DeviceApp& app) const {
    static const System android{"android", "Android", "ANDROID", {}, {}, 0x2fbf8a, "android"};
    const Found& found = of(app);
    Game g;
    g.system = &android, g.name = g.named = app.title;
    g.path = app.id.substr(0, app.id.find('/')) + ".app";  // Game::stem drops the extension.
    g.iidb = found.id, g.iidb_name = found.name, g.chosen = found.chosen;
    return g;
}

bool AppArt::read(const launcher::DeviceApp& app) {
    const fs::path folder = as_game(app).media_dir();
    Json j;
    try {
        j = Json::parse(read_text(folder / "iidb.json"));
    } catch (const std::exception&) {
        return false;
    }
    if (j["app_version"].as_int() != kMediaAppVersion || j["title"].str_or("") != app.title) return false;
    Found found;
    found.id = j["parent"]["id"].as_int(), found.name = j["parent"]["name"].str_or(""), found.chosen = j["by"].str_or("") == kByPlayer;
    // The hero is wider than a tile, but better than no background.
    for (auto [slot, file] : {std::pair{"hero", &found.banner}, {"banner", &found.banner}, {"logo", &found.logo}, {"icon", &found.icon}})
        if (const std::string name = j["media"][slot]["file"].str_or(""); !name.empty()) *file = folder / name;
    known_[app.id] = std::move(found), ++changes_;
    return true;
}

void AppArt::choose(const launcher::DeviceApp& app, int64_t id) {
    job_.stop();
    choice_ = {app, id}, stopped_ = false;
}

void AppArt::ended(int code) {
    const bool offline = code == int(Fetched::Offline);
    if (choice_) {
        if (code == int(Fetched::Done)) read(choice_->first);
        else log("iidb: %s is not another app now (code %d)", choice_->first.title.c_str(), code);
        return choice_.reset(), void(++changes_);
    }
    if (offline || code == int(Fetched::Refused)) return stopped_ = true, log("iidb: no art for the apps (code %d)", code);
    if (waiting_.empty()) return;
    read(waiting_.back()), waiting_.pop_back();
}

void AppArt::update(const std::string& key) {
    if (int code = 0; job_.busy()) {
        if (job_.ended(code)) ended(code);
        return;
    }
    if (key != key_) key_ = key, stopped_ = false;
    if (listed_ != launcher::changes()) {
        listed_ = launcher::changes(), waiting_.clear();
        for (const launcher::DeviceApp& app : launcher::apps())
            if (!known_.count(app.id) && !read(app)) waiting_.push_back(app);
    }
    if (key_.empty() || stopped_ || (waiting_.empty() && !choice_)) return;
    const launcher::DeviceApp& next = choice_ ? choice_->first : waiting_.back();
    std::vector<std::string> args{beside(kMediaProgram).string(), kMediaApp, next.title, as_game(next).media_dir().string()};
    if (choice_) args.push_back(std::to_string(choice_->second));
    if (!job_.start(args, kMediaKeyVariable, key_)) stopped_ = true, choice_.reset(), ++changes_;
}

}  // namespace catui
