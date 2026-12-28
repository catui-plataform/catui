#include "library/steam.hpp"

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string_view>

#include "gfx/canvas.hpp"

namespace catui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}
bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}
int64_t number(const std::string& s) { return std::strtoll(s.c_str(), nullptr, 10); }

// Valve's data format (KeyValues), both as text (.acf, .vdf) and binary (appcache). Keys ignore case.
struct Vdf {
    std::string text;  // Numbers too.
    std::vector<std::pair<std::string, Vdf>> in;
    const Vdf& operator[](std::string_view key) const {
        static const Vdf none;
        for (const auto& [k, v] : in)
            if (same(k, key)) return v;
        return none;
    }
};
constexpr int kDeepest = 32;  // The files are not ours, they could be damaged.

bool word(const std::string& s, size_t& at, std::string& out) {
    out.clear();
    if (s[at] != '"') {
        while (at < s.size() && !std::isspace(uint8_t(s[at])) && s[at] != '{' && s[at] != '}' && s[at] != '"') out += s[at++];
        return !out.empty();
    }
    for (++at; at < s.size() && s[at] != '"'; ++at) {
        if (s[at] == '\\' && at + 1 < s.size()) {
            const char c = s[++at];
            out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
        } else out += s[at];
    }
    return at++ < s.size();
}
void skip(const std::string& s, size_t& at) {
    while (at < s.size()) {
        if (std::isspace(uint8_t(s[at]))) ++at;
        else if (s.compare(at, 2, "//") == 0) while (at < s.size() && s[at] != '\n') ++at;
        else return;
    }
}
Vdf from_text(const std::string& s, size_t& at, int depth = 0) {
    Vdf out;
    for (std::string key, value; skip(s, at), at < s.size();) {
        if (s[at] == '}') return ++at, out;
        if (!word(s, at, key)) return at = s.size(), out;
        skip(s, at);
        if (at >= s.size()) return out;
        if (s[at] == '{') {
            if (depth >= kDeepest) return at = s.size(), out;
            ++at, out.in.emplace_back(key, from_text(s, at, depth + 1));
        } else if (word(s, at, value)) out.in.emplace_back(key, Vdf{value, {}});
        else return at = s.size(), out;
    }
    return out;
}
Vdf text_file(const fs::path& file) {
    const std::string s = read_text(file);
    size_t at = 0;
    return from_text(s, at);
}

struct Bytes {  // A read past the end gives zeros and clears `good`.
    std::string_view all;
    size_t at = 0;
    bool good = true;
    template <class T>
    T take() {
        T v{};
        if (at + sizeof v > all.size()) return good = false, v;
        std::memcpy(&v, all.data() + at, sizeof v), at += sizeof v;
        return v;
    }
    std::string string() {
        const size_t end = at < all.size() ? all.find('\0', at) : std::string_view::npos;
        if (end == std::string_view::npos) return good = false, "";
        std::string out(all.substr(at, end - at));
        return at = end + 1, out;
    }
};
// keys: string table of newer files, where a key is its index.
Vdf from_binary(Bytes& b, const std::vector<std::string>* keys, int depth = 0) {
    enum { Map = 0, Text = 1, Int = 2, Float = 3, Pointer = 4, Color = 6, Uint64 = 7, End = 8, Int64 = 10, EndToo = 11 };
    Vdf out;
    while (b.good) {
        const uint8_t type = b.take<uint8_t>();
        if (type == End || type == EndToo || !b.good) return out;
        std::string key;
        if (keys) {
            const uint32_t i = b.take<uint32_t>();
            if (i >= keys->size()) return b.good = false, out;
            key = (*keys)[i];
        } else key = b.string();
        Vdf v;
        switch (type) {
            case Map:
                if (depth >= kDeepest) return b.good = false, out;
                v = from_binary(b, keys, depth + 1);
                break;
            case Text: v.text = b.string(); break;
            case Int: v.text = std::to_string(b.take<int32_t>()); break;
            case Float: case Pointer: case Color: b.take<uint32_t>(); break;
            case Uint64: v.text = std::to_string(b.take<uint64_t>()); break;
            case Int64: v.text = std::to_string(b.take<int64_t>()); break;
            default: return b.good = false, out;
        }
        out.in.emplace_back(std::move(key), std::move(v));
    }
    return out;
}

