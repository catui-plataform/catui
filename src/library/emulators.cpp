#include "library/emulators.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <tuple>
#include <map>

#include "core/json.hpp"
#include "core/platform.hpp"
#include "library/store.hpp"

namespace catui {

#ifdef __ANDROID__
const std::vector<Emulator>& emulators() {
    // Same activities and intents as ES-DE (es_find_rules.xml and es_systems.xml).
    static const char* const view = "android.intent.action.VIEW";
    static const char* const main = "android.intent.action.MAIN";
    static const char* const nfc = "android.nfc.action.TECH_DISCOVERED";  // What yuzu and its forks declare.
    static const EmulatorApp armsx2{{"ps2"}, {"com.armsx2/.MainActivity", "com.armsx2.nightly/com.armsx2.MainActivity", "come.nanodata.armsx2/com.armsx2.MainActivity", "come.nanodata.armsx2/kr.co.iefriends.pcsx2.MainActivity"}, {.action = view}};
    static const EmulatorApp nethersx2{{"ps2"}, {"xyz.aethersx2.android/.EmulationActivity", "xyz.aethersx2.tturnip/xyz.aethersx2.android.EmulationActivity", "xyz.aethersx2.cturnip/xyz.aethersx2.android.EmulationActivity"}, {.action = main, .extra = "bootPath", .fresh = true}};
    static const EmulatorApp eden{{"switch"}, {"dev.eden.eden_emulator/org.yuzu.yuzu_emu.activities.EmulationActivity", "dev.legacy.eden_emulator/org.yuzu.yuzu_emu.activities.EmulationActivity",
                                               "dev.eden.eden_emulator.nightly/org.yuzu.yuzu_emu.activities.EmulationActivity", "dev.legacy.eden_emulator.nightly/org.yuzu.yuzu_emu.activities.EmulationActivity",
                                               "com.miHoYo.Yuanshen/org.yuzu.yuzu_emu.activities.EmulationActivity"}, {.action = nfc}};
    static const EmulatorApp suyu{{"switch"}, {"org.suyu.suyu_emu/org.yuzu.yuzu_emu.activities.EmulationActivity", "org.suyu.suyu_emu.nightly/org.yuzu.yuzu_emu.activities.EmulationActivity",
                                               "org.suyu.suyu_legacy/org.yuzu.yuzu_emu.activities.EmulationActivity"}, {.action = nfc}};
    static const EmulatorApp kenji{{"switch"}, {"org.kenjinx.android/.MainActivity"}, {.action = "org.kenjinx.android.LAUNCH_GAME", .extra = "bootPath"}};
    static const EmulatorApp dolphin{{"gamecube", "wii"}, {"org.dolphinemu.dolphinemu/.ui.main.TvMainActivity"}, {.action = main, .category = "android.intent.category.LEANBACK_LAUNCHER", .extra = "AutoStartFile"}};
    static const EmulatorApp cemu{{"wiiu"}, {"info.cemu.cemu/.emulation.EmulationActivity", "info.cemu.Cemu/.emulation.EmulationActivity"}, {}};
    static const EmulatorApp azahar{{"3ds"}, {"org.azahar_emu.azahar/org.citra.citra_emu.activities.EmulationActivity", "io.github.lime3ds.android/org.citra.citra_emu.activities.EmulationActivity",
                                              "io.github.azaharplus.android/org.citra.citra_emu.activities.EmulationActivity"}, {.fresh = true}};
    static const EmulatorApp melonds{{"nds"}, {"me.magnum.melonds/.ui.emulator.EmulatorActivity"}, {.action = "me.magnum.melonds.LAUNCH_ROM", .extra = "uri"}};
    static const EmulatorApp ppsspp{{"psp"}, {"org.ppsspp.ppssppgold/org.ppsspp.ppsspp.PpssppActivity", "org.ppsspp.ppsspp/.PpssppActivity"}, {.action = view, .category = "android.intent.category.DEFAULT"}};
    static const EmulatorApp duckstation{{"ps1"}, {"com.github.stenzek.duckstation/.EmulationActivity"}, {.extra = "bootPath", .fresh = true}};
    static const EmulatorApp flycast{{"dreamcast"}, {"com.flycast.emulator/.MainActivity", "com.flycast.emulator/com.reicast.emulator.MainActivity"}, {.action = view}};
    static const EmulatorApp m64plus{{"n64"}, {"org.mupen64plusae.v3.fzurita/paulscode.android.mupen64plusae.SplashActivity", "org.mupen64plusae.v3.fzurita.pro/paulscode.android.mupen64plusae.SplashActivity",
                                               "org.mupen64plusae.v3.fzurita.amazon/paulscode.android.mupen64plusae.SplashActivity"}, {.action = view}};
    static const std::vector<Emulator> all = {
        {"armsx2_app", "pcsx2", "ARMSX2", "armsx2", Emulator::None, &armsx2},
        {"nethersx2_app", "nethersx2", "NetherSX2", "nethersx2", Emulator::None, &nethersx2},
        {"eden_app", "eden", "Eden", "eden", Emulator::None, &eden},
        {"suyu_app", "suyu", "Suyu", "suyu", Emulator::None, &suyu},
        {"kenji_app", "kenji", "Kenji-NX", "kenji", Emulator::None, &kenji},
        {"dolphin_app", "dolphin", "Dolphin", "dolphin", Emulator::None, &dolphin},
        {"cemu_app", "cemu", "Cemu", "cemu", Emulator::None, &cemu},
        {"azahar_app", "citra", "Azahar", "azahar", Emulator::None, &azahar},
        {"melonds_app", "melonds", "melonDS", "melonds", Emulator::None, &melonds},
        {"ppsspp_app", "ppsspp", "PPSSPP", "ppsspp", Emulator::None, &ppsspp},
        {"duckstation_app", "duckstation", "DuckStation", "duckstation", Emulator::None, &duckstation},
        {"flycast_app", "flycast", "Flycast", "flycast", Emulator::None, &flycast},
        {"m64plus_app", "mupen64plus_next", "M64Plus FZ", "m64plus", Emulator::None, &m64plus},
    };
    return all;
}
#else
const std::vector<Emulator>& emulators() {
    // Same setup as the Godot version. Switch emulators share a folder, so keys and firmware are
    // only installed once.
    static const std::vector<Emulator> all = {
        {"pcsx2_standalone", "pcsx2", "PCSX2", "pcsx2", Emulator::Bios},
        {"eden_standalone", "eden", "Eden", "switch", Emulator::Keys | Emulator::Firmware},
        {"eglantine_standalone", "eglantine", "Eglantine", "switch", Emulator::Keys | Emulator::Firmware},
        {"lichii_standalone", "lichii", "Lichii", "switch", Emulator::Keys | Emulator::Firmware},
        {"cemu_standalone", "cemu", "Cemu", "cemu"},
        {"rpcs3_standalone", "rpcs3", "RPCS3", "rpcs3"},
        {"shadps4_standalone", "shadps4", "shadPS4", "shadps4"},
    };
    return all;
}
#endif

const Emulator* emulator(std::string_view id) {
    for (const Emulator& e : emulators())
        if (id == e.id || id == e.mark) return &e;
    for (const char* core : {"eden", "armsx2"})
        if (const Emulator* const e = core_files(core); id == e->id) return e;
    return nullptr;
}

const Emulator* core_files(std::string_view core) {
    // The firmware is optional, only some games need it.
    static const Emulator eden{"eden_core", "eden", "Eden", "switch", Emulator::Keys};
    static const Emulator armsx2{"armsx2_core", "pcsx2", "ARMSX2", "pcsx2", Emulator::Bios};  // The same folders and memory cards as PCSX2.
    return core == "eden" ? &eden : core == "armsx2" ? &armsx2 : nullptr;
}

std::string emulator_title(const Emulator& e) { return e.app ? std::string(e.name) + " (app)" : e.name; }

fs::path emulator_program(const Emulator& e) {
    if (e.app) {
        const auto& all = e.app->activities;
        const auto it = std::find_if(all.begin(), all.end(), [](const char* a) { return launcher::installed(a); });
        return it == all.end() ? fs::path() : fs::path(*it);
    }
    const std::string entry = installed_entry(e.id);
    std::error_code ec;
    if (entry.empty() || !fs::is_regular_file(seamless_folder(e.id) / entry, ec)) return {};
    return seamless_folder(e.id) / entry;
}

fs::path emulator_home(const Emulator& e) { return data_dir() / "emulators" / e.home; }

namespace {

bool is(const Emulator& e, const char* mark) { return std::strcmp(e.mark, mark) == 0; }
bool switch_family(const Emulator& e) { return std::strcmp(e.home, "switch") == 0; }

// Paths inside the data folder, which is also used for the XDG folders.
fs::path pcsx2_dir(const Emulator& e) { return emulator_home(e) / "config" / "PCSX2"; }
fs::path pcsx2_ini(const Emulator& e) { return pcsx2_dir(e) / "inis" / "PCSX2.ini"; }
fs::path bios_dir(const Emulator& e) { return pcsx2_dir(e) / "bios"; }
fs::path switch_dir(const Emulator& e) { return emulator_home(e) / "data" / "eden"; }
fs::path keys_dir(const Emulator& e) { return switch_dir(e) / "keys"; }
fs::path firmware_dir(const Emulator& e) { return switch_dir(e) / "nand" / "system" / "Contents" / "registered"; }
// Links a folder to the shared one. Doesn't replace anything that is already there.
void share(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(from, ec);
    if (fs::exists(fs::symlink_status(to, ec))) return;
    fs::create_directories(to.parent_path(), ec);
    fs::create_directory_symlink(from, to, ec);
    if (ec) log("%s: %s", to.string().c_str(), ec.message().c_str());
}

// Updates keys of an ini section and leaves the rest of the file as it was. Creates the section if
// needed and adds new keys at its end.
using Keys = std::vector<std::pair<std::string, std::string>>;
void set_ini(const fs::path& file, const std::string& section, const Keys& keys) {
    std::vector<std::string> lines;
    std::istringstream in(read_text(file));
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    const std::string head = "[" + section + "]";
    if (std::find(lines.begin(), lines.end(), head) == lines.end()) {
        if (!lines.empty() && !lines.back().empty()) lines.push_back("");
        lines.push_back(head);
    }
    for (const auto& [key, value] : keys) {
        const auto at = std::find(lines.begin(), lines.end(), head);
        auto it = at + 1;
        bool found = false;
        for (; it != lines.end() && !(it->size() > 1 && it->front() == '['); ++it) {
            const size_t eq = it->find('=');
            if (eq == std::string::npos) continue;
            std::string name = it->substr(0, eq);
            name.erase(name.find_last_not_of(' ') + 1);
            if (name == key) {
                *it = key + " = " + value, found = true;
                break;
            }
        }
        if (!found) {
            // Insert before the blank lines at the end of the section.
            while (it - 1 != at && (it - 1)->empty()) --it;
            lines.insert(it, key + " = " + value);
        }
    }
    std::string text;
    for (const std::string& l : lines) text += l + "\n";
    write_file(file, text.data(), text.size());
}

std::string get_ini(const fs::path& file, const std::string& section, const std::string& key) {
    std::istringstream in(read_text(file));
    bool inside = false;
    for (std::string line; std::getline(in, line);) {
        if (line.size() > 1 && line.front() == '[') inside = line == "[" + section + "]";
        const size_t eq = line.find('=');
        if (!inside || eq == std::string::npos) continue;
        std::string name = line.substr(0, eq), value = line.substr(eq + 1);
        name.erase(name.find_last_not_of(' ') + 1);
        value.erase(0, value.find_first_not_of(' '));
        if (name == key) return value;
    }
    return "";
}

// Skips the setup wizard and the exit confirmation, and sets the BIOS. PCSX2 resets all settings if
// the version is missing.
void prepare_pcsx2(const Emulator& e) {
    const fs::path ini = pcsx2_ini(e);
    std::error_code ec;
    if (!fs::exists(ini, ec)) {
        const std::string first = "[UI]\nSettingsVersion = 1\n";
        write_file(ini, first.data(), first.size());
    }
    set_ini(ini, "UI", {{"SetupWizardIncomplete", "false"}, {"ConfirmShutdown", "false"}});
    set_ini(ini, "Folders", {{"Bios", bios_dir(e).string()}});
    // Bind player 1 to our virtual controller, the only one it can see (SDL-0).
    set_ini(ini, "InputSources", {{"SDL", "true"}});
    set_ini(ini, "Pad1", {
        {"Type", "DualShock2"}, {"Cross", "SDL-0/FaceSouth"}, {"Circle", "SDL-0/FaceEast"}, {"Square", "SDL-0/FaceWest"}, {"Triangle", "SDL-0/FaceNorth"},
        {"Up", "SDL-0/DPadUp"}, {"Down", "SDL-0/DPadDown"}, {"Left", "SDL-0/DPadLeft"}, {"Right", "SDL-0/DPadRight"},
        {"Select", "SDL-0/Back"}, {"Start", "SDL-0/Start"}, {"L1", "SDL-0/LeftShoulder"}, {"R1", "SDL-0/RightShoulder"},
        {"L2", "SDL-0/+LeftTrigger"}, {"R2", "SDL-0/+RightTrigger"}, {"L3", "SDL-0/LeftStick"}, {"R3", "SDL-0/RightStick"},
        {"LUp", "SDL-0/-LeftY"}, {"LDown", "SDL-0/+LeftY"}, {"LLeft", "SDL-0/-LeftX"}, {"LRight", "SDL-0/+LeftX"},
        {"RUp", "SDL-0/-RightY"}, {"RDown", "SDL-0/+RightY"}, {"RLeft", "SDL-0/-RightX"}, {"RRight", "SDL-0/+RightX"},
        {"LargeMotor", "SDL-0/LargeMotor"}, {"SmallMotor", "SDL-0/SmallMotor"}});
}

// Binds player 1 to our virtual controller, using the GUID SDL gives to virtual gamepads (Eden
// ignores the name CRC). The built-in controller drivers are disabled. The command line version of
// the forks reads sdl2-config.ini.
void prepare_switch(const Emulator& e) {
    const std::string pad = "engine:sdl,guid:ff0000000912000000ca000000007601,port:0,";
    const auto button = [&](int b) { return "\"" + pad + "button:" + std::to_string(b) + "\""; };
    const auto stick = [&](int x) {
        return "\"" + pad + "axis_x:" + std::to_string(x) + ",axis_y:" + std::to_string(x + 1) + ",invert_x:+,invert_y:+,deadzone:0.150000,range:1.000000\"";
    };
    Keys keys = {{"player_0_connected", "true"}, {"player_0_type", "0"},
                 {"player_0_button_a", button(1)}, {"player_0_button_b", button(0)}, {"player_0_button_x", button(3)}, {"player_0_button_y", button(2)},
                 {"player_0_button_minus", button(4)}, {"player_0_button_home", button(5)}, {"player_0_button_plus", button(6)},
                 {"player_0_button_lstick", button(7)}, {"player_0_button_rstick", button(8)}, {"player_0_button_l", button(9)}, {"player_0_button_r", button(10)},
                 {"player_0_button_dup", button(11)}, {"player_0_button_ddown", button(12)}, {"player_0_button_dleft", button(13)}, {"player_0_button_dright", button(14)},
                 {"player_0_button_screenshot", button(15)},
                 // Trigger axes go from -1 to 1 on virtual gamepads, so 0 is half pressed.
                 {"player_0_button_zl", "\"" + pad + "axis:4,threshold:0.0,invert:+\""}, {"player_0_button_zr", "\"" + pad + "axis:5,threshold:0.0,invert:+\""},
                 {"player_0_lstick", stick(0)}, {"player_0_rstick", stick(2)},
                 {"enable_raw_input", "false"}, {"enable_joycon_driver", "false"}, {"enable_procon_driver", "false"}};
    // Tells Qt it's not the default value.
    for (size_t i = 0, n = keys.size(); i < n; ++i) keys.push_back({keys[i].first + "\\default", "false"});
    // Forks read their config from Eden's folder, or from their own (Eglantine since 1.0). Set up
    // both and link the keys and firmware to Eden's, without replacing anything that is already
    // there.
    for (const char* name : {"eden", e.mark}) set_ini(emulator_home(e) / "config" / name / "sdl2-config.ini", "Controls", keys);
    if (!is(e, "eden")) {
        const fs::path own = emulator_home(e) / "data" / e.mark;
        share(keys_dir(e), own / "keys"), share(firmware_dir(e), own / "nand/system/Contents/registered");
    }
    // Lichii finds Eden's folder and refuses to start its command line version until its GUI is
    // asked about migrating. There is nothing to migrate, so mark it as a clean install.
    if (is(e, "lichii")) {
        std::error_code ec;
        const fs::path state = emulator_home(e) / "data" / "lichii.migration";
        if (!fs::exists(state / "complete", ec) && !fs::exists(state / "fresh", ec)) fs::create_directories(state, ec), std::ofstream(state / "fresh") << "1\n";
    }
}

// Checks for a ROMDIR table starting with RESET and a ROMVER entry, like PCSX2 does.
bool is_ps2_bios(const fs::path& file) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size < 1024 || size > 8u * 1024 * 1024) return false;
    std::ifstream in(file, std::ios::binary);
    std::string bytes(size_t(std::min<uintmax_t>(size, 64 * 1024)), '\0');
    in.read(bytes.data(), std::streamsize(bytes.size()));
    static const char reset[10] = {'R', 'E', 'S', 'E', 'T', 0, 0, 0, 0, 0};
    for (size_t at = 0; at + 16 <= bytes.size(); at += 16) {
        if (std::memcmp(bytes.data() + at, reset, 10) != 0) continue;
        for (size_t entry = at; entry + 16 <= bytes.size(); entry += 16) {
            if (bytes[entry] == 0) break;
            if (std::memcmp(bytes.data() + entry, "ROMVER", 6) == 0) return true;
        }
        return false;
    }
    return false;
}

