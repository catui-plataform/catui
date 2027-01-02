#pragma once
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

#include "audio/mixer.hpp"
#include "core/launcher.hpp"
#include "core/discord.hpp"
#include "core/files.hpp"
#include "core/party.hpp"
#include "core/account.hpp"
#include "core/party_link.hpp"
#include "session/closings.hpp"
#include "session/netplay.hpp"
#include "core/processors.hpp"
#include "core/profiles.hpp"
#include "core/device_status.hpp"
#include "core/sensors.hpp"
#include "gfx/canvas.hpp"
#include "gfx/cursor.hpp"
#include "gfx/present.hpp"
#include "input/input.hpp"
#include "library/animated.hpp"
#include "library/app_art.hpp"
#include "library/achievements.hpp"
#include "library/art.hpp"
#include "library/library.hpp"
#include "library/drivers.hpp"
#include "library/mods.hpp"
#include "library/play_log.hpp"
#include "library/proton.hpp"
#include "library/steam.hpp"
#include "library/emulators.hpp"
#include "library/store.hpp"
#include "library/updates.hpp"
#include "ui/debug.hpp"
#include "ui/spots.hpp"
#include "ui/dock.hpp"
#include "ui/notices.hpp"
#include "ui/page_share.hpp"
#include "ui/party_grid.hpp"
#include "ui/party_overlay.hpp"
#include "ui/player_bubble.hpp"
#include "ui/player_page.hpp"
#include "ui/pretend.hpp"
#include "ui/account_sync.hpp"
#include "ui/cloud_saves.hpp"
#include "ui/prompts.hpp"
#include "ui/stats.hpp"
#include "ui/touch_pad.hpp"
#include "ui/waves.hpp"

namespace catui {

struct Theme {
    Color back, pattern, panel, panel_light, edge, text, dim, shadow;
};
const Theme& dark_theme();
const Theme& light_theme();
// Panel color, stored by id in the profile. The accent color and corner radius are part of Look.
struct Tint {
    const char *id, *pt, *en;
    Color hue;
    float depth = 1;  // how much of the hue goes into backgrounds and panels
};
const std::vector<Tint>& tints();
const Tint& tint_of(std::string_view id);
const Theme& theme_colors(bool dark, std::string_view tint);
struct FocusColors {
    const char *pt, *en;
    Color from, to;
};
const std::vector<FocusColors>& focus_colors();
struct Corners {
    const char *pt, *en;
    float roundness;
};
const std::vector<Corners>& corners();
// Add new languages here. pt and en are used when our font can't display the native name.
struct LanguageChoice {
    const char* code;
    const char *name, *pt, *en;
    bool portuguese, soon;
};
const std::vector<LanguageChoice>& languages();

namespace brand {
constexpr Color orange = rgb(0xffb320), green = rgb(0x86d11f), leaf = rgb(0x4f9e12),
                cream = rgb(0xfffaf0), ink = rgb(0x2b1608), black = rgb(0x000000);
}

// Visual settings. Screens should always read these values instead of hardcoding them.
struct Look {
    Color accent = rgb(0x4fd46a), accent_to = rgb(0xffe352);
    float speed = 0.22f;
    float roundness = 1;  // 0 is square, 2 is twice as round.
    float panel_radius = 10, tile_radius = 8, key_radius = 5;
    float prompt_size = 1.25f;
    float glass = 0.74f, front_glass = 0.8f, shadow = 1;
    // Panel material: 0 solid, 1 frosted, 2 liquid (GlassLook). glass_blur is in canvas pixels.
    float material = 0, clear_glass = 0.5f, glass_blur = 5, refraction = 1, sheen = 1;
    float halo = 1, room = 1, melt = 1;
    float zoom = 0.11f, floating = 3;
    float drift = 2.5f;
    float opening = 1, bounce = 2.4f;
    float bubble_time = 1.6f;
    float alert_time = 2.5f;
    float notice_time = 4;
    float dock_size = 30, dock_zoom = 1.3f, dock_lift = 12, dock_gap = 6;
    float dock_radius = 22;
    float game_radius = 12;
    int version = 0;  // Incremented on every change, so cached drawings are updated.
    bool still = false;

