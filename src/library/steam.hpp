// The player's Steam, read from its own files: no account, key or network. Off until it's turned on
// in the integrations. Nothing in its folder is ever changed: games are
// installed and uninstalled in Steam.
#pragma once
#include <cstdint>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/platform.hpp"
#include "session/session.hpp"

namespace catui {

// One of the programs of a game, like another edition of it.
struct SteamWay {
    std::string name;  // As Steam shows it, or its file.
    fs::path program, workdir;
    std::vector<std::string> args;
    bool operator==(const SteamWay&) const = default;
};

struct SteamGame {  // An installed one.
    int64_t id = 0;
    std::string name;
    fs::path root;  // Its folder.
    // Programs that open it, from what Steam knows about the game, the main one first. Never empty.
    std::vector<SteamWay> ways;
    bool cloud = false;  // Steam copies its saves to the cloud, when it opens and closes the game.
    // Name of its folders in CATui, since programs of different games have the same name (game.exe).
    std::string folder;
    int64_t minutes = 0, last = 0;  // Time played and when it was last played (Unix time), as Steam counts them.
    fs::path cover;  // Picture of its box, or a wide one if Steam has no other. May be empty.
    bool operator==(const SteamGame&) const = default;
};

// Folders of Steam on this computer, the native ones first. Reads from disk.
std::vector<fs::path> steam_roots();
// The same plus the libraries on other drives.
std::vector<fs::path> steam_libraries(const std::vector<fs::path>& roots = steam_roots());
// App id variables and name of a game, if it's in a Steam library.
std::vector<std::pair<std::string, std::string>> steam_environment(const fs::path& exe);
std::string steam_title(const fs::path& exe);

// Folder where Steam keeps the Windows of a game, with its saves (Linux). Empty if not from Steam.
fs::path steam_compat_data(const fs::path& exe);

enum class SteamPicture { Cover, Hero, Header, Logo };
// Names of the pictures in the media folder of a game, best one for a tile first (library/art).
inline constexpr const char* kSteamArt[] = {"steam_cover", "steam_hero", "steam_header"};
inline constexpr const char* kSteamLogo = "steam_logo";
// Picture kept by Steam for its own library, or empty. Reads from disk.
fs::path steam_picture(const fs::path& steam, int64_t id, SteamPicture which);

// How a game of Steam is opened. Copied to the loading thread.
struct SteamStart {
    int64_t id = 0;  // 0 if not from Steam.
    fs::path steam, root, main;  // main: the program Steam itself opens.
    bool cloud = false;
    bool allowed = true;  // The player lets Steam open it (Settings::steam_opens).
};
// Opens Steam in silence if the game needs it, and waits until it's ready. On Windows, a game that needs
// it is then opened by Steam itself, the only way it syncs the saves. Others are left as they are.
// Takes seconds, for the loading thread. waiting: true while it waits for Steam.
void start_steam(Launch& launch, const SteamStart& how, const std::atomic<bool>& abandoned, std::atomic<bool>& waiting);

class Steam {
public:
    ~Steam();
    enum class State { Off, Reading, Missing, Ready };
    // folder: chosen by the player, or empty to look for it. art: copy the pictures of the
    // games to their media folders. Starts to read in a thread.
    void set(bool on, const fs::path& folder, bool art);
    void wait(std::chrono::milliseconds patience);  // For what set() started, at most this long.
    // Reads again if something changed on disk, every 10 seconds, in a thread. Call it
    // every frame while no game is open. Returns true if the games are not the same as before.
    bool update();
    State state() const { return state_; }
    bool reading() const { return reading_.valid(); }
    const fs::path& root() const { return root_; }
    // Installed games, by name. Tools and so on, and games with no program, are not included.
    const std::vector<SteamGame>& games() const { return games_; }
    // For any program inside a game of Steam, even if the player added it by hand.
    SteamStart start_of(const fs::path& program, bool allowed) const;
    unsigned changes() const { return changes_; }  // Incremented when anything in games() changes.
    std::vector<std::string> arrived;  // Names of games that were just installed. The app clears it.

private:
    void look_again();  // Now, even if nothing seems to have changed.
    struct Known;  // Contents of the bigger files, only read again when they change.
    struct Read {
        bool same = false;  // Nothing changed.
        fs::path root;
        std::vector<SteamGame> games;
    };
    static Read read(const fs::path& chosen, bool art, Known& known);
    void start();
    bool take(Read got);
    std::shared_ptr<Known> known_;  // Only used by one read at a time.
    std::future<Read> reading_;
    State state_ = State::Off;
    fs::path chosen_, root_;
    bool art_ = true, on_ = false;
    std::vector<SteamGame> games_;
    unsigned changes_ = 0;
    uint64_t next_ = 0;  // SDL_GetTicks of the next look.
};

}  // namespace catui