// Does do_one(0) to do_one(count - 1) in four threads. Hundreds of small files are mostly waiting for
// the disk, and the start of CATui waits for them.
template <class F>
void share(size_t count, F do_one) {
    constexpr size_t kThreads = 4;
    std::vector<std::future<void>> all;
    for (size_t t = 0; t < kThreads; ++t)
        all.push_back(std::async(std::launch::async, [&, t] {
            for (size_t i = t; i < count; i += kThreads) do_one(i);
        }));
    for (std::future<void>& f : all) f.get();
}

fs::path real(const fs::path& p) {
    std::error_code ec;
    const fs::path out = fs::canonical(p, ec);
    return ec ? p : out;
}
bool is_steam(const fs::path& root) {
    std::error_code ec;
    return fs::is_directory(root / "steamapps", ec);
}

struct Manifest {
    int64_t id = 0;
    Vdf state;
    fs::path root;  // Folder of the game.
};
// The manifest of a game, if it's a valid one. The folder comes from a file, so it can't leave `common`.
bool read_manifest(const fs::path& file, Manifest& out) {
    const std::string name = file.filename().string();
    if (!name.starts_with("appmanifest_") || file.extension() != ".acf") return false;
    out.state = text_file(file)["AppState"];
    const std::string id = out.state["appid"].text, dir = out.state["installdir"].text;
    if (dir.empty() || dir == "." || dir == ".." || dir.find_first_of("/\\") != std::string::npos) return false;
    if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos || name != "appmanifest_" + id + ".acf") return false;
    out.id = number(id), out.root = file.parent_path() / "common" / dir;
    return true;
}
// Manifest of the game that contains this file.
Manifest manifest_of(const fs::path& exe) {
    for (fs::path dir = exe.parent_path(); dir.has_relative_path(); dir = dir.parent_path()) {
        if (dir.filename() != "steamapps") continue;
        std::error_code ec;
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (Manifest m; read_manifest(it->path(), m) && exe.generic_string().starts_with(m.root.generic_string() + "/")) return m;
        return {};
    }
    return {};
}

// What Steam knows about an app, installed or not.
struct App {
    struct Way {  // To open it.
        std::string name, program, args, workdir, type, system;
    };
    std::string name, type, systems, release;
    std::vector<Way> ways;
    bool cloud = false;
};
App app_from(const Vdf& all) {
    const Vdf &common = all["common"], &config = all["config"];
    App a{common["name"].text, lower(common["type"].text), lower(common["oslist"].text), lower(common["ReleaseState"].text), {}, !all["ufs"]["savefiles"].in.empty()};
    for (const auto& [_, w] : config["launch"].in)
        if (!w["executable"].text.empty() && w["config"]["betakey"].text.empty())
            a.ways.push_back({w["description"].text, w["executable"].text, w["arguments"].text, w["workingdir"].text, lower(w["type"].text), lower(w["config"]["oslist"].text)});
    return a;
}

std::string bytes_of(const fs::path& file) {
    const auto all = read_file(file);
    return all ? std::string(all->begin(), all->end()) : std::string();
}
constexpr uint32_t kMagic = 0x07564400;  // The last byte is the version, 0x27 and up.

