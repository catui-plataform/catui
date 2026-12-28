// CATui as the home screen of the device, where it also opens the other apps. Only Android supports
// it (platforms/android/launcher.cpp), and the player has to turn it on. The screens for it
// (ui/apps, ui/app_edit, ui/app_tile, library/app_art) are only built there.
// Games are also opened in the apps of the emulators (library/emulators), home screen or not.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace catui::launcher {

struct DeviceApp {
    std::string id, name;
    std::string title;  // Name in English, used to search for its art.
    std::string version;
    std::filesystem::path picture;  // A 16:9 banner or a square icon.
};

// How the app of an emulator is given a game.
struct Handover {
    const char *action = "", *category = "";
    const char* extra = "";  // Extra with the address of the game. Empty to send it as the data.
    bool fresh = false;  // Closes the game it had open.
};

#ifdef __ANDROID__
inline constexpr bool kBuilt = true;

bool supported();
bool on();
// The system asks the player to confirm, so on() changes later, or never.
void turn(bool on);

std::vector<DeviceApp> apps();
unsigned changes();  // Incremented when the list of apps changes.
bool open(const DeviceApp& app);
void open_details(const DeviceApp& app);  // System page to uninstall or stop the app.

// Activities are named like "org.ppsspp.ppsspp/.PpssppActivity".
bool installed(const std::string& activity);
bool play(const std::string& activity, const Handover& how, const std::filesystem::path& game);
bool open_app(const std::string& activity);  // The app the activity is part of.
unsigned returns();  // Incremented when the player comes back to CATui.

// Returns true once after the home button is pressed.
bool take_home_press();
#else
inline constexpr bool kBuilt = false;

constexpr bool supported() { return false; }
constexpr bool on() { return false; }
inline void turn(bool) {}
inline bool installed(const std::string&) { return false; }
inline bool play(const std::string&, const Handover&, const std::filesystem::path&) { return false; }
inline bool open_app(const std::string&) { return false; }
constexpr unsigned returns() { return 0; }
constexpr bool take_home_press() { return false; }
#endif

}  // namespace catui::launcher
