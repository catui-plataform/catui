// Runs Windows games on Linux with Proton, based on the Godot version (proton_manager.gd). Packages
// are found in the Steam folders or installed by CATui (GE-Proton, ProtonStore). Every game has its
// own prefix. The game itself is run by Seamless (Launch.wine).
#pragma once
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "session/session.hpp"

struct SDL_Process;

namespace catui {

struct ProtonPackage {
    std::string name;  // Folder name, like "GE-Proton10-4".
    fs::path root;
    bool ours = false;  // Installed by CATui (data/proton/packages), so it can be removed.
};
// Ours first, then Steam's, newest first. Reads from disk.
std::vector<ProtonPackage> proton_packages();
// Returns the package with that name, or the first one if it's missing. Empty if there are none.
fs::path proton_package(const std::vector<ProtonPackage>& found, const std::string& chosen);
fs::path proton_folder();
// Returns `chosen` if it exists, otherwise looks for Lossless Scaling's Lossless.dll in Steam.
// Empty if not found.
fs::path find_lossless(const fs::path& chosen);

// Arguments that make Unity and Unreal games start in a window.
std::vector<std::string> windowed(const std::filesystem::path& exe);
Launch proton_launch(const fs::path& exe, const fs::path& package, std::vector<std::string> args);
// Installs the Visual C++ runtime needed by most games, from the game's folder or Steam's. Only
// runs once per prefix, but takes seconds, so call it from the loading thread.
void prepare_prefix(const Launch& launch);

// Steam app id variables and name of a game, if it's in a Steam library.
std::vector<std::pair<std::string, std::string>> steam_environment(const fs::path& exe);
std::string steam_title(const fs::path& exe);

// Lists and installs GE-Proton releases from GitHub, checking their SHA-512. Everything runs in
// child processes, so nothing here blocks. Call update() every frame.
class ProtonStore {
public:
    struct Release {
        std::string name, url, checksum;  // checksum: URL of the .sha512sum file.
        int64_t size = 0;
    };
    ~ProtonStore();
    void refresh();
    void install(const Release& release);
    void cancel();
    void update();
    bool busy() const { return step_ != Step::Idle; }
    bool listing() const { return step_ == Step::List; }
    std::string bringing() const { return busy() && !listing() ? release_.name : ""; }
    std::vector<Release> releases;
    std::string status;
    bool failed = false;
    float progress = -1;
    std::string installed;  // Name of the release that was just installed. Cleared by the UI.

private:
    enum class Step { Idle, List, Checksum, Package, Unpack } step_ = Step::Idle;
    bool run(std::vector<std::string> args);
    void fail(const std::string& why);
    void clean();
    SDL_Process* process_ = nullptr;
    Release release_;
    fs::path staging_;
};

}  // namespace catui