// A piece of appcache/appinfo: a header, an index of the apps, the string table and then the apps.
void read_piece(const std::string& file, std::map<int64_t, App>& into) {
    constexpr size_t kHeader = 44, kEntry = 80, kHash = 20;
    Bytes b{file};
    if ((b.take<uint32_t>() & 0xffffff00u) != kMagic) return;
    b.at = 16;
    const uint32_t count = b.take<uint32_t>(), index = b.take<uint32_t>(), strings = b.take<uint32_t>(), text = b.take<uint32_t>();
    const size_t table = kHeader + size_t(index), data = table + text;
    if (!b.good || size_t(count) * kEntry != index || data > file.size()) return;
    std::vector<std::string> keys;
    b.at = table;
    for (uint32_t i = 0; i < strings && b.good && b.at < data; ++i) keys.push_back(b.string());
    for (uint32_t i = 0; i < count; ++i) {
        b.at = kHeader + i * kEntry, b.good = true;
        const int64_t id = b.take<uint32_t>();
        const size_t from = data + b.take<uint32_t>(), size = b.take<uint32_t>();
        if (!b.good || size < kHash || from + size > file.size()) continue;
        Bytes one{std::string_view(file).substr(from + kHash, size - kHash)};
        const Vdf all = from_binary(one, &keys);
        if (one.good) into[id] = app_from(all["appinfo"]);
    }
}
// The single file of older versions, where the apps follow each other.
void read_whole(const std::string& file, std::map<int64_t, App>& into) {
    Bytes b{file};
    const uint32_t magic = b.take<uint32_t>(), version = magic & 0xff;
    if ((magic & 0xffffff00u) != kMagic || version < 0x28 || version > 0x29) return;
    b.take<uint32_t>();
    std::vector<std::string> keys;
    if (version >= 0x29) {  // The string table is at the end.
        const int64_t table = b.take<int64_t>();
        Bytes t{file, size_t(table)};
        const uint32_t n = t.take<uint32_t>();
        for (uint32_t i = 0; i < n && t.good; ++i) keys.push_back(t.string());
    }
    constexpr size_t kAbout = 60;  // State, dates and hashes before the data.
    while (b.good) {
        const uint32_t id = b.take<uint32_t>(), size = b.take<uint32_t>();
        if (!id || !b.good || size < kAbout || b.at + size > file.size()) return;
        Bytes one{std::string_view(file).substr(b.at + kAbout, size - kAbout)};
        const Vdf all = from_binary(one, keys.empty() ? nullptr : &keys);
        if (one.good) into[id] = app_from(all["appinfo"]);
        b.at += size;
    }
}
// Apps in the licenses of the player. Each package has a header that changed between versions, so
// they are found by the first key of their data.
std::set<int64_t> read_packages(const std::string& file) {
    std::set<int64_t> out;
    static constexpr std::string_view kFirst("\2packageid\0", 11);
    const int64_t now = int64_t(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));
    for (size_t at = file.find(kFirst); at != std::string::npos; at = file.find(kFirst, at + 1)) {
        Bytes b{file, at};
        const Vdf package = from_binary(b, nullptr);
        if (!b.good) continue;
        // Free weekends.
        if (const int64_t until = number(package["extended"]["expirytime"].text); until && until < now) continue;
        for (const auto& [_, app] : package["appids"].in) out.insert(number(app.text));
    }
    return out;
}

// Finds a path of Steam inside a folder. On Linux, games made on Windows don't always respect case.
fs::path inside(const fs::path& root, std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    fs::path at = root;
    std::error_code ec;
    for (const fs::path& part : fs::path(path).relative_path()) {
        if (part == "..") return {};
        if (part.empty() || part == ".") continue;
        fs::path next = at / part;
        if (!fs::exists(next, ec))
            for (auto it = fs::directory_iterator(at, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
                if (same(it->path().filename().string(), part.string())) next = it->path();
        at = std::move(next);
    }
    return at;
}
std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::string one;
    bool quoted = false, any = false;
    for (const char c : line) {
        if (c == '"') quoted = !quoted, any = true;
        else if (!quoted && std::isspace(uint8_t(c))) {
            if (any) out.push_back(std::exchange(one, "")), any = false;
        } else one += c, any = true;
    }
    if (any) out.push_back(one);
    return out;
}

// Biggest program near the top of the folder, for when Steam's file could not be read.
fs::path guess_program(const fs::path& root) {
    static const char* const tools[] = {"unins", "crash", "redist", "setup", "install", "dotnet", "directx", "dxweb", "report", "helper", "service"};
    fs::path best;
    uintmax_t most = 0;
    std::error_code ec;
    int left = 4000;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator() && left-- > 0; it.increment(ec)) {
        if (it.depth() > 3) it.disable_recursion_pending();
        const std::string end = lower(it->path().extension().string()), name = lower(it->path().filename().string());
        std::error_code failed;
        if ((end != ".exe"
#ifndef _WIN32
             && end != ".x86_64"
#endif
             ) || !it->is_regular_file(failed) || std::any_of(std::begin(tools), std::end(tools), [&](const char* t) { return name.find(t) != std::string::npos; })) continue;
        if (const uintmax_t size = it->file_size(failed); !failed && size > most) most = size, best = it->path();
    }
    return best;
}

