#include "library/save_sets.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <map>

#include "core/hash.hpp"
#include "core/profiles.hpp"
#include "core/zip.hpp"

namespace catui {

fs::path saves_folder() { return profile_data_dir() / "saves"; }
fs::path saves_before() { return profile_data_dir() / "saves-before"; }

static constexpr size_t kFiles = 1000;
static constexpr const char* kUser = "user";  // In the place of the user of the Switch, see portable().

static std::vector<std::string> parts_of(const fs::path& inside) {
    std::vector<std::string> out;
    for (const fs::path& p : inside) out.push_back(p.generic_string());
    return out;
}
static bool is_hex(const std::string& s, size_t digits) { return s.size() == digits && s.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos; }
static std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(uint8_t(c)));
    return s;
}
static bool is_one_of(const std::string& s, std::initializer_list<const char*> all) { return std::find(all.begin(), all.end(), s) != all.end(); }
static bool is_switch(const std::string& emulator) { return emulator == "eden" || emulator == "suyu" || emulator == "eglantine" || emulator == "lichii"; }

static bool has_one_file(const std::string& console) { return is_one_of(console, {"nes", "snes", "gb", "gba", "megadrive", "n64", "nds", "ps1", "dreamcast"}); }

uint64_t save_set_most(const std::string& name) {
    constexpr uint64_t kMB = 1 << 20;
    const size_t at = name.find('/');
    const std::string console = name.substr(0, at);
    if (console == "emulators") {
        const std::string emulator = name.substr(at + 1, name.find('/', at + 1) - at - 1);
        return emulator == "pcsx2" ? 70 * kMB : is_switch(emulator) || is_one_of(emulator, {"rpcs3", "shadps4", "cemu"}) ? 128 * kMB : 0;
    }
    if (has_one_file(console)) return console == "nds" ? 9 * kMB : kMB;
    return console == "3ds" ? 64 * kMB : console == "wii" || console == "psp" ? 32 * kMB : console == "gamecube" ? 17 * kMB : 0;
}

std::string save_set_console(const std::string& name) {
    const size_t at = name.find('/');
    if (name.substr(0, at) != "emulators") return name.substr(0, at);
    static const std::map<std::string, std::string> consoles{{"pcsx2", "ps2"}, {"rpcs3", "ps3"}, {"shadps4", "ps4"}, {"cemu", "wiiu"}, {"eden", "switch"}, {"suyu", "switch"}, {"eglantine", "switch2"}, {"lichii", "switch2"}};
    const auto it = consoles.find(name.substr(at + 1, name.find('/', at + 1) - at - 1));
    return it == consoles.end() ? "" : it->second;
}

bool save_set_shared(const std::string& name) {
    return name.starts_with("emulators/pcsx2/") || name.starts_with("ps1/pcsx-card") || name.starts_with("dreamcast/vmu_save") || name.starts_with("gamecube/MemoryCard");
}

std::string save_set_number(const std::string& name) {
    const std::string console = save_set_console(name), last = lower(name.substr(name.rfind('/') + 1));
    if (name.starts_with("emulators/")) return console == "ps2" ? "" : console == "ps3" ? last.substr(0, 9) : last;
    if (console == "psp") return last;
    if (console == "3ds" || console == "wii") return last.starts_with("title-") && last.size() == 22 ? last.substr(console == "wii" ? 14 : 6) : "";
    const size_t at = last.find('-');  // 01-GZLE-gczelda
    return console == "gamecube" && at != std::string::npos && last.find('-', at + 1) == at + 5 ? last.substr(at + 1, 4) : "";
}

bool save_set_tells_game(const std::string& name) { return !save_set_shared(name) && (name.starts_with("emulators/") || has_one_file(name.substr(0, name.find('/')))); }

