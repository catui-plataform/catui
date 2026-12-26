// CATui as the home screen of the device, where it also opens the other apps. Only Android supports
// it (platforms/android/launcher.cpp), and the player has to turn it on. The screens for it
// (ui/apps, ui/app_edit, ui/app_tile, library/app_art) are only built there.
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

// Returns true once after the home button is pressed.
bool take_home_press();
#else
inline constexpr bool kBuilt = false;

constexpr bool supported() { return false; }
constexpr bool on() { return false; }
inline void turn(bool) {}
constexpr bool take_home_press() { return false; }
#endif

}  // namespace catui::launcher