void find_program(SteamGame& g, const App* app, const fs::path& root) {
    std::error_code ec;
#ifdef _WIN32
    static const char* const systems[] = {"windows"};
#else
    static const char* const systems[] = {"linux", "windows"};  // Native first, otherwise Proton.
#endif
    if (app)
        for (const char* system : systems)
            for (const bool main : {true, false}) {  // Then the other ways, like a second edition.
                for (const App::Way& w : app->ways) {
                    if (w.system.empty() ? std::string_view(system) != "windows" : w.system.find(system) == std::string::npos) continue;
                    const bool plain = w.type.empty() || w.type == "default" || w.type == "none";
                    if (main ? !plain : !w.type.starts_with("option")) continue;
                    const fs::path file = inside(root, w.program);
                    if (!fs::is_regular_file(file, ec)) continue;
                    SteamWay way{w.name, file, w.workdir.empty() ? fs::path() : inside(root, w.workdir), split(w.args)};
                    if (!fs::is_directory(way.workdir, ec)) way.workdir.clear();
                    const auto named = [&](const std::string& name) { return std::any_of(g.ways.begin(), g.ways.end(), [&](const SteamWay& o) { return o.name == name; }); };
                    if (std::any_of(g.ways.begin(), g.ways.end(), [&](const SteamWay& o) { return o.program == way.program && o.args == way.args; })) continue;
                    // The choice of the player is kept by this name.
                    if (way.name.empty() || named(way.name)) way.name = file.filename().string();
                    if (named(way.name)) way.name += " " + w.args;
                    g.ways.push_back(std::move(way));
                }
                if (!main && !g.ways.empty()) return;  // All of the same system.
            }
    if (const fs::path file = guess_program(root); !file.empty()) g.ways = {{file.filename().string(), file, {}, {}}};
}

bool is_game(int64_t id, const std::string& name, const App* app) {
    if (app && !app->type.empty()) return app->type == "game" || app->type == "demo" || app->type == "beta";
    return id != 228980 && !name.starts_with("Proton ") && !name.starts_with("Steam Linux Runtime") && !name.starts_with("Steamworks ");
}
bool for_this_system([[maybe_unused]] const App& app) {
#ifdef _WIN32
    return app.systems.empty() || app.systems.find("windows") != std::string::npos;
#else
    return true;
#endif
}

// Date and size of a file, to know if it changed.
std::string stamp_of(const fs::path& file) {
    std::error_code a, b;
    const auto when = fs::last_write_time(file, a).time_since_epoch().count();
    const uintmax_t size = fs::file_size(file, b);
    return file.filename().string() + (a ? "-" : std::to_string(int64_t(when))) + ":" + (b ? "-" : std::to_string(size)) + ";";
}

// Last time each game was played, from the account that used Steam last.
void read_played(const fs::path& root, std::string& stamp, std::map<int64_t, int64_t>& out) {
    std::string account;
    const Vdf users = text_file(root / "config/loginusers.vdf");
    for (const auto& [id, user] : users["users"].in)
        if (account.empty() || user["MostRecent"].text == "1") account = std::to_string(number(id) - 76561197960265728);
    const fs::path file = root / "userdata" / account / "config/localconfig.vdf";
    if (const std::string now = account + stamp_of(file); now == stamp) return;
    else stamp = now;
    out.clear();
    if (account.empty()) return;
    const Vdf all = text_file(file);
    for (const auto& [id, app] : all["UserLocalConfigStore"]["Software"]["Valve"]["Steam"]["apps"].in)
        if (const int64_t when = number(app["LastPlayed"].text); when > 0) out[number(id)] = when;
}

// Steam makes a cover for the games that have none: the header near the top of a blurred picture.
bool made_up(const Image& cover, const Image& header) {
    constexpr int kW = 60, kH = 28, kTop = 13;  // Of 60 x 90.
    constexpr int kAlike = 20;  // Those made this way differ by less than 8, the others by 50.
    if (cover.empty() || header.empty() || cover.h * 2 != cover.w * 3) return false;
    const Image a = cover_fit(cover, kW, kW * 3 / 2), b = cover_fit(header, kW, kH);
    int64_t apart = 0;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
            for (int c = 0; c < 24; c += 8) apart += std::abs(int(a.at(x, y + kTop) >> c & 255) - int(b.at(x, y) >> c & 255));
    return apart < int64_t(kAlike) * kW * kH * 3;
}
// How much there is to see in the middle of a picture: the spread of its light.
double contrast(const Image& picture) {
    constexpr int kSide = 32;
    const Image small = cover_fit(picture, kSide, kSide);
    double sum = 0, squares = 0;
    for (const Color c : small.px) {
        const double light = 0.3 * (c & 255) + 0.59 * (c >> 8 & 255) + 0.11 * (c >> 16 & 255);
        sum += light, squares += light * light;
    }
    const double n = double(small.px.size());
    return squares / n - sum / n * (sum / n);
}

