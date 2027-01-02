// Keeps the settings, the home, the profile page and the time played in the account of the player, so they are the
// same on all of their devices and survive a new installation (docs/architecture.md, Account sync).
// Games are kept by console and name, images as the URL of the service they came from. Only custom
// images are uploaded, scaled down.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/shared_page.hpp"
#include "core/worker.hpp"
#include "library/home_layout.hpp"

namespace catui {

class App;

class AccountSync {
public:
    void update(App& app);  // Call once per frame, while the account is connected.
    // Call when the account changes. A profile made again has the same folder, and what is known of the old
    // one would make its empty home look like a change of the player.
    void close();

private:
    enum Doc { Settings, Home, Page, Played, Count };
    enum class Step { Idle, Take, Gather, Keep, Send };
    // An image of the layout being uploaded. `at` is the object or array that gets its address.
    struct Picture {
        Json at;
        std::string key;
        size_t index = 0;
        Tile tile;
        fs::path file;
        bool cover = false;  // Of the profile.
    };
    // Made by worker_.
    struct Paper {
        std::atomic<bool> done = false;
        bool good = false;
        std::vector<std::pair<std::string, std::string>> files;  // extension and contents
    };
    void open(App& app);
    void begin(App& app, Doc doc);
    bool outdated(Doc doc) const;  // The account has a version this device didn't take yet.
    void hear(App& app);
    void idle(double until) { step_ = Step::Idle, quiet_ = until; }
    void keep(App& app);
    Json settings_now(App& app) const;
    void take_settings(App& app, const Json& theirs, int version);
    void gather_layout(App& app, Doc doc);
    void gather(App& app);
    std::string web_address(const fs::path& file);
    Json wallpaper_now(App& app) const;  // null while the account can't have it
    bool wallpaper_unknown(App& app) const;
    void begin_wallpaper(App& app);
    void gather_wallpaper(App& app);
    void take_wallpaper(App& app, const Json& theirs);
    void wear_wallpaper(App& app);
    void want_ffmpeg(App& app);
    void add_picture(Json at, std::string key, const Tile& tile, fs::path file, size_t index = 0);
    std::string address_of(App& app, const Picture& p, bool& waiting);
    void take_layout(App& app, Doc doc, const Json& theirs, int version);
    std::string mark(App& app, Doc doc) const;
    bool blank(Doc doc) const;  // Nothing of the player: never sent to the account.
    void recover_home(App& app);
    fs::path here(const std::string& address);  // Local file of an image, downloaded if it's missing.
    void bring(App& app);
    void brought(App& app, bool good);
    void wear_cover(App& app);
    void forget_unused(App& app);
    void save() const;

    std::string of_;
    Json state_;  // synced.json
    std::map<std::string, int> versions_;
    bool due_[Count] = {};
    unsigned layouts_ = 0, settings_ = 0, played_ = 0;
    std::string screen_;
    Step step_ = Step::Idle;
    Doc doc_ = Settings;
    double quiet_ = 0, since_ = 0;
    Json data_;
    std::string mark_;
    std::vector<Picture> pictures_;
    size_t next_ = 0;
    std::map<fs::path, std::map<std::string, std::string>> addresses_;  // By folder of library/media.
    SharedPage packed_;  // Only its pieces.
    std::vector<std::string> pieces_, missing_;
    std::deque<std::string> wanted_;
    std::string bringing_;
    Job job_;
    bool refresh_ = false;
    double bring_next_ = 0, refresh_at_ = 0;
    std::string paper_of_, paper_failed_;  // wallpaper_mark
    bool paper_waits_ = false;
    std::shared_ptr<Paper> packing_, joining_;
    Job shrinking_;
    fs::path small_video_;
    Worker worker_;
};

}  // namespace catui
