#pragma once
// Standalone emulators (Seamless) installed from the store: which systems they run, how to launch a
// game, their data folders and the system files they need (PS2 BIOS, Switch keys and firmware).
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/launcher.hpp"
#include "library/library.hpp"
#include "session/session.hpp"

namespace catui {

namespace fs = std::filesystem;

// On Android the emulators are apps the player installs. They have their own settings, saves and system files.
struct EmulatorApp {
    std::vector<const char*> systems;
    std::vector<const char*> activities;  // One for each edition of the app, the first one installed is used.
    launcher::Handover how;
};

struct Emulator {
    enum Needs { None = 0, Bios = 1, Keys = 2, Firmware = 4 };
    const char* id;  // Store id, like "pcsx2_standalone".
    const char* mark;  // Icon in assets/cores and name in the settings.
    const char* name;
    // Data folder inside data_dir()/emulators. Emulators for the same console share it, along with
    // the keys and firmware.
    const char* home;
    int needs = None;
    const EmulatorApp* app = nullptr;
};
const std::vector<Emulator>& emulators();
const Emulator* emulator(std::string_view id);
// Files of the console a core needs, shared with the emulators of that console. nullptr for most cores.
const Emulator* core_files(std::string_view core);
// Makes them available to the core. Call it before opening a game. lossless: the Lossless.dll of the player,
// for the frame generation of Eden.
void prepare_core(const Emulator& e, const fs::path& lossless);
// Folder where that core keeps everything, inside the system folder.
fs::path core_home(const Emulator& e);

std::string emulator_title(const Emulator& e);  // Tells an app from the core of the same name.
fs::path emulator_program(const Emulator& e);  // Empty if not installed. The activity of an EmulatorApp.
fs::path emulator_home(const Emulator& e);  // data_dir()/emulators/<home>
// Creates the launch info. chosen has the options changed by the player (emulator_options), which
// are written to the emulator's config. Everything else uses our defaults.
bool emulator_pads(const Emulator& e);  // True if it uses our virtual controllers (Launch::pads).
Launch emulator_launch(const Emulator& e, const fs::path& program, const fs::path& game, const std::map<std::string, std::string>& chosen = {});
// Signs PCSX2 in to RetroAchievements. Without a token it only signs out an account that was put there by us.
void share_achievements(const Emulator& e, const std::string& name, const std::string& token, bool encore, bool unofficial);
// Options we can set, in the same format as core options. The console language goes first, with
// "auto" following CATui's.
GameOptions emulator_options(const Emulator& e);
// Message about missing system files, or an empty string.
std::string emulator_missing(const Emulator& e);

bool has_keys(const Emulator& e);
int firmware_count(const Emulator& e);
std::vector<std::string> bioses(const Emulator& e);
std::string chosen_bios(const Emulator& e);  // BIOS in use, or an empty string.
void choose_bios(const Emulator& e, const std::string& file);

// Installs system files from a zip or a single file. Runs in a separate process, since a firmware
// has hundreds of MB.
class Placing {
public:
    enum Kind { Keys, Firmware, Bios };
    bool busy() const { return job_.busy(); }
    void start(Kind kind, const Emulator& e, const fs::path& source);
    void update();
    std::string done;  // Name of the installed file. Cleared by the UI.
    std::string trouble;
    Kind kind = Keys;
    std::string emulator_id;

private:
    Job job_;
};

}  // namespace catui