// Copies the pictures of a game that are missing or different. In place of a cover made up by Steam goes
// the picture it has with the most to see, which is then not copied twice.
void copy_pictures(const fs::path& steam, const SteamGame& g) {
    std::string head(2, '\0');
    if (std::ifstream in(g.ways.front().program, std::ios::binary); !in.read(head.data(), 2)) return;
    const fs::path to = data_dir() / "media" / (head == "MZ" ? "windows" : "linux") / g.folder;
    const std::pair<SteamPicture, const char*> all[] = {
        {SteamPicture::Cover, kSteamArt[0]}, {SteamPicture::Hero, kSteamArt[1]}, {SteamPicture::Header, kSteamArt[2]}, {SteamPicture::Logo, kSteamLogo}};
    const fs::path cover = steam_picture(steam, g.id, SteamPicture::Cover), hero = steam_picture(steam, g.id, SteamPicture::Hero), header = steam_picture(steam, g.id, SteamPicture::Header);
    fs::path instead;
    if (!cover.empty() && !header.empty()) {
        // Looked at once: later its copy says what it was.
        const fs::path kept = to / (kSteamArt[0] + cover.extension().string());
        std::error_code none, ec;
        const auto size = fs::file_size(kept, none);
        const bool old = none || fs::last_write_time(cover, ec) > fs::last_write_time(kept, ec);
        if (old) {
            const Image banner = load_image(header.string());
            if (made_up(load_image(cover.string()), banner)) instead = !hero.empty() && contrast(load_image(hero.string())) > contrast(banner) ? hero : header;
        } else if (size != fs::file_size(cover, ec)) instead = !hero.empty() && size == fs::file_size(hero, ec) ? hero : header;
    }
    for (const auto& [which, name] : all) {
        fs::path from = steam_picture(steam, g.id, which);
        const fs::path file = to / (name + from.extension().string());
        std::error_code a, b, ec;
        if (!from.empty() && from == instead) {
            fs::remove(file, ec);
            continue;
        }
        if (which == SteamPicture::Cover && !instead.empty()) from = instead;
        if (from.empty() || (fs::file_size(from, a) == fs::file_size(file, b) && !a && !b)) continue;
        fs::create_directories(to, ec);
        fs::copy_file(from, file, fs::copy_options::overwrite_existing, ec);
    }
}

}  // namespace

