// Finds the games in the configured folders, along with the core and cover of each one.
#pragma once
#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/platform.hpp"
#include "gfx/canvas.hpp"
#include "library/steam.hpp"
#include "session/session.hpp"

struct SDL_Process;

namespace catui {

struct Emulator;

struct System {
    const char* id;
    const char* name;
    const char* tag;  // Short name shown on tags, like SNES or GBA. PC games use SEAMLESS.
    std::vector<const char*> extensions;
    std::vector<const char*> cores;
    uint32_t color;
    const char* iidb = "";  // Platform on iiDB (library/media). Empty if it's not supported.
    // Platforms on LaunchBox separated by |, the main one first. Empty if it's not supported.
    const char* launchbox = "";
    // Standalone emulators (library/emulators), used if there is no core. In order of preference.
    std::vector<const char*> emulators = {};
};
const std::vector<System>& systems();
// Extensions of disc images, which are shared by several consoles and identified by their contents.
const std::vector<const char*>& disc_extensions();
// By its extension, or its contents if it's a disc. Null if it isn't a game.
const System* system_of(const fs::path& file);

struct Game {
    // Name from iiDB if the player selected the game (Library::choose), otherwise `named`.
    std::string name;
    std::string named;
    fs::path path;
    const System* system = nullptr;
    fs::path core;  // Empty if none is installed.
    std::string core_id;  // Like "snes9x". Options are stored by this id (Settings::core_options).
    fs::path proton;  // Proton package for Windows games. Empty if none was found.
    // Standalone emulator (Seamless). Empty if the game uses a core, or none is installed.
    fs::path emulator;
    std::string emulator_id;  // Store id, like "pcsx2_standalone".
    int64_t steam = 0;  // App id, for games that came from the integration with Steam.
    // Programs of a game of Steam, and the one chosen (Library::run_with). `path` is always the first, since
    // everything about a game is kept by it. folder: see SteamGame.
    std::vector<SteamWay> ways;
    size_t way = 0;
    std::string folder;
    Image cover;  // Empty until generated.
    Image icon;  // Of the program of a PC game, shown if there is no picture of it.
    // Default image, the first one from iiDB or LaunchBox (art_of). Empty to use the cover.
    fs::path art;
    fs::path banner;  // Wide scene for its card in the library (banner_of). Empty if there is none.
    bool media = false;  // iiDB has already been searched, whether or not it found something.
    int64_t iidb = 0;  // iiDB id, 0 if unknown.
    std::string iidb_name;
    bool chosen = false;
    bool launchbox = false;

    bool pc() const;
    // Runs in a standalone emulator, or its system only has those (PS2, Switch...).
    bool emulated() const { return !emulator.empty() || (core.empty() && system && !system->emulators.empty()); }
    std::string missing() const;  // Reason why it can't be played, or an empty string.
    bool runner() const { return !core.empty() || !emulator.empty(); }