// Arguments: mode, source (zip or file) and destination. Exit codes: 0 done, 2 invalid zip, 4
// required files not found. Only the last part of zip entry names is used, so nothing can be
// written outside of the destination.
constexpr const char* kPlace = R"PY(
import os, sys, shutil, zipfile
mode, source, to = sys.argv[1], sys.argv[2], sys.argv[3]
def bios(data):
    at = data.find(b"RESET\0\0\0\0\0")
    while at >= 0 and at % 16: at = data.find(b"RESET\0\0\0\0\0", at + 1)
    return at >= 0 and b"ROMVER" in data[at:at + 4096]
def wanted(name):
    low = name.lower()
    if mode == "keys": return low in ("prod.keys", "title.keys")
    if mode == "firmware": return low.endswith(".nca")
    return not name.startswith(".") and name != "desktop.ini"
pieces = {}
if zipfile.is_zipfile(source):
    try:
        z = zipfile.ZipFile(source)
        for info in z.infolist():
            name = info.filename.replace('\\', '/').split('/')[-1]
            if info.is_dir() or "__MACOSX" in info.filename or not name or not wanted(name): continue
            pieces[name] = ("zip", info)
    except Exception: sys.exit(2)
else:
    folder, own = os.path.dirname(source), os.path.basename(source)
    stem = own.rsplit(".", 1)[0].lower()
    for name in os.listdir(folder):
        path = os.path.join(folder, name)
        if not os.path.isfile(path) or not wanted(name): continue
        if mode == "bios" and name.rsplit(".", 1)[0].lower() != stem: continue  # selected BIOS and its extra files (NVM, MEC)
        pieces[name] = ("file", path)