// The server refuses what doesn't follow the same rules (save_rules.js there), so they change together.
std::string save_set_of(const fs::path& inside) {
    const std::vector<std::string> p = parts_of(inside);
    const size_t n = p.size();
    if (n < 2) return "";
    const fs::path last = p.back();
    const std::string end = lower(last.extension().string());
    if (p[0] == "emulators") {
        if (n < 3) return "";
        const std::string& emulator = p[1];
        const std::string start = "emulators/" + emulator + "/";
        if (emulator == "pcsx2") return p[2].size() > 4 && lower(p[2]).ends_with(".ps2") ? start + p[2] : "";
        // <space>/<user>/<title>/...
        if (is_switch(emulator)) return n >= 6 && is_hex(p[2], 16) && is_hex(p[4], 16) ? start + lower(p[4]) : "";
        if (n < 4) return "";
        if (emulator == "cemu") return is_hex(p[2], 8) ? start + p[2] : "";
        const bool is_title = p[2].size() <= 32 && std::all_of(p[2].begin(), p[2].end(), [](char c) { return std::isalnum(uint8_t(c)) || c == '_' || c == '-'; });
        return is_title && is_one_of(emulator, {"rpcs3", "shadps4"}) ? start + p[2] : "";
    }
    const std::string& console = p[0];
    const std::string start = console + "/";
    if (has_one_file(console)) {
        const bool is_save = is_one_of(end, {".srm", ".rtc", ".sav", ".mcd", ".mcr", ".brm", ".dsv", ".eep", ".fla", ".sra", ".mpk"}) || (console == "dreamcast" && end == ".bin");
        return n == 2 && is_save ? start + last.stem().string() : "";
    }
    for (size_t i = 1; i + 1 < n; ++i) {
        const std::string part = lower(p[i]);
        // Only `data`. The updates and DLC installed are beside it.
        if (is_one_of(console, {"3ds", "wii"}) && part == "title" && i + 4 < n && is_hex(p[i + 1], 8) && is_hex(p[i + 2], 8) && lower(p[i + 3]) == "data") return lower(p[i - 1]) == "nand" ? "" : start + "title-" + lower(p[i + 1] + p[i + 2]);
        if (console == "3ds" && part == "extdata" && i + 3 < n && lower(p[2]) == "sdmc" && is_hex(p[i + 1], 8) && is_hex(p[i + 2], 8)) return start + "extdata-" + lower(p[i + 2]);
        if (console == "psp" && part == "savedata" && i + 2 < n) {
            const std::string disc = p[i + 1].substr(0, 9);
            const bool is_disc = disc.size() == 9 && std::all_of(disc.begin(), disc.begin() + 4, [](char c) { return c >= 'A' && c <= 'Z'; }) && std::all_of(disc.begin() + 4, disc.end(), [](char c) { return c >= '0' && c <= '9'; });
            return is_disc ? start + disc : "";
        }
        if (console == "gamecube" && part == "gc") return is_one_of(end, {".gci", ".raw"}) ? start + last.stem().string() : "";
    }
    return "";
}

// Each device has its own user of the Switch, so its folder is not part of the name of a file.
static fs::path portable(const fs::path& inside) {
    std::vector<std::string> p = parts_of(inside);
    if (p.size() < 6 || p[0] != "emulators" || !is_switch(p[1]) || p[3].find_first_not_of('0') == std::string::npos) return inside;
    p[3] = kUser;
    fs::path out;
    for (const std::string& one : p) out /= one;
    return out;
}

// The user of this device that has the title, or the last one who played. Empty if there is none yet.
static std::string switch_user(const std::string& emulator, const std::string& space, const std::string& title) {
    std::error_code ec;
    std::string found;
    fs::file_time_type last{};
    for (fs::directory_iterator it(saves_folder() / "emulators" / emulator / space, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string user = it->path().filename().string();
        if (!is_hex(user, 32) || user.find_first_not_of('0') == std::string::npos) continue;
        std::error_code each;
        for (const std::string& name : {title, upper(title)})
            if (fs::is_directory(it->path() / name, each)) return user;
        if (const auto at = fs::last_write_time(it->path(), each); !each && (found.empty() || at > last)) found = user, last = at;
    }
    return found;
}

std::vector<SaveSet> save_sets() {
    std::map<std::string, SaveSet> all;
    std::map<std::string, std::map<std::string, std::string>> stamps;
    const fs::path root = saves_folder();
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code each;
        if (it->is_symlink(each) || !it->is_regular_file(each)) continue;
        const fs::path inside = it->path().lexically_relative(root);
        const std::string name = save_set_of(inside);
        // A name other systems can't have would never arrive there.
        if (name.empty() || safe_zip_path(inside.generic_string()) != inside) continue;
        SaveSet& set = all[name];
        const uint64_t size = it->file_size(each);
        const auto at = it->last_write_time(each);
        set.name = name, set.files.push_back(inside), set.bytes += size;
        stamps[name][inside.generic_string()] = std::to_string(size) + " " + std::to_string(int64_t(at.time_since_epoch().count()));
        if (!each) set.time = std::max<int64_t>(set.time, std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(at).time_since_epoch()).count());
    }
    std::vector<SaveSet> out;
    for (auto& [name, set] : all) {
        Sha256 stamp;
        for (const auto& [file, is] : stamps[name]) stamp.add(file.c_str(), file.size() + 1), stamp.add(is.c_str(), is.size() + 1);
        set.stamp = hex(stamp.end()).substr(0, 32);
        if (set.bytes && set.bytes <= save_set_most(name) && set.files.size() <= kFiles) std::sort(set.files.begin(), set.files.end()), out.push_back(std::move(set));
    }
    return out;
}

std::string save_mark(const SaveSet& set) {
    Sha256 hash;
    std::vector<char> some(64 * 1024);
    // By the name they have in every device.
    std::map<std::string, fs::path> files;
    for (const fs::path& f : set.files) files[portable(f).generic_string()] = saves_folder() / f;
    for (const auto& [name, file] : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return "";
        hash.add(name.c_str(), name.size() + 1);
        uint64_t size = 0;
        while (in.read(some.data(), std::streamsize(some.size())), in.gcount() > 0) hash.add(some.data(), size_t(in.gcount())), size += uint64_t(in.gcount());
        if (in.bad()) return "";
        hash.add(&size, sizeof size);
    }
    return hex(hash.end());
}