    int round(float radius) const { return int(radius * roundness + 0.5f); }
    int panel() const { return round(panel_radius); }
    int tile() const { return round(tile_radius); }
    int dock() const { return round(dock_radius); }
    int dock_icon(int size) const { return round(float(size) * 0.36f); }
    int key() const { return round(key_radius); }
    int game() const { return round(game_radius); }
    // Low end interface: no animations or effects, solid panels. Never saved.
    Look lighter() const;
    Look calmer() const;  // Reduced motion: no animations, but keeps the glass and lights.
};
enum class LookTab { Focus, Home, Panel, Button, Dock, Alert, Notice, General, Profile, Count };
const char* name_of(LookTab tab);
struct LookSetting {
    LookTab tab;
    const char *id, *pt, *en;
    float Look::*value;
    float least, most;
};
const std::vector<LookSetting>& look_settings();
struct DockSize {
    const char *pt, *en;
    float scale;
};
const std::vector<DockSize>& dock_sizes();
const std::vector<int>& interface_scales();  // In percent.
struct FitName {
    Fit fit;
    const char *id, *pt, *en;
};
const std::vector<FitName>& fit_names();
// True if the core generates the frames with this look. It does it with less work than CATui, but not
// every core has LSFG 4.
bool core_generates(const GameOptions* options, const FrameGenLook& look);
const GameOption* lossless_option(const GameOptions* options, std::string_view end);  // "_frame_gen", see kLosslessGroup
int option_number(const std::string& value);  // 2 for "2x", 0 for "off"
// The values of the options of the core for this look, all off if CATui generates the frames.
std::vector<std::pair<std::string, std::string>> core_lossless(const GameOptions& options, const FrameGenLook& look, double refresh);
struct GameView {
    Fit fit = Fit::Adjust;
    int size = kFitSizes.fallback;
};

// Wallpaper that replaces the waves (ui/wallpaper): image, GIF or video. veil is the opacity
// of the theme color on top of it, to keep panels readable.
struct Wallpaper {
    fs::path file;
    Motion motion;
    int veil = 30;
    // Files the player added, newest first, up to kMost. Removing one doesn't delete the file.
    std::vector<fs::path> mine;
    static constexpr int kVeilStep = 10, kVeilMost = 80, kMost = 24;
};

enum class InGame { News, Always, Never, Count };

// How the library shows the games. Classic has two views, orbs and a list (Act::View).
enum class LibraryMode { Classic, Accordion, Horizontal, Count };
const char* library_mode_name(LibraryMode mode);

struct Settings {
    int refuses = 0;
    bool inside = false;  // False until a profile is selected. The default look is used until then.
    std::string tint = "graphite";
    bool dark = true, fullscreen = false, portuguese = false;
    bool screen_keyboard = true;
    bool adaptive_text = false;
    bool low_end = false;
    int scale = 100;  // Size of the whole interface, one of interface_scales(). Kept per device.
    // Index of dock_sizes(). Kept per device, since it depends on the size of the screen.
    int dock = kDockSize;
    bool files_grid = false, files_hidden = false;  // File manager (ui/files). Kept per device.
    int files_order = 0;
    bool system_picker = false;  // Files are chosen in the window of the system instead.
    static constexpr int kDockSize = launcher::kBuilt ? 2 : 1;  // Large enough for a finger on Android.
    // text_color: 0 theme, 1 white, 2 black.
    int text_color = 0, colorblind = 0;  // 0 off, 1 protanopia, 2 deuteranopia, 3 tritanopia
    bool reduce_motion = false, strong_focus = false;
    LibraryMode library = LibraryMode::Classic;
    bool home_peek = false;  // The pages beside the one of the home are seen.
    // bubble_stay: 0 default, then 1, 2, 3 or 5 seconds, 5 always. bubble_wait: 0 short, 1 normal,
    // 2 long.
    bool bubble_on = true;
    float bubble_opacity = 1;
    int bubble_stay = 0, bubble_wait = 1;
    Wallpaper wallpaper;
    float volume = 0.8f;
    float music_volume = 1, interface_volume = 1, games_volume = 1;
    int vibration = 2;  // When touching the screen (core/haptics). 0 off, 1 light, 2 medium, 3 strong.
    Look look;
    // Look in the code plus assets/look.json, which is edited with the debug panel (F8).
    Look defaults;
    Look shipped;
    // config.json as this window last saw it. Only changed values are written, since another window
    // may have changed the rest.
    mutable Json computer;
    std::string player;
    std::string prompts = kDefaultPrompts;
    std::string sounds;
    Status status = Status::Free;
    InGame in_game = InGame::News;
    int notice_corner = 0;
    // Options changed by the player for each core or emulator. Default values are not stored.
    std::map<std::string, std::map<std::string, std::string>> core_options;
    std::string option(const std::string& core, const GameOption& o) const;
    void choose_option(const std::string& core, const GameOption& o, const std::string& value);
    // Settings of a single game. They override those of its core or emulator.
    struct GameOwn {
        bool viewed = false;
        GameView view;
        bool hide_mouse = false;
        bool cloud = true;  // Its saves are kept in the account.
        bool achievements = true, encore = false, unofficial = false;  // AchievementRules
        FrameGenLook lossless;
        GameFilter filter;
        std::map<std::string, std::string> options;  // Only the ones that differ from core_options.
        std::optional<bool> body;  // Only if it differs from TouchLook::body.
        bool empty() const { return !viewed && !hide_mouse && cloud && achievements && !encore && !unofficial && !body && filter.id.empty() && lossless == FrameGenLook{} && options.empty(); }
    };
    std::map<std::string, GameOwn> games_own;
    GameView view(const Game& g, GameShape shape) const;
    void set_view(const Game& g, std::optional<GameView> view);
    bool hides_mouse(const Game& g) const;
    bool cloud_save(const std::string& game) const;  // path
    void set_cloud_save(const Game& g, bool on);
    bool earns(const std::string& game, bool GameOwn::* what) const;  // achievements, encore or unofficial of a path
    void set_earns(const Game& g, bool GameOwn::* what, bool on);
    GameFilter filter(const Game& g) const;
    void set_filter(const Game& g, const GameFilter& filter);
    FrameGenLook lossless(const Game& g) const;
    void set_lossless(const Game& g, const FrameGenLook& look);
    void set_hide_mouse(const Game& g, bool hide);
    bool console_body(const Game& g) const;
    void set_console_body(const Game& g, bool on);
    std::string option(const Game& g, const std::string& runner, const GameOption& o) const;
    void choose_option(const Game& g, const std::string& runner, const GameOption& o, const std::string& value);
    std::map<std::string, std::string> options(const Game& g, const std::string& runner) const;
    // Core or emulator selected for a game file, if there is more than one (Library::runners).
    std::map<std::string, std::string> game_cores;
    // pad_order is per computer. mappings only has the ones that differ from Mapping::standard.
    std::vector<std::string> pad_order;
    bool nintendo_face = false;
    std::map<std::string, Mapping> mappings;
    const Mapping& mapping(const std::string& runner) const;
    void controls(Input& input) const;
    struct GamePanel {
        bool left = false, blur = true;
        float opacity = 1;
    } game_panel;
    Stats stats;
    PartyLook party_look;
    TouchLook touch;  // Kept per device, since it depends on the size of the screen.
    std::vector<fs::path> game_folders;  // Games folders shared by all cores.
    std::vector<Core> cores;
    std::vector<fs::path> pc_games;
    std::string proton;
    std::string iidb_key;
    // The one of this profile, kept in its account. The computer may use the one of another profile.
    std::optional<std::string> own_iidb_key;
    bool launchbox = false;
    // Integration with Steam. steam_folder is empty to look for it.
    bool steam = false, steam_art = true;
    bool steam_opens = true;  // Games that need Steam are opened by it (Windows).
    fs::path steam_folder;
    bool updates = true;
    fs::path lossless_file;
    bool discord = true;
    bool cloud_saves = true;  // Only with an account (ui/cloud_saves).
    // RetroAchievements. The rest are what is shown in a game.
    AchievementRules achievements;
    struct AchievementNews {
        bool won = true, progress = true, challenges = true, boards = true, sound = true;
    } achievement_news;
    void load();  // On the first start, also looks for games in common folders.
    void wear(bool in);  // Applies the look and wallpaper of the profile, or the defaults.
    void save() const;  // The look only stores what differs from the defaults.
    void save_defaults();
    mutable unsigned changes = 0;  // Incremented by save().
    // Settings kept in the account (ui/account_sync), read from the files. device: those that depend on
    // the device, like low_end. Folders and options of a single game are not included, and AccountSync
    // adds the wallpaper.
    Json shared(bool alone) const;  // alone: this is the only profile on the computer.
    static Json shared_device();
    void take(const Json& shared, const Json& device);  // device may be null.
};

const Theme& theme_of(const Profile& p);

inline constexpr const char* kVersion = CATUI_VERSION;
// Generation of CATui, the first number of the version: build 1 is all of 1.x (build zero was made in Godot).
inline constexpr int kBuild = [] {
    int n = 0;
    for (const char* c = kVersion; *c >= '0' && *c <= '9'; ++c) n = n * 10 + (*c - '0');
    return n;
}();

class App;

class Screen {
public:
    virtual ~Screen() = default;
    virtual const char* name() const = 0;  // Name used by the API, like "home" or "play".
    virtual bool pointer() const { return true; }
    // False if Act::Back does nothing. The right mouse button then opens the dock (Spots).
    virtual bool goes_back() const { return true; }
    virtual bool backdrop() const { return false; }
    // Called before the backdrop is made, to set App::wave_light.
    virtual void light_backdrop(App&, const Canvas&) {}
    static constexpr int kLines = 360;
    virtual int lines() const { return kLines; }  // Approximate canvas height, before the interface scale (App::lines).
    virtual bool player() const { return false; }
    virtual bool views() const { return false; }
    // Uses Act::PrevArea and Act::NextArea itself, instead of changing the screen, and Act::Copy and
    // Act::Paste.
    virtual bool takes_areas() const { return false; }
    // No profile is active yet, so use the default look.
    virtual bool outside() const { return false; }
    virtual bool typing() const { return false; }
    // A menu or popup is open, so the player page can't be opened.
    virtual bool busy() const { return false; }
    virtual bool asks() const { return false; }  // Waits for an answer before it goes on.
    virtual const char* music() const { return ""; }
    // Song of a profile page to play over the music, or nullptr.
    virtual const Tune* tune() const { return nullptr; }
    virtual void act(App&, Act) {}
    virtual void update(App&, double) {}
    virtual void draw(App&, Canvas&) = 0;
    virtual void draw_over(App&, Canvas&) {}
    virtual void reload(App&) {}
    // The system is suspending the app and may kill it (Android). Save everything here.
    virtual void rest(App&) {}
    // Where the player is, to come back to the same spot (make_place). "screen" is the one to open.
    virtual Json place() const { return {}; }
    virtual const Frame* game() const { return nullptr; }
    virtual Rect game_place() const { return {}; }
    virtual GameFilter game_filter(const App&) const { return {}; }
    virtual FrameGenLook frame_gen(const App&) const { return {}; }
    virtual bool fast_screen(const App& app) const;  // On devices that keep the screen slow, see core/screen_rate.
    // Position of a game on this screen in canvas pixels, for the closing animation. radius is -1
    // for the default corners of a tile.
    virtual Rect landing(int& radius) const { return radius = -1, Rect{}; }
    virtual const Game* open_game() const { return nullptr; }
    virtual void game_menu(App&, std::vector<Menu::Item>&) {}
    virtual const GameOptions* game_options() const { return nullptr; }
    virtual bool in_body() const { return false; }  // The game is inside the body of its console (ui/touch_pad).
    virtual GameShape shape() const { return GameShape::Console; }  // Of the open game.
    bool own_program() const { return shape() == GameShape::Program; }
    virtual bool show_alone(bool) { return false; }  // See Session.
    virtual bool goes_alone() const { return false; }
    virtual void show_below(const Session::Place*) {}
    virtual Rect stats_place() const { return {}; }  // In canvas pixels.
    virtual Session* session() { return nullptr; }
    virtual void set_game_option(App&, const std::string&, const std::string&) {}
};

class App {
public:
    App(bool visible);
    ~App();
    void show(std::unique_ptr<Screen> next) { next_ = std::move(next); }
    // Only one game can be open. It stays paused while another screen is visible.
    Screen* open_game();
    const Game* shown_game();  // The one others can see, or null.
    void leave_game(std::unique_ptr<Screen> next);
    void open_settings(std::string_view part, std::string_view option);
    void back_to_game();
    void drop_kept_game();
    void go_home();  // The home button of the device was pressed (core/launcher).
    void rest();
    // The place kept by rest(), or nullptr if the player has to start again.
    std::unique_ptr<Screen> resume();
    // Where the player last was on that screen. A game there gets the focus instead.
    Json place_with(const std::string& screen, const fs::path& game) const;
    // Animates a closed game back to its position on the next screen (`landing()`).
    void close_game_juice(Image around, Image game, Rect at, int radius);
    // Shows the next screen behind an image that fades out. front draws that image on a canvas with
    // the given number of lines.
    void uncover(int lines, std::function<void(Canvas&)> front);
    // Short reply to something the player did. For anything else use `notices`.
    void alert(std::string text);
    void rescan();
    void find_new_games();  // Added to the folders by other programs.
    void uninstall_steam(int64_t id, const std::string& game);
    void follow_steam();  // Call after changing its settings.
    void list_steam();  // Lists its installed games in the library again.
    void use_profile(const std::string& id);
    // A profile can only be active in one window, or they would overwrite each other's changes.
    bool plays_elsewhere(const std::string& id) const;
    void wear_mods();
    // Closes the paused game first, so it doesn't write any files afterwards.
    void remove_profile();