def read(kind, it):
    if kind == "zip":
        with z.open(it) as f: return f.read()
    with open(it, "rb") as f: return f.read()
if mode == "keys" and "prod.keys" not in {n.lower() for n in pieces}: sys.exit(4)
if not pieces: sys.exit(4)
def small(kind, it): return (it.file_size if kind == "zip" else os.path.getsize(it)) <= 8 << 20
if mode == "bios" and not any(small(*pieces[n]) and bios(read(*pieces[n])[:65536]) for n in pieces): sys.exit(4)
staging = to + ".new"
shutil.rmtree(staging, ignore_errors=True)
os.makedirs(staging)
try:
    if mode == "bios" and os.path.isdir(to):  # keep the existing ones
        for name in os.listdir(to): shutil.copy2(os.path.join(to, name), os.path.join(staging, name))
    for name, (kind, it) in pieces.items():
        with open(os.path.join(staging, name), "wb") as out: out.write(read(kind, it))
    old = to + ".old"
    shutil.rmtree(old, ignore_errors=True)
    if os.path.isdir(to): os.replace(to, old)
    os.makedirs(os.path.dirname(to), exist_ok=True)
    os.replace(staging, to)
    shutil.rmtree(old, ignore_errors=True)
finally:
    shutil.rmtree(staging, ignore_errors=True)
)PY";