bool pack_save(const SaveSet& set, const fs::path& zip) {
    ZipWriter out(zip);
    for (const fs::path& f : set.files)
        if (!out.add(portable(f).generic_string(), saves_folder() / f, 0, [](uint64_t) { return true; })) return false;
    return out.finish();
}

std::string file_hash(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    Sha256 hash;
    std::vector<char> some(64 * 1024);
    while (in && (in.read(some.data(), std::streamsize(some.size())), in.gcount() > 0)) hash.add(some.data(), size_t(in.gcount()));
    return in.bad() ? "" : hex(hash.end());
}

static constexpr const char* kOnly = "-only";

void trim_saves_before() {
    constexpr size_t kLast = 20;
    constexpr int64_t kMonth = 30 * 86400;
    std::vector<int64_t> made;
    std::error_code ec;
    for (fs::directory_iterator it(saves_before(), ec), end; !ec && it != end; it.increment(ec))
        if (const std::string name = it->path().filename().string(); !name.empty() && name.size() < 15 && name.find_first_not_of("0123456789") == std::string::npos) made.push_back(std::stoll(name));
    std::sort(made.rbegin(), made.rend());
    for (size_t i = kLast; i < made.size(); ++i)
        if (made[i] < std::time(nullptr) - kMonth) fs::remove_all(saves_before() / std::to_string(made[i]), ec);
}

Unpacked unpack_save(const std::string& name, const fs::path& zip, bool only_copy, int64_t time) {
    const auto entries = read_zip(zip);
    if (!entries || entries->empty()) return Unpacked::Bad;
    uint64_t bytes = 0;
    for (const ZipEntry& e : *entries) bytes += e.size;
    if (bytes > save_set_most(name) || entries->size() > kFiles) return Unpacked::Bad;
    const fs::path root = saves_folder(), coming = profile_data_dir() / "saves-coming";
    std::error_code ec;
    fs::remove_all(coming, ec), fs::create_directories(coming, ec);
    struct Left {
        fs::path folder;
        ~Left() {
            std::error_code ec;
            fs::remove_all(folder, ec);
        }
    } left{coming};

    std::vector<fs::path> files;
    {
        std::ifstream in(zip, std::ios::binary);
        for (const ZipEntry& e : *entries) {
            if (e.folder()) continue;
            fs::path inside = safe_zip_path(e.name);
            if (inside.generic_string() != e.name) return Unpacked::Bad;
            std::vector<std::string> p = parts_of(inside);
            if (p.size() >= 6 && p[0] == "emulators" && is_switch(p[1]) && p[3] == kUser) {
                const std::string user = switch_user(p[1], p[2], p[4]);
                if (user.empty()) return Unpacked::Waits;
                p[3] = user, inside.clear();
                for (const std::string& one : p) inside /= one;
            }
            if (save_set_of(inside) != name) return Unpacked::Bad;
            fs::create_directories((coming / inside).parent_path(), ec);
            std::ofstream out(coming / inside, std::ios::binary);
            if (!unzip_entry(in, e, out, [](uint64_t) { return true; }) || !out.flush()) return Unpacked::Bad;
            out.close();
            if (time > 0) fs::last_write_time(coming / inside, std::chrono::file_clock::from_sys(std::chrono::sys_seconds(std::chrono::seconds(time))), ec);
            files.push_back(inside);
        }
    }
    if (files.empty()) return Unpacked::Bad;

    // Move what is there, then put the new ones. Undone if anything fails.
    std::vector<fs::path> old;
    for (const SaveSet& set : save_sets())
        if (set.name == name) old = set.files;
    fs::path before;
    for (int64_t at = std::time(nullptr); before.empty() || fs::exists(before, ec); ++at) before = saves_before() / (std::to_string(at) + (only_copy ? kOnly : ""));
    std::vector<std::pair<fs::path, fs::path>> moved;
    auto move = [&](const fs::path& from, const fs::path& to) {
        fs::create_directories(to.parent_path(), ec);
        fs::rename(from, to, ec);
        if (ec) return log("%s: %s", from.string().c_str(), ec.message().c_str()), false;
        return moved.push_back({from, to}), true;
    };
    bool good = true;
    for (const fs::path& f : old) good = good && move(root / f, before / f);
    for (const fs::path& f : files) good = good && !fs::exists(root / f, ec) && move(coming / f, root / f);
    if (good) return Unpacked::Done;
    for (auto it = moved.rbegin(); it != moved.rend(); ++it) fs::rename(it->second, it->first, ec);
    return Unpacked::Failed;
}

}  // namespace catui