    void tick(double dt);
    void draw(int window_w, int window_h);
    Screen& screen() { return picker_ ? *picker_ : *screen_; }
    bool on(const std::string& name) const { return screen_ && screen_->name() == name; }

    const Theme& theme() const;
    Profiles profiles;
    Settings settings;
    // settings.look with the accessibility options applied. Recalculated every frame, so don't
    // change it directly.
    Look look;
    void wear_look();
    Mouse mouse() const;
    int lines() const;  // Canvas height for the current screen.
    // False while it belongs to the game. One that is still loading is busy.
    bool leads_mouse() const { return picker_ || !on("play") || screen_->busy() || dock.is_open() || player_page.is_open(); }
    Pointer pointer() const { return leads_mouse() && spots.hand() ? Pointer::Hand : Pointer::Arrow; }
    Spots spots;
    Library library;
    const System* library_system = nullptr;  // Shown by the library, to return to it after a game. nullptr for all.
    Steam steam;
    ArtBook art;
    PlayLog play_log;
    Achievements achievements;
    AppArt app_art;
    Animations animations;
    std::vector<ProtonPackage> protons;
    ProtonStore proton_store;
    Store store;
    Updates updates;
    Mods mods;
    Placing placing;
    Drivers drivers;
    Mixer mixer;
    Input input;
    Canvas canvas;
    Sheet guide;
    Sheet guide_run;
    Prompts prompts;
    Dock dock;
    WaveLight wave_light;
    Notices notices;
    Party party;
    Pretend pretend;
    FriendsLink friends;
    PageShare page_share;
    AccountSync account_sync;
    CloudSaves cloud_saves;
    void take_settings(const Json& shared, const Json& device);  // Settings::take, applied.
    Account account;
    const std::string& my_key() const { return account.token; }
    const std::string guest;  // Guest name used in parties while CATui is open.
    void sign_in(const AccountLink::Answer& a);
    void picture_changed();  // Call after changing the custom picture, so the new one is sent.
    void sign_out();  // Used when deleting a profile. The account itself is not deleted.
    void lose_account();  // The account no longer exists, so the player becomes a guest.
    PartyLink party_link;
    void enter_party(const std::string& code = "");
    void leave_party();
    void invite(const Friend& who);
    bool called(const Friend& who) const;
    void say(const std::string& text, const Friend* to = nullptr);
    const Image* picture_of(const Friend& f);
    const Friend* person(const std::string& key) const;
    void set_party(const PartySetup& setup);
    bool leads() const { return in_party() && party.leader.empty(); }
    bool in_party() const { return party_link.on() || pretend.party() || !party.friends().empty(); }
    bool party_open() const { return party_link.state() == PartyLink::State::On || pretend.party(); }
    std::string party_code() const { return pretend.party() ? "F8TEST" : party_link.code(); }
    void came(const Friend& who);
    // Current netplay session of the party. Set from the loading screen until the player leaves.
    // The leader starts it and the others join automatically, unless they are in another game.
    std::unique_ptr<Netplay> net;
    Closings closings;
    FileJob file_job;
    struct FileHand {  // Copied or cut, to be pasted.
        std::vector<fs::path> files;
        bool cut = false;
    } file_hand;
    bool files_changed = false;  // The library is read again once the file manager closes.
    bool looking_again_ = false;  // For find_new_games.
    Processors processors;
    void play_party();
    void say_net(const std::string& line);
    void join_run();
    bool plays_run() const { return net || party_grid.plays(); }  // The open game is the one of the party.
    void close_games();
    void end_net();
    const Netplay::Start* party_run() const { return running_ ? &*running_ : nullptr; }
    // Round trip time in ms. Empty if connected through the server.
    std::optional<int> way_to(const std::string& id) const;
    // Ping between a party member and the host of the shared game (Netplay::ping). For the host, it's
    // ours. Empty without a shared game.
    std::optional<int> ping_of(const Friend& f) const;
    bool typing() const { return (picker_ && picker_->typing()) || screen_->typing() || player_page.typing() || party_overlay.typing(); }
    void chose(const Friend& who, const PartySetup& setup);
    void heard(const Friend& from, const std::string& text, bool mine, const std::string& with = "");
    PlayerBubble player_bubble;
    PlayerPage player_page;
    PartyOverlay party_overlay;
    std::unique_ptr<class SwitchGame> switch_game;  // Asks before a game closes the open one.
    PartyGrid party_grid;
    // Simulates a party event for the debug panel and the `party` command. Returns false if it's
    // unknown.
    bool fake_party(std::string_view what);
    Sensors sensors;
    DeviceWatch device_watch;
    Discord discord;
    // Fixed values when there is no window, so screenshots are always the same.
    Reading reading(const Sensors::Processes& game = nullptr);
    DeviceStatus device() { return visible && fake_device.battery < 0 ? device_watch.read(time) : fake_device; }
    double time = 0;
    double refresh = 60;
    int window_w = 0, window_h = 0;
    fs::path lossless_dll;
    FrameGenState frame_gen;
    std::string gpu;
    bool quit = false;
    bool visible;
    bool scripted = false;  // Driven by a script (main.cpp).
    // Those of the settings. Nothing earned by a script counts as hardcore.
    AchievementRules achievement_rules(const Game* game = nullptr) const;
    bool fake_widgets = false;
    bool fake_saves = false;
    DeviceStatus fake_device;

private:
    std::unique_ptr<Screen> screen_, next_, kept_;
    std::unique_ptr<Screen> picker_;  // The file manager over the screen that asked for a file (choose_file).
    void pick_files();
    bool keep_ = false;
    std::string alert_;
    struct Closing {
        Image around, game;
        Rect at;
        int radius = 0;
        double from = -1;
    } closing_;
    void draw_closing();
    struct Cover {
        int lines = 0;
        std::function<void(Canvas&)> front;
        Image small;
        std::shared_ptr<const Image> fine;  // Upscaled without filtering, to keep the pixels square.
        float time = 0;
    } cover_;
    void draw_cover();
    bool opens_player();
    void together();
    void meet(bool coming);
    void hear_net();
    void tell_net();
    std::optional<Netplay::Start> running_;
    std::map<std::string, int> ways_;
    std::string inviting_;  // Friend to invite once the party is open.
    std::map<std::string, Image> pictures_;
    std::string my_picture_, my_mark_;
    std::optional<std::string> my_picture_of_;  // Profile of my_picture_. Reset to read it again.
    std::map<std::string, double> called_;
    Hold playing_;
    std::string account_of_;
    AccountLink goodbye_;
    void wear_card(const Friend& card, int banner, const std::string& pixels);
    std::string coming_picture_;  // Hash of a picture being downloaded from the account.
    double coming_since_ = 0;
    double look_next_ = 20;  // delay the first check a bit
    bool looked_ = false;
    double friends_next_ = 0;
    void with_friends(const Friend& me);
    void presence();
    void tell_achievements();
    unsigned returns_ = 0;  // launcher::returns
    std::map<std::string, Json> places_;
    const Game* presence_game_ = nullptr;
    int64_t presence_since_ = 0;
    unsigned presence_changes_ = 0;
    bool presence_on_ = false;
    int presence_party_ = 0;
    std::string presence_party_id_;
    int64_t started_ = 0;
    double alert_from_ = 0, alert_until_ = 0;
    float alert_floor_ = -1;
    Debug debug_;
    float scale_ = 1;
    Worker assets_;
};

std::unique_ptr<Screen> make_boot(App& app);
std::unique_ptr<Screen> make_first(App& app);  // The boot, or where the player was (App::resume).
std::unique_ptr<Screen> make_place(App& app, const Json& place);  // See Screen::place. "game" gets the focus.
// place is used if focus isn't there.
std::unique_ptr<Screen> make_home(App& app, const fs::path& focus = {}, const Json& place = {});
std::unique_ptr<Screen> make_library(App& app, const fs::path& focus = {});
// part and option are the English names of the section and option to open. Pass nothing for the
// first section.
std::unique_ptr<Screen> make_settings(App& app, std::string_view part = {}, std::string_view option = {});
std::unique_ptr<Screen> make_saves(App& app);
std::unique_ptr<Screen> make_achievements(App& app, const fs::path& focus = {});
std::unique_ptr<Screen> make_store(App& app);
std::unique_ptr<Screen> make_apps(App& app, const std::string& focus = {});  // Only while launcher::on(). focus: DeviceApp::id.
std::unique_ptr<Screen> make_profile_page(App& app);
// from is the Screen::name the game was opened from.
std::unique_ptr<Screen> make_back(App& app, const std::string& from, const fs::path& game);
std::unique_ptr<Screen> make_profiles(App& app, bool behind = false);
// first: first start of CATui. Otherwise only shows the steps for a new profile.
std::unique_ptr<Screen> make_welcome(App& app, bool first);
// Passed to the loading screen for the opening animation.
struct Handoff {
    Image icon;
    Rect at;
    int radius = 0;
    Canvas::Kept under;
    std::shared_ptr<const Image> fine;
    Crop crop;
};
// Returns to the previous screen and shows an alert if the game can't start.
std::unique_ptr<Screen> make_loading(App& app, const Game& game, Handoff from = {});
// The same for another app of the device. open returns false if it can't. picture replaces a missing logo.
std::unique_ptr<Screen> make_opening(App& app, const Game& as, const std::string& name, const fs::path& picture, std::function<bool()> open, Handoff from = {});

}  // namespace catui