// The same for keys and firmware on Android, which has no Python.
[[maybe_unused]] constexpr const char* kPlaceShell = R"sh(
mode=$1 source=$2 to=$3 new=$3.new old=$3.old
rm -rf "$new" "$old" && mkdir -p "$new/all" || exit 1
trap 'rm -rf "$new"' EXIT
cd "$new" || exit 1  # find reads the current folder, and apps can't read /
if [ "$(head -c 2 "$source")" = PK ]; then
    unzip -oq "$source" -d "$new/all" </dev/null || exit 2
    from=$new/all depth=99
else
    from=$(dirname "$source") depth=1
fi
if [ "$mode" = keys ]; then set -- -iname prod.keys -o -iname title.keys; else set -- -iname '*.nca'; fi
find "$from" -maxdepth $depth -type f \( "$@" \) -exec cp {} "$new" \; || exit 1
rm -rf "$new/all"
if [ "$mode" = keys ]; then [ -f "$new/prod.keys" ] || exit 4; else [ -n "$(ls "$new")" ] || exit 4; fi
[ ! -d "$to" ] || mv "$to" "$old" || exit 1
mv "$new" "$to" && rm -rf "$old"
)sh";

}  // namespace

namespace {

using Values = std::vector<std::pair<std::string, std::string>>;

// Console languages. Each emulator has its own list and numbering.
Values languages(const std::vector<std::string>& has) {
    static const std::vector<std::tuple<const char*, const char*, const char*>> all = {
        {"pt-br", "português (br)", "portuguese (br)"}, {"en", "inglês (eua)", "english (us)"}, {"en-gb", "inglês (uk)", "english (uk)"},
        {"es-419", "espanhol (latam)", "spanish (latam)"}, {"es", "espanhol (es)", "spanish (es)"},
        {"pt", "português (pt)", "portuguese (pt)"}, {"fr", "francês", "french"}, {"fr-ca", "francês (ca)", "french (ca)"},
        {"de", "alemão", "german"}, {"it", "italiano", "italian"}, {"nl", "holandês", "dutch"}, {"ru", "russo", "russian"},
        {"ja", "japonês", "japanese"}, {"ko", "coreano", "korean"}, {"zh-hans", "chinês simples", "chinese (simpl.)"},
        {"zh-hant", "chinês tradicional", "chinese (trad.)"}};
    Values out = {{"auto", tr("como o catui", "as catui")}};
    for (const auto& [id, pt, en] : all)
        if (std::find(has.begin(), has.end(), id) != has.end()) out.push_back({id, tr(pt, en)});
    return out;
}
std::string language_of(const std::string& chosen) { return chosen == "auto" || chosen.empty() ? (portuguese() ? "pt-br" : "en") : chosen; }

// Language IDs for the Switch (Eden's Language enum) and the PS4 (SCE).
const std::map<std::string, int> kSwitchLanguage = {{"ja", 0}, {"en", 1}, {"fr", 2}, {"de", 3}, {"it", 4}, {"es", 5}, {"ko", 7}, {"nl", 8}, {"pt", 9},
                                                   {"ru", 10}, {"en-gb", 12}, {"fr-ca", 13}, {"es-419", 14}, {"zh-hans", 15}, {"zh-hant", 16}, {"pt-br", 17}};
const std::map<std::string, int> kPs4Language = {{"ja", 0}, {"en", 1}, {"fr", 2}, {"es", 3}, {"de", 4}, {"it", 5}, {"nl", 6}, {"pt", 7}, {"ru", 8},
                                                {"ko", 9}, {"zh-hant", 10}, {"zh-hans", 11}, {"pt-br", 17}, {"en-gb", 18}, {"es-419", 20}, {"fr-ca", 22}};
std::vector<std::string> keys_of(const std::map<std::string, int>& m) {
    std::vector<std::string> out;
    for (const auto& [k, v] : m) out.push_back(k);
    return out;
}
// Region that matches a language. Games may start in another language if the region doesn't support
// it.
int switch_region(const std::string& language) {
    if (language == "ja") return 0;
    if (language == "en" || language == "pt-br" || language == "es-419" || language == "fr-ca") return 1;
    if (language == "zh-hans") return 4;
    if (language == "ko") return 5;
    if (language == "zh-hant") return 6;
    return 2;
}

GameOption option(const char* key, const char* pt, const char* en, const char* info_pt, const char* info_en, Values values, const char* fallback) {
    GameOption o;
    o.key = key, o.label = tr(pt, en), o.info = tr(info_pt, info_en), o.values = std::move(values), o.fallback = o.value = fallback;
    return o;
}
std::string chosen_of(const GameOptions& all, const std::map<std::string, std::string>& chosen, const std::string& key) {
    if (const auto at = chosen.find(key); at != chosen.end()) return at->second;
    for (const GameOption& o : all.all)
        if (o.key == key) return o.fallback;
    return "";
}

}  // namespace

