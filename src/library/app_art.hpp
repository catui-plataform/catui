// iiDB art for the other apps of the device (core/launcher), downloaded by catui_media, one app at
// a time. An app is stored like a game of a system of its own, so its gallery, downloads and the
// choices of the player (Library, ArtBook) work the same way.
#pragma once
#include <map>
#include <string>

#include "core/launcher.hpp"
#include "library/library.hpp"

namespace catui {

class AppArt {
public:
    struct Found {
        fs::path banner, logo, icon;  // Empty if iiDB has none.
        int64_t id = 0;  // iiDB id, 0 if it wasn't found.
        std::string name;
        bool chosen = false;  // The player said which one it is.
    };
    // Call it every frame while downloads are allowed. key: iiDB key of the player, or empty.
    void update(const std::string& key);
    void pause() { job_.stop(); }
    const Found& of(const launcher::DeviceApp& app) const;
    Game as_game(const launcher::DeviceApp& app) const;
    // Sets the match of an app. An id of 0 searches for it again by name.
    void choose(const launcher::DeviceApp& app, int64_t id);
    bool choosing(const launcher::DeviceApp& app) const { return choice_ && choice_->first.id == app.id; }
    unsigned changes() const { return changes_; }

private:
    bool read(const launcher::DeviceApp& app);  // Returns false if it has to be searched.
    void ended(int code);

    std::vector<launcher::DeviceApp> waiting_;
    std::optional<std::pair<launcher::DeviceApp, int64_t>> choice_;
    std::map<std::string, Found> known_;
    Job job_;
    std::string key_;
    unsigned listed_ = 0, changes_ = 0;
    bool stopped_ = false;  // Offline or refused.
};

}  // namespace catui