std::vector<fs::path> steam_roots() {
    std::vector<fs::path> places, out;
#ifdef _WIN32
    if (const fs::path p = registry_text("Software\\Valve\\Steam", "SteamPath"); !p.empty()) places.push_back(p);
#else
    for (const char* p : {".local/share/Steam", ".steam/root", ".steam/steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) places.push_back(home_dir() / p);
#endif
    std::error_code ec;
    for (const fs::path& p : places)
        if (fs::is_directory(p, ec) && std::find(out.begin(), out.end(), real(p)) == out.end()) out.push_back(real(p));
    return out;
}

std::vector<fs::path> steam_libraries(const std::vector<fs::path>& roots) {
    std::vector<fs::path> out = roots;
    for (const fs::path& root : roots) {
        const Vdf folders = text_file(root / "steamapps/libraryfolders.vdf");
        for (const auto& [_, one] : folders["libraryfolders"].in) {
            const fs::path library = one["path"].text;
            std::error_code ec;
            if (!library.empty() && fs::is_directory(library, ec) && std::find(out.begin(), out.end(), real(library)) == out.end()) out.push_back(real(library));
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> steam_environment(const fs::path& exe) {
    const Manifest m = manifest_of(exe);
    if (!m.id) return {};
    const std::string id = std::to_string(m.id);
    return {{"SteamAppId", id}, {"SteamGameId", id}, {"STEAM_COMPAT_APP_ID", id}, {"STEAM_COMPAT_INSTALL_PATH", m.root.string()}};
}
fs::path steam_compat_data(const fs::path& exe) {
    const Manifest m = manifest_of(exe);
    return m.id ? m.root.parent_path().parent_path() / "compatdata" / std::to_string(m.id) : fs::path();
}
std::string steam_title(const fs::path& exe) { return manifest_of(exe).state["name"].text; }

fs::path steam_picture(const fs::path& steam, int64_t id, SteamPicture which) {
    static const std::vector<const char*> names[] = {{"library_600x900.jpg", "library_capsule.jpg"}, {"library_hero.jpg"}, {"header.jpg", "library_header.jpg"}, {"logo.png"}};
    const fs::path cache = steam / "appcache/librarycache", own = cache / std::to_string(id);
    std::error_code ec;
    for (const char* name : names[int(which)]) {
        if (fs::is_regular_file(own / name, ec)) return own / name;
        // Pictures that changed after the release are in a folder with their hash.
        for (auto it = fs::directory_iterator(own, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (std::error_code failed; it->is_directory(failed) && fs::is_regular_file(it->path() / name, failed)) return it->path() / name;
        if (const fs::path older = cache / (std::to_string(id) + "_" + name); fs::is_regular_file(older, ec)) return older;
    }
    return {};
}

std::string steam_link(const std::string& what, int64_t id) {
    if (what == "downloads") return "steam://open/downloads";
    return "steam://" + what + "/" + std::to_string(id);
}

// The game talks to Steam: it has its library, or its protection (a section of its program).
static bool needs_steam(const fs::path& root, const fs::path& program) {
    std::string head(4096, '\0');
    std::ifstream(program, std::ios::binary).read(head.data(), std::streamsize(head.size()));
    if (head.starts_with("MZ") && head.find(".bind") != std::string::npos) return true;
    std::error_code ec;
    int left = 20'000;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator() && left-- > 0; it.increment(ec))
        if (const std::string name = lower(it->path().filename().string()); name == "steam_api.dll" || name == "steam_api64.dll" || name == "libsteam_api.so") return true;
    return false;
}

namespace {
enum class Client { Closed, Opening, In };
// Steam of the folder. log_from: size of its log of connections before we opened it, or negative.
Client client_of(const fs::path& steam, [[maybe_unused]] int64_t log_from) {
#ifdef _WIN32
    static constexpr const char* kKey = "Software\\Valve\\Steam\\ActiveProcess";
    // Windows only knows one Steam. Another folder can't be asked, so it's taken as open.
    if (const auto roots = steam_roots(); std::find(roots.begin(), roots.end(), real(steam)) == roots.end()) return Client::In;
    if (!is_running(registry_number(kKey, "pid"), "steam")) return Client::Closed;
    return registry_number(kKey, "ActiveUser") ? Client::In : Client::Opening;
#else
    if (log_from < 0) {
        // Its own steam.pid is of another namespace in the Flatpak. Files of /proc have no size, so they are read
        // by line.
        std::error_code ec;
        for (auto it = fs::directory_iterator("/proc", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::ifstream comm(it->path() / "comm");
            if (std::string name; std::getline(comm, name) && name == "steam") return Client::In;
        }
        return Client::Closed;
    }
    const std::string said = read_text(steam / "logs/connection_log.txt");
    return said.find("[Logged On", int64_t(said.size()) >= log_from ? size_t(log_from) : 0) == std::string::npos ? Client::Opening : Client::In;
#endif
}
bool open_client([[maybe_unused]] const fs::path& steam) {
#ifdef _WIN32
    const std::vector<std::string> args = {(steam / "steam.exe").string(), "-silent"};
#else
    std::vector<std::string> args = {"steam", "-silent"};
    if (steam.string().find("com.valvesoftware.Steam") != std::string::npos) args = {"flatpak", "run", "com.valvesoftware.Steam", "-silent"};
#endif
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // It stays open after us.
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) return log("steam: could not open it: %s", SDL_GetError()), false;
    return SDL_DestroyProcess(p), true;
}
}  // namespace

void start_steam(Launch& launch, const SteamStart& how, const std::atomic<bool>& abandoned, std::atomic<bool>& waiting) {
    if (!how.id || !launch.seamless()) return;
    const bool needs = needs_steam(how.root, launch.game);
#ifdef _WIN32
    const bool through = how.allowed && (needs || how.cloud) && launch.game == how.main;
#else
    const bool through = false;  // It would open outside of our session, with another Proton.
#endif
    if (!needs && !through) return;
    if (client_of(how.steam, -1) != Client::In) {
        std::error_code ec;
        const auto size = fs::file_size(how.steam / "logs/connection_log.txt", ec);
        const int64_t log_from = ec ? 0 : int64_t(size);
        // It may ask for a password or update itself. Then the game is opened anyway, and says what it needs.
        constexpr uint64_t kMost = 60'000;
        const uint64_t until = SDL_GetTicks() + kMost;
        waiting = true;
        if (client_of(how.steam, -1) == Client::Opening || open_client(how.steam))
            while (!abandoned && SDL_GetTicks() < until && client_of(how.steam, log_from) != Client::In) SDL_Delay(200);
        waiting = false;
    }
#ifdef _WIN32
    launch.within = how.root;
    if (!through) return;
    launch.args.insert(launch.args.begin(), {"-applaunch", std::to_string(how.id)});
    launch.program = how.steam / "steam.exe", launch.workdir = how.steam, launch.through = true;
#endif
}

SteamStart Steam::start_of(const fs::path& program, bool allowed) const {
    for (const SteamGame& g : games_)
        if (g.opens() && program.generic_string().starts_with(g.root.generic_string() + "/")) return {g.id, root_, g.root, g.ways.front().program, g.cloud, allowed};
    return {};
}

struct Steam::Known {
    std::string stamp, apps_stamp, played_stamp;  // Dates and sizes of the files, see `read`.
    std::map<int64_t, App> apps;
    std::set<int64_t> owned;
    std::map<int64_t, int64_t> played;
    std::map<int64_t, fs::path> covers;
};

Steam::Read Steam::read(const fs::path& chosen, bool art, Known& known) {
    Read out;
    std::error_code ec;
    if (chosen.empty()) {
        for (const fs::path& root : steam_roots())
            if (out.root.empty() && is_steam(root)) out.root = root;
    } else if (is_steam(chosen)) out.root = real(chosen);
    if (out.root.empty()) return known.stamp.clear(), out;

    const fs::path cache = out.root / "appcache";
    // Steam writes the pieces of appinfo one by one, in new files.
    const std::string apps_stamp = stamp_of(cache / "packageinfo.vdf") + stamp_of(cache / "appinfo.vdf") + stamp_of(cache / "appinfo");
    std::vector<fs::path> manifests;
    std::string stamp = apps_stamp + stamp_of(out.root / "config/loginusers.vdf");
    for (const fs::path& library : steam_libraries({out.root})) {
        std::vector<fs::path> here;
        for (auto it = fs::directory_iterator(library / "steamapps", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->path().extension() == ".acf") here.push_back(it->path());
        std::sort(here.begin(), here.end());
        stamp += library.string() + ";";
        for (const fs::path& file : here) stamp += stamp_of(file), manifests.push_back(file);
    }
    if (stamp == known.stamp) return out.same = true, out;

    if (apps_stamp != known.apps_stamp) {
        known.apps.clear(), known.covers.clear();
        std::vector<fs::path> pieces;
        for (auto it = fs::directory_iterator(cache / "appinfo", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->path().extension() == ".vdf") pieces.push_back(it->path());
        std::vector<std::map<int64_t, App>> read(pieces.size());
        share(pieces.size(), [&](size_t i) { read_piece(bytes_of(pieces[i]), read[i]); });
        for (auto& piece : read) known.apps.merge(piece);
        if (known.apps.empty()) read_whole(bytes_of(cache / "appinfo.vdf"), known.apps);
        known.owned = read_packages(bytes_of(cache / "packageinfo.vdf"));
        known.apps_stamp = apps_stamp;
        if (known.apps.empty()) log("steam: could not read what it knows about its games");
    }
    read_played(out.root, known.played_stamp, known.played);

    const auto about = [&](int64_t id) {
        const auto it = known.apps.find(id);
        return it == known.apps.end() ? nullptr : &it->second;
    };
    std::map<int64_t, SteamGame> all;
    for (const int64_t id : known.owned)
        if (const App* app = about(id); app && !app->name.empty() && is_game(id, app->name, app) && for_this_system(*app) && !app->ways.empty() &&
                                        (app->release.empty() || app->release == "released"))
            all[id].id = id, all[id].name = app->name;
    for (const fs::path& file : manifests) {
        Manifest m;
        if (!read_manifest(file, m)) continue;
        const App* app = about(m.id);
        const std::string name = m.state["name"].text;
        if (!is_game(m.id, name, app) || all[m.id].state == SteamGame::Installed) continue;
        SteamGame& g = all[m.id];
        g.id = m.id;
        if (g.name.empty()) g.name = name.empty() ? m.root.filename().string() : name;
        // StateFlags of Steam. An installed game stays playable while it's updated.
        constexpr int64_t kUninstalled = 1, kInstalled = 4;
        const int64_t flags = number(m.state["StateFlags"].text);
        if (flags & kInstalled && fs::is_directory(m.root, ec)) {
            g.state = SteamGame::Installed, g.size = number(m.state["SizeOnDisk"].text);
            g.root = m.root, g.folder = m.root.filename().string() + " [" + std::to_string(m.id) + "]";
            find_program(g, app, m.root), g.cloud = app && app->cloud;
            if (art && g.opens()) copy_pictures(out.root, g);
        } else if (flags > kUninstalled && !(flags & kInstalled)) {
            g.state = SteamGame::Coming;
            const int64_t total = number(m.state["BytesToDownload"].text), got = number(m.state["BytesDownloaded"].text);
            if (total > 0) g.size = total, g.progress = std::clamp(float(double(got) / double(total)), 0.f, 1.f);
        }
    }
    for (auto& [id, g] : all) {
        if (g.name.empty()) continue;
        if (const auto it = known.played.find(id); it != known.played.end()) g.played = it->second;
        g.cover = known.covers[id];
        out.games.push_back(std::move(g));
    }
    share(out.games.size(), [&](size_t i) {
        SteamGame& g = out.games[i];
        if (g.cover.empty()) g.cover = steam_picture(out.root, g.id, SteamPicture::Cover);
        if (g.cover.empty()) g.cover = steam_picture(out.root, g.id, SteamPicture::Header);
    });
    for (const SteamGame& g : out.games) known.covers[g.id] = g.cover;
    std::sort(out.games.begin(), out.games.end(), [](const SteamGame& a, const SteamGame& b) {
        const std::string x = lower(a.name), y = lower(b.name);
        return x != y ? x < y : a.id < b.id;
    });
    known.stamp = stamp;
    return out;
}

Steam::~Steam() {
    if (reading_.valid()) reading_.wait();
}

void Steam::set(bool on, const fs::path& folder, bool art) {
    if (reading_.valid()) reading_.wait(), reading_ = {};
    on_ = on, chosen_ = folder, art_ = art, known_ = std::make_shared<Known>();
    if (!on) return state_ = State::Off, root_.clear(), games_.clear(), void(++changes_);
    state_ = State::Reading, look_again();
}

void Steam::wait(std::chrono::milliseconds patience) {
    if (reading_.valid() && reading_.wait_for(patience) == std::future_status::ready) take(reading_.get());
}

void Steam::look_again() {
    if (!on_ || reading_.valid()) return;
    known_->stamp.clear(), start();
}

void Steam::expect() { next_ = 0, expects_ = SDL_GetTicks() + 120'000; }

void Steam::start() {
    reading_ = std::async(std::launch::async, [chosen = chosen_, art = art_, known = known_] {
        try {
            return read(chosen, art, *known);
        } catch (const std::exception& e) {  // Like a name that Windows can't convert.
            log("steam: %s", e.what());
            return Read{true, {}, {}};
        }
    });
}

bool Steam::update() {
    if (!on_) return false;
    if (reading_.valid()) {
        if (reading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        return take(reading_.get());
    }
    if (SDL_GetTicks() >= next_) start();
    return false;
}

bool Steam::take(Read got) {
    // More often only while there is something to follow.
    constexpr uint64_t kCalm = 10'000, kComing = 2'000;
    const auto& last = got.same ? games_ : got.games;
    next_ = SDL_GetTicks() + (SDL_GetTicks() < expects_ || std::any_of(last.begin(), last.end(), [](const SteamGame& g) { return g.state == SteamGame::Coming; }) ? kComing : kCalm);
    if (got.same) return false;
    const bool first = state_ == State::Reading;
    state_ = got.root.empty() ? State::Missing : State::Ready, root_ = got.root;
    if (got.games == games_ && !first) return false;
    const auto playable = [](const std::vector<SteamGame>& all) {
        std::vector<std::pair<int64_t, std::vector<SteamWay>>> out;
        for (const SteamGame& g : all)
            if (g.state == SteamGame::Installed) out.emplace_back(g.id, g.ways);
        return out;
    };
    const auto was = playable(games_), now = playable(got.games);
    if (!first)
        for (const SteamGame& g : got.games)
            if (g.opens() && std::none_of(was.begin(), was.end(), [&](const auto& w) { return w.first == g.id; })) arrived.push_back(g.name);
    games_ = std::move(got.games), ++changes_;
    return first || was != now;
}

const SteamGame* Steam::find(int64_t id) const {
    const auto it = std::find_if(games_.begin(), games_.end(), [&](const SteamGame& g) { return g.id == id; });
    return it == games_.end() ? nullptr : &*it;
}
int Steam::installed() const {
    return int(std::count_if(games_.begin(), games_.end(), [](const SteamGame& g) { return g.state == SteamGame::Installed; }));
}

}  // namespace catui