GameOptions emulator_options(const Emulator& e) {
    GameOptions out;
    if (e.app) return out;
    const Values on_off = {{"true", tr("ligado", "on")}, {"false", tr("desligado", "off")}};
    if (switch_family(e)) {
        out.all.push_back(option("language", "idioma do console", "console language", "o idioma em que os jogos abrem", "the language games open in",
                                 languages(keys_of(kSwitchLanguage)), "auto"));
        out.all.push_back(option("docked", "modo", "mode", "na tv o jogo roda em 1080p; portátil, em 720p e mais leve",
                                 "docked runs games at 1080p; handheld, at 720p and lighter", {{"docked", tr("na tv", "docked")}, {"handheld", tr("portátil", "handheld")}}, "docked"));
        // Video options from [Renderer]. Values are the same in Eden 0.2 and its forks, except for
        // the GPU accuracy, which the forks split in two. "auto" keeps the default.
        const std::pair<std::string, std::string> own = {"auto", tr("padrão", "default")};
        out.all.push_back(option("resolution_setup", "resolução", "resolution", "a do console vezes esta: mais nítido e mais pesado",
                                 "the console's times this: sharper and heavier",
                                 {own, {"1", "0.5x"}, {"3", "1x"}, {"5", "1.5x"}, {"6", "2x"}, {"7", "3x"}, {"8", "4x"}}, "auto"));
        out.all.push_back(option("scaling_filter", "filtro de escala", "scaling filter", "como a imagem cresce até a tela", "how the picture grows to the screen",
                                 {own, {"0", tr("pixels", "nearest")}, {"1", tr("bilinear", "bilinear")}, {"2", tr("bicúbico", "bicubic")},
                                  {"5", "scaleforce"}, {"6", "fsr"}},
                                 "auto"));
        out.all.push_back(option("anti_aliasing", "anti-serrilhado", "anti-aliasing", "bordas mais lisas", "smoother edges",
                                 {own, {"0", tr("desligado", "off")}, {"1", "fxaa"}, {"2", "smaa"}}, "auto"));
        out.all.push_back(option("aspect_ratio", "proporção", "aspect ratio", "a forma da imagem do jogo", "the shape of the game's picture",
                                 {own, {"0", "16:9"}, {"1", "4:3"}, {"2", "21:9"}, {"3", "16:10"}, {"4", tr("esticar", "stretch")}}, "auto"));
        out.all.push_back(option("use_vsync", "vsync", "vsync", "sem cortes na imagem; desligado, um pouco mais rápido", "no tearing; off, a little faster",
                                 {own, {"2", tr("ligado", "on")}, {"0", tr("desligado", "off")}}, "auto"));
        out.all.push_back(option("gpu_accuracy", "precisão da gpu", "gpu accuracy", "mais alta: menos erros de imagem, mais pesada",
                                 "higher: fewer glitches, heavier",
                                 is(e, "eden") ? Values{own, {"0", tr("baixa", "low")}, {"1", tr("média", "medium")}, {"2", tr("alta", "high")}}
                                               : Values{own, {"0", tr("baixa", "low")}, {"1", tr("alta", "high")}},
                                 "auto"));
        if (!is(e, "eden"))  // Only the forks have frame generation.
            out.all.push_back(option("frame_gen", "quadros gerados", "frame generation", "quadros a mais entre os do jogo; pode borrar o que se mexe",
                                     "more frames between the game's own; may smear what moves", {own, {"true", tr("ligado", "on")}, {"false", tr("desligado", "off")}},
                                     "auto"));
    } else if (is(e, "shadps4")) {
        out.all.push_back(option("language", "idioma do console", "console language", "o idioma em que os jogos abrem", "the language games open in",
                                 languages(keys_of(kPs4Language)), "auto"));
        out.all.push_back(option("resolution", "resolução interna", "internal resolution", "maior: mais nítido e mais pesado", "higher: sharper and heavier",
                                 {{"720", "720p"}, {"1080", "1080p"}, {"1440", "1440p"}, {"2160", "4k"}}, "720"));
        out.all.push_back(option("neo", "modo ps4 pro", "ps4 pro mode", "os jogos que têm, usam o que o pro tem a mais", "games that have it use what the pro adds",
                                 on_off, "false"));
    } else if (is(e, "pcsx2")) {
        out.all.push_back(option("upscale", "resolução interna", "internal resolution", "a do ps2 vezes esta: mais nítido e mais pesado",
                                 "the ps2's times this: sharper and heavier", {{"1", tr("nativa", "native")}, {"2", "2x"}, {"3", "3x"}, {"4", "4x"}}, "1"));
        out.all.push_back(option("widescreen", "tela larga", "widescreen", "os jogos que têm um patch abrem em 16:9", "games with a patch open in 16:9",
                                 on_off, "false"));
        out.all.push_back(option("fast_boot", "pular a abertura do ps2", "skip the ps2 intro", "o jogo abre direto, sem o logo do console",
                                 "the game opens at once, with no logo of the console", on_off, "true"));
    }
    out.groups = {{"console", tr("console", "console")}, {"video", tr("imagem", "picture")}};
    for (GameOption& o : out.all) o.group = o.key == "language" || o.key == "docked" || o.key == "neo" || o.key == "fast_boot" ? "console" : "video";
    return out;
}

