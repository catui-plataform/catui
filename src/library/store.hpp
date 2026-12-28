// Store client. Lists and installs libretro cores, standalone (Seamless) emulators and the tools
// CATui needs, like ffmpeg. Only items built for this platform are listed.
// Network and extraction run in child processes, so nothing here blocks. Call update() every frame.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "library/library.hpp"

namespace catui {

inline constexpr const char* kStoreCatalog = "https://raw.githubusercontent.com/catui-plataform/catui-store/main/catalog.json";

struct StoreItem {
    // Steam: not from the catalog, a game of library/steam shown on the store screen.
    enum Kind { Core, Seamless, Tool, Steam } kind = Core;
    std::string category;
    std::string id;
    // Icon name in assets/cores.
    std::string mark;
    std::string title, author, system, description, version, sha256, url;
    // Library file for cores, zip archive for everything else.
    std::string file;
    // Executable inside the archive.
    std::string entry;
    std::vector<std::string> extensions;
    int64_t size = 0;
    bool achievements = false;
};

fs::path seamless_folder(const std::string& id);
fs::path tool_folder(const std::string& id);
// Empty if the tool is not installed.
fs::path tool_program(const std::string& id);
// Path of the executable relative to the install folder. Empty if not installed.
std::string installed_entry(const std::string& id);

// Returns the command that verifies a downloaded package and installs it to `to`, either as a single
// file or by extracting a zip that must contain `entry`. The staging folder is always deleted.
// Exits with 3 if the hash doesn't match.
std::vector<std::string> place_package(const fs::path& package, const std::string& sha256, bool file, const fs::path& to, const std::string& entry, const fs::path& staging);

// Returns the command that downloads a file. small: it should only take a moment, so give up after
// 30 seconds.
std::vector<std::string> download_command(const std::string& url, const fs::path& to, bool small = false);
// only the headers, without following redirects
std::vector<std::string> headers_command(const std::string& url, const fs::path& to);

class Store {
public:
    ~Store();
    // Loads the cached catalog, so there is something to show while offline or refreshing.
    void load();
    void refresh();
    // Queued if something else is already downloading.
    void install(const StoreItem& item);
    void cancel();
    void dequeue(const std::string& id);
    // way is -1 to move up and 1 to move down. Returns false at either end.
    bool move_in_queue(const std::string& id, int way);
    bool queued(const std::string& id) const;
    const std::vector<StoreItem>& queue() const { return queue_; }
    void update();
    // The caller is responsible for removing cores from the settings.
    bool remove(const StoreItem& item);

    bool busy() const { return step_ != Step::Idle; }
    bool listing() const { return step_ == Step::List; }
    bool placing() const { return step_ == Step::Place; }
    const StoreItem* find(const std::string& id) const;
    std::string bringing() const { return busy() && !listing() ? item_.id : ""; }

    // SHA-256 of the installed package. Empty for cores the user imported, use on_disk() for those.
    std::string installed_version(const std::string& id) const;
    bool on_disk(const StoreItem& item) const;
    // The core comes with the package of CATui (Android), so it can't be uninstalled.
    static bool included(const StoreItem& item);
    // Clearing the history only hides the items, they stay installed.
    bool cleared(const std::string& id) const;
    void clear_history();

    std::vector<StoreItem> items;
    bool read = false;
    std::string status;
    bool failed = false;
    // Negative when unknown.
    float progress = -1;

    // Download stats, in bytes and bytes per second.
    int64_t received = 0;
    float speed = 0, peak = 0;
    // Set when an install finishes. The UI clears it after handling it.
    StoreItem installed;
    // True if `installed` replaced an older version.
    bool updated = false;
    // Last error, also cleared by the UI.
    std::string trouble;
    // Item to install as soon as the catalog is available.
    std::string wanted;

private:
    enum class Step { Idle, List, Package, Place } step_ = Step::Idle;
    void read_catalog(const fs::path& file);
    bool run(const std::vector<std::string>& args);
    void fail(const std::string& why);
    void clean();
    void remember(const StoreItem& item, bool kept);
    Job job_;
    StoreItem item_;
    bool updating_ = false;
    fs::path staging_;
    std::map<std::string, std::string> versions_;
    std::map<std::string, bool> cleared_;
    std::vector<StoreItem> queue_;
    uint64_t sampled_at_ = 0;
    int64_t sampled_bytes_ = 0;
    void next();
    bool versions_read_ = false;
};

}  // namespace catui