    // Resolves the image to show: `chosen` if set, otherwise `art`. kCoverChosen means the player
    // wants the cover, even if a service finds something later.
    fs::path wears(const fs::path& chosen) const { return chosen.empty() ? art : chosen == kCoverChosen ? fs::path() : chosen; }
    static inline const fs::path kCoverChosen = ":cover";
    // Name used in CATui's folders: the file name without extension, or the folder name for games
    // stored as loose files (eboot.bin), or `folder` if set.
    std::string stem() const;
    fs::path cover_path() const;
    fs::path media_dir() const;
    // Public URL of an iiDB or LaunchBox image, for Discord. Empty for imported ones. This reads
    // from disk, so don't call it every frame.
    std::string web_address(const fs::path& picture) const;
    std::map<std::string, std::string> web_addresses() const { return web_addresses_in(media_dir()); }
    static std::map<std::string, std::string> web_addresses_in(const fs::path& media);  // File name to URL.
    // options: settings for a standalone emulator (emulator_options).
    Launch launch(const std::map<std::string, std::string>& options = {}) const;
};

// Installed core. games is its own folder, empty to use the shared ones. The systems are filled in
// by the scan.
struct Core {
    std::string id;
    fs::path path, games;
    std::vector<const System*> systems;
};
const char* core_suffix();  // "_libretro.so", .dll or .dylib.

// Imported file. Cores are copied to the cores folder, games to the games folder.
struct Imported {
    enum Kind { Core, Game, Unknown, Failed } kind = Unknown;
    std::string name;
    fs::path path;
};
Imported import_file(const fs::path& file, const fs::path& cores, const fs::path& games);
// Checks if a file is a Linux (ELF, AppImage) or Windows (PE) program. PC games are added one by
// one, because their folders are full of other executables.
bool is_pc_program(const fs::path& file);
// Implements `catui core-options`, used by Library::core_options.
int print_core_options(const fs::path& core, bool portuguese);

// Runs a task in a child process, so a crashing core or a slow network doesn't affect CATui.
class Job {
public:
    ~Job() { stop(); }
    bool busy() const { return process_; }
    bool start(const std::vector<std::string>& args, const char* variable = nullptr, const std::string& value = "");
    bool ended(int& code);  // Never blocks. Call it every frame.
    void stop();

private:
    SDL_Process* process_ = nullptr;
};

// Download progress of a service, shown in the settings.
struct MediaState {
    enum Kind { Off, Working, Done, Refused, Offline } kind = Off;
    int have = 0, total = 0;  // Only counts games from platforms the service supports.
    std::string now;
};

struct Candidate {
    int64_t id = 0;
    std::string name, platform;
    int more = 0, year = 0;  // more: number of other platforms. year: 0 if unknown.
    int media = -1;  // Number of images and sounds, or -1 if unknown. Some entries are empty.
};

class Library {
public:
    ~Library();
    // Skips cores and PC games whose file is missing. proton: package used for Windows games.
    // chosen: core or emulator selected for each game file (Settings::game_cores).
    // after `patience` it continues in the background, see update()
    void scan(const std::vector<fs::path>& folders, const std::vector<Core>& installed, const std::vector<fs::path>& pc_games, const fs::path& proton,
              const std::map<std::string, std::string>& chosen = {});
    std::chrono::milliseconds patience = std::chrono::hours(1);
    // Installed games of Steam to list with the others, except those the player already added. art:
    // use their pictures by default. Takes effect on the next scan or relist().
    void set_steam(std::vector<SteamGame> games, bool art) { steam_ = std::move(games), steam_art_ = art; }
    void relist();  // Without reading the folders again.
    bool programs_changed() const;  // An emulator was installed or removed since the last list.
    // true when the scan ended, call every frame outside games
    bool update();
    bool scanning() const { return walk_.valid(); }
    // True once a game was added to the folders or taken out of them by another program, and nothing is being
    // copied there anymore. Call every frame outside games, then look_again(). soon: looks now and more
    // carefully, for when the player comes back to CATui.
    bool folders_changed();
    void look_soon() { look_at_ = 0, look_deep_ = true; }
    void look_again();  // Reads the folders in the background, the games stay until update().
    // Ids of everything installed that can run the game, cores first. run_with() selects one, but
    // doesn't save it (see Settings::game_cores).
    std::vector<std::string> runners(const Game& game) const;
    std::string runner(const Game& game) const { return game.ways.size() > 1 ? game.ways[game.way].name : game.emulator.empty() ? game.core_id : game.emulator_id; }
    bool run_with(Game& game, const std::string& id) const;
    static std::string runner_name(const std::string& id);  // Display name, like "Eglantine".
    std::vector<Game>& games() { return games_; }
    const std::vector<Game>& games() const { return games_; }
    // Games without an installed core or emulator. They are not in the library, and their media are only
    // downloaded if the player looks at them in the file manager (meet).
    const std::vector<Game>& waiting() const { return waiting_; }
    int index_of(const fs::path& file) const;  // In games(), or -1.
    // The game of any file, in the library or not, with what runs it and what is known about it. system: see
    // system_of. Valid until the next scan.
    const Game& meet(const fs::path& file, const System& system);
    // Downloads the media of a game that is being looked at (meet) before those of the library.
    void want_media(const Game& game);
    const std::vector<Core>& cores() const { return cores_; }
    // Options declared by a core (Session::options). Loads the core once in a separate process
    // (catui core-options) and caches the result until the next scan. Empty if it has none or
    // crashed.
    const GameOptions& core_options(const Core& core);
    void forget_options(const std::string& core);  // Read again when they are needed.
    bool reading_options(const Core& core) const { return core_asked_.count(core.path) && !core_failed_.count(core.path); }
    // off without a window, so scripts always give the same image
    void read_apart(bool on) { apart_ = on; }
    // Generates missing covers one at a time, in a separate process. Call it every frame. Returns
    // true when one is ready.
    bool make_covers();
    // Downloads media for each game from iiDB and LaunchBox, one at a time, with catui_media. Files
    // are stored in media_dir. Call it every frame while no game is running. An empty key disables
    // iiDB.
    void fetch_media();
    const Game* fetching() const;  // Game being processed, or nullptr.
    // Loads the full iiDB gallery when the player edits a game, once per session, and downloads
    // single items from it (offers_of). They run one after the other in fetch_media. art_changes()
    // changes when one finishes or fails.
    void list_gallery(const Game& game);
    bool listing(const Game& game) const { return downloading(game, 0); }
    void download(const Game& game, int64_t id);
    bool downloading(const Game& game, int64_t id) const;
    // Searches iiDB by name and downloads box art of the results, using catui_media from
    // fetch_media. The last search is cached in the data folder (iidb/).
    enum class Finding { Looking, Done, Refused, Offline };
    void find(const std::string& name);
    Finding finding() const { return finding_; }
    const std::vector<Candidate>& candidates() const { return candidates_; }
    // Requested when the player stops on a result, since these images are big.
    void want_box(int64_t id);
    fs::path box_of(int64_t id) const;  // Empty if it's not ready or there is none.
    // Assigns a game from iiDB, or 0 to detect it again. Its media replace the previous ones, the
    // game takes its name and LaunchBox is searched again. Stored in iidb.json.
    void choose(const Game& game, int64_t id);
    bool choosing(const Game& game) const { return choice_.first == game.path && !choice_.first.empty(); }
    // Incremented when new media change the image of a game.
    unsigned art_changes() const { return art_changes_; }
    // Incremented after a scan, or when the media of a game arrive.
    unsigned changes() const { return changes_; }
    // Drops the gallery and pending downloads of a game, because its match is changing.
    void forget_gallery(const Game& game);
    void set_media_key(const std::string& key);
    void set_launchbox(bool on);
    MediaState media() const;
    // Simulates an iiDB download. Used by the debug panel (F8).
    void fake_media(double seconds);
    MediaState launchbox() const;
    void pause();  // Stops all background work before a game starts.

private:
    struct Found {
        fs::path file;
        const System* system;
    };
    struct Watched {
        int64_t time = 0;
        size_t count = 0;  // Some drives don't change the time of a folder.
    };
    struct Folders {
        std::map<fs::path, std::vector<Found>> found;
        std::map<fs::path, Watched> watched;  // All the folders that were read.
    };
    struct Look {
        bool changed = false;
        uint64_t print = 0;  // Of what is in the changed folders, which changes while something is copied.
        uint64_t took = 0;  // ms
    };
    static std::vector<Found> walk(const fs::path& folder, class NotDiscs& not_discs, std::map<fs::path, Watched>& watched, const std::atomic<bool>& stop, const std::atomic<bool>& rest);
    static Look look(const std::map<fs::path, Watched>& watched, bool deep, const std::atomic<bool>& stop);
    void start_walk();
    void stop_walk();
    void list_games();
    Game made(const fs::path& file, const System& system) const;
    void learn(Game& game) const;
    std::future<Folders> walk_;
    std::atomic<bool> walk_stop_{false}, walk_rest_{false};
    Folders found_;
    std::atomic<bool> look_stop_{false};
    std::future<Look> look_;
    uint64_t look_at_ = 0, print_ = 0;  // look_at_: SDL_GetTicks
    bool look_deep_ = false;
    struct Wanted {
        std::vector<fs::path> folders;
        std::vector<Core> installed;
        std::vector<fs::path> pc_games;
        fs::path proton;
        std::map<std::string, std::string> chosen;
    } wanted_;
    std::vector<SteamGame> steam_;
    bool steam_art_ = true;
    std::vector<Game> games_, waiting_;
    std::map<fs::path, size_t> places_;  // In games_, by file.
    std::map<fs::path, Game> met_;  // Not in the library.
    std::deque<fs::path> looked_at_;  // Of met_, their media still have to be asked for.
    std::vector<int> core_of_;  // For each system, in cores_, or -1.
    Game* asked_ = nullptr;  // Whose media are being downloaded.
    std::vector<Core> cores_;
    // Installed standalone emulators by id, updated on every scan.
    std::map<std::string, fs::path> programs_;
    struct Known {
        unsigned scan = 0;
        GameOptions options;
    };
    std::map<fs::path, Known> core_options_;
    struct Asked {
        unsigned scan;
        std::future<std::optional<GameOptions>> answer;
    };
    std::atomic<bool> core_stop_{false};
    std::map<fs::path, Asked> core_asked_;
    unsigned scans_ = 0;
    bool apart_ = false;
    // Time of the last failure (SDL_GetTicks), so it can be retried later.
    std::map<fs::path, uint64_t> core_failed_;
    Job covers_, media_, get_, find_, box_;
    std::string find_name_;
    Finding finding_ = Finding::Done;
    std::vector<Candidate> candidates_;
    std::map<int64_t, fs::path> boxes_;  // Downloaded box art. Empty if the game has none.
    int64_t box_wanted_ = 0, box_asked_ = 0;
    // Game file and the iiDB id selected for it, until it's done.
    std::pair<fs::path, int64_t> choice_;
    void read_candidates();
    void look_up();
    // Media folder and item id, 0 for the whole gallery. The first one is in progress.
    std::deque<std::pair<fs::path, int64_t>> gets_;
    std::vector<fs::path> listed_;
    uint64_t fake_from_ = 0, fake_until_ = 0;  // Simulated download (fake_media), SDL_GetTicksNS.
    size_t next_ = 0, media_next_ = 0;
    std::string media_key_;
    // Set to Refused or Offline to stop until the key changes or the library is scanned again.
    MediaState::Kind media_stop_ = MediaState::Off;
    bool launchbox_on_ = false, launchbox_offline_ = false;
    bool asking_launchbox_ = false;
    unsigned art_changes_ = 0, changes_ = 0;
};

// Serial number of a game: title ID on Switch, SLUS-20312 on PS2, BLUS30001 and CUSA00001 on PS3
// and PS4, and the last 8 digits of the title ID on Wii U. The title ID on 3DS, ULUS10041 on PSP, and the
// four letters of GameCube and Wii discs, in hex on Wii. Empty if unknown. Reads from the file.
std::string console_number(const Game& game);
std::string clean_name(std::string file);  // "Zelda, The (USA)" -> "The Zelda"

Image copy(const Frame& frame);

// Runs the game for a few seconds and saves the most detailed frame. Implements `catui cover`.
bool make_cover(const Launch& launch, const fs::path& out);

}  // namespace catui