// Writes the options to the emulator's config right before launching. Everything else changed in
// its own UI is kept.
static void apply_options(const Emulator& e, const std::map<std::string, std::string>& chosen) {
    const GameOptions all = emulator_options(e);
    const auto get = [&](const char* key) { return chosen_of(all, chosen, key); };
    if (switch_family(e)) {
        const std::string language = language_of(get("language"));
        const auto number = kSwitchLanguage.find(language);
        const Keys keys = {{"language_index", std::to_string(number == kSwitchLanguage.end() ? 1 : number->second)}, {"language_index\\default", "false"},
                           {"region_index", std::to_string(switch_region(language))}, {"region_index\\default", "false"},
                           {"use_docked_mode", get("docked") == "handheld" ? "0" : "1"}, {"use_docked_mode\\default", "false"}};
        Keys video;  // "auto" is written as Qt's marker for a default value.
        for (const GameOption& o : all.all) {
            if (o.key == "language" || o.key == "docked") continue;
            const std::string value = get(o.key.c_str());
            if (value == "auto") video.push_back({o.key + "\\default", "true"});
            else video.push_back({o.key, value}), video.push_back({o.key + "\\default", "false"});
        }
        for (const char* name : {"eden", e.mark}) {
            const fs::path ini = emulator_home(e) / "config" / name / "sdl2-config.ini";
            set_ini(ini, "System", keys), set_ini(ini, "Renderer", video);
        }
    } else if (is(e, "shadps4")) {
        // The emulator fills in anything missing from this file.
        const fs::path file = emulator_home(e) / "data" / "shadPS4" / "config.json";
        Json config = Json::object();
        try {
            if (Json read = Json::parse(read_text(file)); read.is_object()) config = read;
        } catch (...) {}
        for (const char* part : {"General", "GPU"})
            if (!config[part].is_object()) config[part] = Json::object();
        const auto number = kPs4Language.find(language_of(get("language")));
        config["General"]["console_language"] = number == kPs4Language.end() ? 1 : number->second;
        config["General"]["neo_mode"] = get("neo") == "true";
        const int high = std::atoi(get("resolution").c_str());
        config["GPU"]["internal_screen_height"] = high > 0 ? high : 720, config["GPU"]["internal_screen_width"] = (high > 0 ? high : 720) * 16 / 9;
        const std::string text = config.dump(2);
        write_file(file, text.data(), text.size());
    } else if (is(e, "pcsx2")) {
        const fs::path ini = pcsx2_ini(e);
        set_ini(ini, "EmuCore/GS", {{"upscale_multiplier", get("upscale")}});
        set_ini(ini, "EmuCore", {{"EnableWideScreenPatches", get("widescreen")}, {"EnableFastBoot", get("fast_boot")}});
    }
}

