// Self updater. Checks GitHub for a newer release, downloads it and installs it on restart.
// Network and extraction run in child processes, so nothing here blocks. Call update() every frame.
#pragma once
#include <optional>
#include <string>

#include "core/platform.hpp"
#include "library/library.hpp"

namespace catui {

// We can't use /releases/latest, the repository also hosts the old Godot builds (build-zero).
inline constexpr const char* kReleases = "https://api.github.com/repos/catui-plataform/catui/releases?per_page=100";
// doesn't count towards the API limit
inline constexpr const char* kLatestRelease = "https://github.com/catui-plataform/catui/releases/latest";
inline constexpr const char* kReleasePages = "https://github.com/catui-plataform/catui/releases/";

// Exit code of `catui help`, which checks that a downloaded version runs on this system.
inline constexpr int kHelpExit = 2;

class Updates {
public:
    struct Release {
        std::string version, page;
        // Empty when there is no package for this platform, or when running from the build folder.
        std::string url, sha256;
        int64_t size = 0;
    };
    ~Updates() { cancel(); }
    // Restores the state left by the previous run.
    void load();
    // Failures are only reported if the user asked for the check.
    void look(bool asked);
    // only calls look() if there is a newer version
    void peek();
    void bring();
    void cancel();
    // Starts the installer. The caller must quit right after this returns true.
    bool restart();
    void update();

    std::optional<Release> newer;
    // Downloaded and verified, waiting for a restart.
    bool ready = false;
    bool looking() const { return step_ == Step::Look; }
    bool coming() const { return step_ == Step::Package || placing(); }
    bool placing() const { return step_ == Step::Place || step_ == Step::Try; }
    float progress = 0;

    // One-shot messages for the UI, which clears them after showing.
    // Version that was found or finished downloading.
    std::string news;
    // Current version, on the first run after an update.
    std::string arrived;
    std::string said;

private:
    enum class Step { Idle, Peek, Look, Package, Place, Try, Clean } step_ = Step::Idle;
    void run(Step step, const std::vector<std::string>& args);
    void fail(const std::string& why);
    void keep();
    void refuse();
    void read_releases(const std::string& text);
    Job job_;
    // Set when the downloaded copy is already installed and can be deleted.
    bool asked_ = false, stale_ = false;
};

// Entry point of `catui update-into`. Waits for the old process to exit, replaces the files in
// folder and starts whatever version ended up there.
int update_into(const fs::path& folder, int process);

}  // namespace catui