// Only emulators with player 1 bound to our controllers. Cemu and RPCS3 read the real ones for now.
bool emulator_pads(const Emulator& e) { return !e.app && !is(e, "cemu") && !is(e, "rpcs3"); }

Launch emulator_launch(const Emulator& e, const fs::path& program, const fs::path& game, const std::map<std::string, std::string>& chosen) {
    Launch l;
    l.game = game, l.program = program, l.workdir = program.parent_path();
    const fs::path home = emulator_home(e);
    std::error_code ec;
    for (const char* part : {"config", "data", "cache"}) fs::create_directories(home / part, ec);
    l.env = {{"XDG_CONFIG_HOME", (home / "config").string()}, {"XDG_DATA_HOME", (home / "data").string()}, {"XDG_CACHE_HOME", (home / "cache").string()},
             // Extract the AppImage instead of mounting it. If the FUSE mount goes away while the
             // game is running it crashes with SIGBUS, and mounts can be left behind.
             {"APPIMAGE_EXTRACT_AND_RUN", "1"}, {"TMPDIR", (home / "cache").string()}};
    // Eden and Cemu use SDL2, the others SDL3.
    l.pads = emulator_pads(e) ? 1 : 0, l.sdl = is(e, "eden") || is(e, "cemu") ? 2 : 3;
    // Extracted AppImage with its libraries in lib/ (older packages of the Eden forks). Packages
    // with bin/ and lib/ don't need this.
    if (fs::is_directory(program.parent_path() / "lib", ec)) {
        const char* more = getenv("LD_LIBRARY_PATH");
        l.env.push_back({"LD_LIBRARY_PATH", (program.parent_path() / "lib").string() + (more && *more ? std::string(":") + more : "")});
    }
    const std::string file = game.string();
    if (is(e, "pcsx2")) prepare_pcsx2(e), l.args = {"-batch", "-nogui", "-nofullscreen", "--", file};
    else if (switch_family(e)) {
        prepare_switch(e);
        // Eden's AppImage expects the program to run as the first argument. The others already are
        // the command line version.
        if (program.extension() == ".AppImage") l.args = {"eden-cli"};
        l.args.insert(l.args.end(), {"-g", file});
    } else if (is(e, "cemu")) l.args = {"--fullscreen=false", "--game", file};
    else if (is(e, "rpcs3")) l.args = {"--no-gui", file};
    else if (is(e, "shadps4")) l.args = {"--fullscreen", "false", "--game", file};
    apply_options(e, chosen);
    return l;
}

void share_achievements(const Emulator& e, const std::string& name, const std::string& token, bool encore, bool unofficial) {
    const fs::path ini = pcsx2_ini(e), secrets = ini.parent_path() / "secrets.ini";
    std::error_code ec;
    if (token.empty()) {
        if (get_ini(ini, "Achievements", "FromCATui") != "true") return;
        set_ini(ini, "Achievements", {{"Enabled", "false"}, {"Username", ""}, {"Token", ""}, {"FromCATui", "false"}});
        if (fs::exists(secrets, ec)) set_ini(secrets, "Achievements", {{"Token", ""}});
        return;
    }
    // Newer versions move the token to secrets.ini.
    set_ini(ini, "Achievements", {{"Enabled", "true"}, {"Username", name}, {"Token", token}, {"EncoreMode", encore ? "true" : "false"}, {"UnofficialTestMode", unofficial ? "true" : "false"}, {"FromCATui", "true"}});
    fs::permissions(ini, fs::perms::owner_read | fs::perms::owner_write, ec);
}

fs::path core_home(const Emulator& e) { return data_dir() / "system" / e.mark; }

static void link_lossless(const fs::path& link, const fs::path& lossless) {
    std::error_code ec;
    if (lossless.empty() || fs::read_symlink(link, ec) == lossless) return;
    fs::create_directories(link.parent_path(), ec);
    fs::remove(link, ec);
    fs::create_symlink(lossless, link, ec);
}

void prepare_core(const Emulator& e, const fs::path& lossless) {
    link_lossless(core_home(e) / "lossless" / "Lossless.dll", lossless);
    if (e.needs & Emulator::Bios) {
        // The core takes the first one it finds, so it only sees the chosen one, with its other files (NVM, MEC).
        std::error_code ec;
        const fs::path there = core_home(e) / "bios", stem = fs::path(chosen_bios(e)).stem();
        fs::create_directories(there, ec);
        for (const auto& f : fs::directory_iterator(there, ec))
            if (f.is_symlink(ec)) fs::remove(f.path(), ec);  // The rest is of the core, like the clock of the console.
        for (const auto& f : fs::directory_iterator(bios_dir(e), ec))
            if (f.path().stem() == stem && !fs::exists(there / f.path().filename(), ec)) fs::create_symlink(f.path(), there / f.path().filename(), ec);
        share(core_home(*core_files("eden")) / "gpu_drivers", core_home(e) / "gpu_drivers");
        return;
    }
    share(keys_dir(e), core_home(e) / "keys");
    share(firmware_dir(e), core_home(e) / "nand/system/Contents/registered");
}

bool has_keys(const Emulator& e) {
    std::error_code ec;
    return switch_family(e) && fs::is_regular_file(keys_dir(e) / "prod.keys", ec);
}

int firmware_count(const Emulator& e) {
    std::error_code ec;
    if (!switch_family(e) || !fs::is_directory(firmware_dir(e), ec)) return 0;
    int n = 0;
    for (const auto& f : fs::directory_iterator(firmware_dir(e), ec)) n += f.path().extension() == ".nca" ? 1 : 0;
    return n;
}

std::vector<std::string> bioses(const Emulator& e) {
    std::vector<std::string> out;
    std::error_code ec;
    if (!(e.needs & Emulator::Bios) || !fs::is_directory(bios_dir(e), ec)) return out;
    for (const auto& f : fs::directory_iterator(bios_dir(e), ec))
        if (f.is_regular_file(ec) && is_ps2_bios(f.path())) out.push_back(f.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}

std::string chosen_bios(const Emulator& e) {
    if (!(e.needs & Emulator::Bios)) return "";
    const std::string file = get_ini(pcsx2_ini(e), "Filenames", "BIOS");
    std::error_code ec;
    return !file.empty() && fs::is_regular_file(bios_dir(e) / file, ec) ? file : "";
}

void choose_bios(const Emulator& e, const std::string& file) {
    std::error_code ec;
    if (!fs::exists(pcsx2_ini(e), ec)) prepare_pcsx2(e);
    set_ini(pcsx2_ini(e), "Filenames", {{"BIOS", file}});
}

std::string emulator_missing(const Emulator& e) {
    const std::string where = std::string(tr("veja em emulação // ", "see emulation // ")) + e.mark;
    if ((e.needs & Emulator::Bios) && chosen_bios(e).empty()) return tr("falta a bios: ", "no bios: ") + where;
    const bool keys = (e.needs & Emulator::Keys) && !has_keys(e), firmware = (e.needs & Emulator::Firmware) && !firmware_count(e);
    if (keys && firmware) return tr("faltam as chaves e o firmware: ", "no keys and no firmware: ") + where;
    if (keys) return tr("faltam as chaves: ", "no keys: ") + where;
    if (firmware) return tr("falta o firmware: ", "no firmware: ") + where;
    return "";
}

void Placing::start(Kind k, const Emulator& e, const fs::path& source) {
    if (busy()) return;
    kind = k, emulator_id = e.id, done.clear(), trouble.clear();
    const fs::path to = k == Keys ? keys_dir(e) : k == Firmware ? firmware_dir(e) : bios_dir(e);
    const char* mode = k == Keys ? "keys" : k == Firmware ? "firmware" : "bios";
#ifdef __ANDROID__
    const std::vector<std::string> args{"/system/bin/sh", "-c", kPlaceShell, "sh", mode, source.string(), to.string()};
#else
    const std::vector<std::string> args{"python3", "-I", "-c", kPlace, mode, source.string(), to.string()};
#endif
    if (!job_.start(args)) trouble = tr("não deu pra abrir o python3", "python3 could not be started");
}

void Placing::update() {
    int code = 0;
    if (!busy() || !job_.ended(code)) return;
    const char* what = kind == Keys ? tr("chaves", "keys") : kind == Firmware ? tr("firmware", "firmware") : tr("bios", "bios");
    if (code == 0) done = what;
    else if (code == 4) trouble = std::string(tr("não tem ", "no ")) + what + tr(" nesse arquivo", " in that file");
    else if (code == 2) trouble = tr("não deu pra ler esse zip", "that zip could not be read");
    else trouble = std::string(tr("não deu pra instalar: ", "could not install: ")) + what;
}

}  // namespace catui
