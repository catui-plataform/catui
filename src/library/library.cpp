#include "library/library.hpp"

#include "core/files.hpp"
#include "core/json.hpp"
#include "core/profiles.hpp"
#include "core/windows_program.hpp"
#include "library/art.hpp"
#include "library/chd.hpp"
#include "library/emulators.hpp"
#include "library/media.hpp"
#include "library/program_icon.hpp"
#include "library/proton.hpp"
#include "library/saves.hpp"

#include <SDL3/SDL_endian.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "stb_image.h"

namespace catui {

static std::vector<System> with_emulators(std::vector<System> all) {
#ifdef __ANDROID__  // The emulators there are apps, and each one says its systems.
    for (System& s : all) {
        s.emulators.clear();
        for (const Emulator& e : emulators())
            if (std::any_of(e.app->systems.begin(), e.app->systems.end(), [&](const char* id) { return std::string_view(id) == s.id; })) s.emulators.push_back(e.id);
        if (std::string_view(s.id) == "switch") s.cores = {"eden"};
        if (std::string_view(s.id) == "ps2") s.cores = {"armsx2"};
    }
#endif
    return all;
}

const std::vector<System>& systems() {
    static const std::vector<System> all = with_emulators({
        {"snes", "Super Nintendo", "SNES", {".sfc", ".smc"}, {"snes9x", "snes9x2010"}, 0x8f7ad6, "snes", "Super Nintendo Entertainment System"},
        {"gba", "Game Boy Advance", "GBA", {".gba"}, {"mgba", "gpsp"}, 0x5c6bd0, "gba", "Nintendo Game Boy Advance"},
        {"gb", "Game Boy", "GB", {".gb", ".gbc"}, {"mgba"}, 0x86a11f, "gb", "Nintendo Game Boy|Nintendo Game Boy Color"},
        {"nes", "Nintendinho", "NES", {".nes"}, {"mesen", "nestopia", "fceumm"}, 0xd8433b, "nes", "Nintendo Entertainment System"},
        {"megadrive", "Mega Drive", "MD", {".md", ".gen", ".smd"}, {"genesis_plus_gx", "picodrive"}, 0x2f7fd6, "megadrive", "Sega Genesis"},
        {"n64", "Nintendo 64", "N64", {".z64", ".n64", ".v64"}, {"mupen64plus_next", "mupen64plus_next_gles3", "parallel_n64"}, 0x3f9b4b, "n64", "Nintendo 64"},
        {"nds", "Nintendo DS", "NDS", {".nds"}, {"melondsds", "melonds", "desmume"}, 0x8c8f98, "nds", "Nintendo DS"},
        {"3ds", "Nintendo 3DS", "3DS", {".3ds", ".cci", ".cxi", ".3dsx"}, {"citra", "azahar", "panda3ds"}, 0xce3b3b, "3ds", "Nintendo 3DS"},
        // The extensions of discs are shared by several consoles (disc_system).
        {"gamecube", "GameCube", "GC", {".gcm", ".dol"}, {"dolphin"}, 0x6a55c9, "gamecube", "Nintendo GameCube"},
        {"wii", "Wii", "WII", {".wbfs", ".wad"}, {"dolphin"}, 0x4fa9c9, "wii", "Nintendo Wii"},
        {"dreamcast", "Dreamcast", "DC", {".gdi", ".cdi"}, {"flycast"}, 0xe8892a, "dreamcast", "Sega Dreamcast"},
        {"ps1", "PlayStation", "PS1", {}, {"swanstation", "pcsx_rearmed", "mednafen_psx_hw"}, 0x8a8f9c, "ps1", "Sony Playstation"},
        {"psp", "PlayStation Portable", "PSP", {}, {"ppsspp"}, 0x4a4f63, "psp", "Sony PSP"},
        // These use standalone emulators (library/emulators). eboot.bin files are identified by
        // their folder (system_of).
        {"ps2", "PlayStation 2", "PS2", {}, {}, 0x3f51b5, "ps2", "Sony Playstation 2", {"pcsx2_standalone"}},
        {"ps3", "PlayStation 3", "PS3", {}, {}, 0x5d6b82, "ps3", "Sony Playstation 3", {"rpcs3_standalone"}},
        {"ps4", "PlayStation 4", "PS4", {}, {}, 0x2f6fd9, "ps4", "Sony Playstation 4", {"shadps4_standalone"}},
        {"switch", "Nintendo Switch", "SWITCH", {".nsp", ".xci"}, {}, 0xe4002b, "switch", "Nintendo Switch", {"eden_standalone"}},
        {"switch2", "Nintendo Switch 2", "SWITCH 2", {".nup"}, {}, 0xc8143c, "switch2", "Nintendo Switch 2", {"eglantine_standalone", "lichii_standalone"}},
        {"wiiu", "Wii U", "WII U", {".wua", ".wud", ".wux", ".rpx"}, {}, 0x1fa2d9, "wiiu", "Nintendo Wii U", {"cemu_standalone"}},
        // PC games are added by hand, so there are no extensions.
        {"linux", "Linux", "SEAMLESS", {}, {}, 0xe8a33d, "pc", "Windows|Linux"},
        {"windows", "Windows", "SEAMLESS", {}, {}, 0x3c8ce6, "pc", "Windows"},
    });
    return all;
}

// "Legend of Zelda, The - The Minish Cap (USA) [!]" -> "The Legend of Zelda - The Minish Cap"
std::string clean_name(std::string s) {
    std::string out;
    int depth = 0;
    for (char c : s) {
        if (c == '(' || c == '[') ++depth;
        if (!depth) out += c == '_' ? ' ' : c;
        if ((c == ')' || c == ']') && depth) --depth;
    }
    size_t digits = out.find_first_not_of("0123456789");
    // "1636 - Pokemon"
    if (digits >= 3 && digits != std::string::npos && out.compare(digits, 3, " - ") == 0) out.erase(0, digits + 3);
    size_t the = out.find(", The");
    if (the != std::string::npos) out = "The " + out.substr(0, the) + out.substr(the + 5);
    size_t from = out.find_first_not_of(' '), to = out.find_last_not_of(" .");
    if (from == std::string::npos) return s;
    out = out.substr(from, to - from + 1);
    // Remove a version at the end, like "Jamboree v1.0.0".
    if (const size_t space = out.rfind(' '); space != std::string::npos && space + 2 < out.size() && (out[space + 1] == 'v' || out[space + 1] == 'V') &&
                                              std::isdigit(uint8_t(out[space + 2])) && out.find_first_not_of("0123456789.", space + 2) == std::string::npos)
        out.erase(out.find_last_not_of(' ', space) + 1);
    return out;
}

static fs::path game_folder(fs::path at);
// Named by their folder, since the file is always called the same: PS3 and PS4 games, and those made for the PSP.
static bool is_eboot(const fs::path& file) {
    const std::string name = lower(file.filename().string());
    return name == "eboot.bin" || name == "eboot.pbp";
}
std::string Game::stem() const { return !folder.empty() ? folder : is_eboot(path) ? game_folder(path).filename().string() : path.stem().string(); }
fs::path Game::cover_path() const { return data_dir() / "covers" / system->id / (stem() + ".png"); }
fs::path Game::media_dir() const { return data_dir() / "media" / system->id / stem(); }
std::map<std::string, std::string> Game::web_addresses_in(const fs::path& media) {
    std::map<std::string, std::string> out;
    try {
        const Json lb = Json::parse(read_text(media / "launchbox.json"));
        for (const auto& [kind, kept] : lb["pictures"].obj())
            if (const std::string url = lb["urls"][kind].str_or(""); !url.empty()) out[kept.str_or("")] = url;
    } catch (const std::exception&) {
    }
    try {  // LaunchBox uses the same format, but iiDB takes priority.
        const Json iidb = Json::parse(read_text(media / "iidb.json"));
        for (const auto& [slot, kept] : iidb["media"].obj())
            if (const std::string url = kept["url"].str_or(""); !url.empty()) out[kept["file"].str_or("")] = url;
    } catch (const std::exception&) {
    }
    return out;
}

std::string Game::web_address(const fs::path& picture) const {
    if (picture.parent_path() != media_dir()) return "";
    const auto all = web_addresses();
    const auto it = all.find(picture.filename().string());
    return it == all.end() ? "" : it->second;
}
bool Game::pc() const { return system && (std::string(system->id) == "linux" || std::string(system->id) == "windows"); }

std::string Game::missing() const {
#ifdef _WIN32
    if (pc()) return "";
    if (emulated()) return std::string(tr("ainda não roda no Windows: ", "not on Windows yet: ")) + system->name;
#endif
    if (pc()) return std::string(system->id) == "windows" && proton.empty() ? tr("falta o Proton: veja em Emulação // Linux", "Proton is missing: see Emulation // Linux") : "";
    if (emulated()) {
#ifdef __ANDROID__
        if (emulator.empty()) return std::string(tr("instale o app ", "install the app ")) + catui::emulator(system->emulators.front())->name;
#endif
        if (emulator.empty()) return std::string(tr("falta o emulador de ", "no emulator for ")) + system->name + tr(": baixe na loja", ": get it in the store");
        const Emulator* e = catui::emulator(emulator_id);
        return e ? emulator_missing(*e) : "";
    }
    if (const Emulator* e = core.empty() ? nullptr : core_files(core_id)) return emulator_missing(*e);
    return core.empty() ? std::string(tr("falta o core de ", "no core for ")) + system->name : "";
}

Launch Game::launch(const std::map<std::string, std::string>& options) const {
    if (pc()) {
        const SteamWay how = ways.empty() ? SteamWay{"", path, {}, {}} : ways[way];
        const fs::path& exe = how.program;
#ifndef _WIN32
        if (std::string(system->id) == "windows") {
            std::vector<std::string> all = how.args;
            if (!all.empty())
                for (std::string& a : windowed(exe)) all.push_back(std::move(a));
            Launch l = proton_launch(exe, proton, all, steam != 0);
            if (!how.workdir.empty()) l.workdir = how.workdir;
            return l;
        }
#endif
        Launch l;
        l.game = l.program = exe, l.workdir = how.workdir.empty() ? exe.parent_path() : how.workdir, l.env = steam_environment(exe), l.args = how.args;
        if (std::string(system->id) == "windows")
            for (std::string& a : windowed(exe)) l.args.push_back(std::move(a));
        return l;
    }
    if (emulated()) {
        const Emulator* e = catui::emulator(emulator_id);
        return e ? emulator_launch(*e, emulator, path, options) : Launch{};
    }
    const std::string stem = this->stem();
    return {path, core, profile_data_dir() / "saves" / system->id / (stem + ".srm"), profile_data_dir() / "states" / system->id / (stem + ".state")};
}

std::vector<std::string> Library::runners(const Game& game) const {
    std::vector<std::string> all;
    if (game.ways.size() > 1)
        for (const SteamWay& w : game.ways) all.push_back(w.name);
    if (!game.system || game.pc()) return all;
    for (const char* id : game.system->cores)
        if (std::any_of(cores_.begin(), cores_.end(), [&](const Core& c) { return c.id == id; })) all.push_back(id);
    for (const char* id : game.system->emulators)
        if (programs_.count(id)) all.push_back(id);
    if (const std::string now = runner(game); !now.empty() && std::find(all.begin(), all.end(), now) == all.end()) all.insert(all.begin(), now);
    return all;
}

bool Library::run_with(Game& game, const std::string& id) const {
    if (game.pc()) {
        const auto w = std::find_if(game.ways.begin(), game.ways.end(), [&](const SteamWay& w) { return w.name == id; });
        if (w != game.ways.end()) game.way = size_t(w - game.ways.begin());
        return w != game.ways.end();
    }
    if (const auto p = programs_.find(id); p != programs_.end() && game.system &&
                                         std::find_if(game.system->emulators.begin(), game.system->emulators.end(), [&](const char* e) { return id == e; }) != game.system->emulators.end()) {
        game.emulator = p->second, game.emulator_id = id, game.core.clear(), game.core_id.clear();
        return true;
    }
    const auto of_system = [&](const char* c) { return id == c; };
    if (!game.system || std::none_of(game.system->cores.begin(), game.system->cores.end(), of_system)) return false;
    if (const auto c = std::find_if(cores_.begin(), cores_.end(), [&](const Core& c) { return c.id == id; }); c != cores_.end()) {
        game.core = c->path, game.core_id = c->id, game.emulator.clear(), game.emulator_id.clear();
        return true;
    }
    return false;
}

std::string Library::runner_name(const std::string& id) {
    // Also finds an app by the name of its core
    if (const Emulator* e = emulator(id); e && id == e->id) return emulator_title(*e);
    std::string name = id;
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

const char* core_suffix() {
#ifdef _WIN32
    return "_libretro.dll";
#elif defined(__APPLE__)
    return "_libretro.dylib";
#else
    return "_libretro.so";
#endif
}

static bool is_core(const fs::path& file) {
    const std::string name = lower(file.filename().string()), suffix = core_suffix();
    return name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static const System* system_named(const char* id) {
    for (const System& s : systems())
        if (std::string(s.id) == id) return &s;
    return nullptr;
}

static std::string read_at(std::ifstream& in, uint64_t at, size_t size) {
    std::string out(size, '\0');
    in.seekg(std::streamoff(at));
    in.read(out.data(), std::streamsize(size));
    out.resize(size_t(in.gcount()));
    return out;
}
static uint32_t le32(const std::string& b, size_t at) {
    return at + 4 <= b.size() ? uint32_t(uint8_t(b[at])) | uint32_t(uint8_t(b[at + 1])) << 8 | uint32_t(uint8_t(b[at + 2])) << 16 | uint32_t(uint8_t(b[at + 3])) << 24 : 0;
}

static uint32_t be32(const std::string& b, size_t at) { return SDL_Swap32(le32(b, at)); }

// A text of the PARAM.SFO inside a .pbp.
static std::string pbp_text(const fs::path& file, const std::string& key) {
    std::ifstream in(file, std::ios::binary);
    const std::string head = read_at(in, 0, 16);
    if (head.size() < 16 || head.compare(0, 4, std::string("\0PBP", 4)) != 0) return "";
    const uint32_t from = le32(head, 8), to = le32(head, 12);
    const std::string sfo = to > from && to - from < 1 << 16 ? read_at(in, from, to - from) : "";
    return sfo_text({sfo.begin(), sfo.end()}, key);
}

// Reads the ISO 9660 sectors of a disc image: plain (.iso), raw (.bin) or compressed (.cso, .chd).
class DiscReader {
public:
    explicit DiscReader(std::ifstream in) : in_(std::move(in)) {
        in_.clear();
        const std::string head = read_at(in_, 0, 24);
        if (Chd::is(head)) chd_ = std::make_unique<Chd>(in_);
        else if (head.compare(0, 4, "CISO") == 0) block_ = le32(head, 16), align_ = head.size() > 21 ? uint8_t(head[21]) : 0;
        else if (head.compare(0, 12, std::string("\0\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\0", 12)) == 0) raw_ = head.size() > 15 && head[15] == 2 ? 24 : 16;
    }
    bool iso() { return sector(16).compare(0, 6, "\1CD001") == 0; }
    std::string sector(uint32_t n) {
        if (chd_) return chd_->sector(n);
        if (raw_) return read_at(in_, uint64_t(n) * 2352 + uint64_t(raw_), 2048);
        if (!block_) return read_at(in_, uint64_t(n) * 2048, 2048);
        if (block_ != 2048) return "";
        const std::string index = read_at(in_, 24 + uint64_t(n) * 4, 8);
        const uint32_t from = le32(index, 0), to = le32(index, 4);
        const uint64_t at = uint64_t(from & 0x7fffffff) << align_, end = uint64_t(to & 0x7fffffff) << align_;
        if (index.size() < 8 || end <= at || end - at > 1 << 16) return "";
        std::string packed = read_at(in_, at, size_t(end - at));
        if (from >> 31) return packed.substr(0, 2048);
        packed.append(8, '\0');  // The decoder of stb reads a little past the end.
        std::string out(2048, '\0');
        const int size = stbi_zlib_decode_noheader_buffer(out.data(), int(out.size()), packed.data(), int(packed.size()));
        return size == 2048 ? out : "";
    }
    std::string sectors(uint32_t from, size_t size) {
        std::string out;
        for (uint32_t i = 0; out.size() < size; ++i) {
            const std::string one = sector(from + i);
            if (one.empty()) break;
            out += one;
        }
        return out.substr(0, size);
    }
    // Contents of a file or folder in the root of the disc, up to `most` bytes.
    std::string find(std::string_view wanted, size_t most) {
        const std::string pvd = sector(16);
        if (pvd.size() < 2048 || pvd.compare(0, 6, "\1CD001") != 0) return "";
        const std::string root = sectors(le32(pvd, 158), std::min<size_t>(le32(pvd, 166), 64 * 1024));
        for (size_t at = 0; at < root.size() && uint8_t(root[at]) > 33;) {
            const size_t length = uint8_t(root[at]), name = uint8_t(root[at + 32]);
            if (at + 33 + name <= root.size() && root.compare(at + 33, std::min(name, wanted.size()), wanted) == 0)
                return sectors(le32(root, at + 2), std::min<size_t>(le32(root, at + 10), most));
            at += length;
        }
        return "";
    }

private:
    std::ifstream in_;
    std::unique_ptr<Chd> chd_;
    uint32_t block_ = 0;
    int align_ = 0, raw_ = 0;  // raw_: where the data of a raw sector starts.
};

// Reads the boot path from SYSTEM.CNF on a PlayStation disc, or returns an empty string.
static std::string disc_boot(const fs::path& file) { return DiscReader(std::ifstream(file, std::ios::binary)).find("SYSTEM.CNF", 4096); }

// Console of a disc image, from its contents. Returns nullptr if it's not known.
static const System* disc_system(const fs::path& file, const std::string& extension) {
    std::ifstream in(file, std::ios::binary);
    if (extension == ".pbp") {  // PSP programs, and PS1 games made for the PSP (category ME).
        const std::string head = read_at(in, 0, 16);
        if (head.compare(0, 4, std::string("\0PBP", 4)) != 0) return nullptr;
        return system_named(pbp_text(file, "CATEGORY") == "ME" ? "ps1" : "psp");
    }
    if (extension == ".rvz") {
        const uint32_t kind = be32(read_at(in, 0x48, 4), 0);
        return kind == 1 ? system_named("gamecube") : kind == 2 ? system_named("wii") : nullptr;
    }
    if (extension == ".chd") {  // The contents are compressed, but the metadata has the kind of disc.
        const std::string head = read_at(in, 0, 64);
        if (head.size() < 64 || head.compare(0, 8, "MComprHD") != 0) return nullptr;
        std::string tag;  // Older versions keep it elsewhere.
        if (be32(head, 12) == 5) tag = read_at(in, uint64_t(be32(head, 48)) << 32 | be32(head, 52), 4);
        if (tag == "CHGD" || tag == "CHGT") return system_named("dreamcast");
        // DVDs are sometimes stored as CDs too. A few PS2 games are real CDs, and PSP games look like
        // DVDs, so trust their folder.
        constexpr uint64_t kLargestCd = 900ull << 20;
        const bool cd = (tag == "CHT2" || tag == "CHTR") && (uint64_t(be32(head, 32)) << 32 | be32(head, 36)) < kLargestCd;
        const std::string folder = lower(file.parent_path().filename().string());
        return system_named(folder == "psp" ? "psp" : cd && folder != "ps2" ? "ps1" : "ps2");
    }
    if (extension == ".cue") {
        std::ifstream text(file);
        std::error_code ec;
        for (std::string line; std::getline(text, line);) try {
                const size_t open = line.find('"'), close = line.rfind('"');
                if (lower(line).find("file") != std::string::npos && close != open)
                    if (const fs::path bin = file.parent_path() / line.substr(open + 1, close - open - 1); fs::is_regular_file(bin, ec)) return disc_system(bin, "");
            } catch (const std::exception&) {  // Windows throws if it's not UTF-8
            }
        const fs::path bin = fs::path(file).replace_extension(".bin");
        return fs::is_regular_file(bin, ec) ? disc_system(bin, "") : nullptr;
    }
    if (const std::string head = read_at(in, 0, 32); be32(head, 0x1c) == 0xc2339f3d) return system_named("gamecube");
    else if (be32(head, 0x18) == 0x5d1c9ea3) return system_named("wii");
    DiscReader disc(std::move(in));
    if (!disc.iso()) return nullptr;
    // Its .cue file is listed instead.
    std::error_code ec;
    if (extension == ".bin" && fs::exists(fs::path(file).replace_extension(".cue"), ec)) return nullptr;
    if (const std::string boot = disc.find("SYSTEM.CNF", 4096); !boot.empty()) return system_named(boot.find("BOOT2") != std::string::npos ? "ps2" : "ps1");
    return disc.find("PSP_GAME", 1).empty() ? nullptr : system_named("psp");
}

// Title ID of a Switch package, from its ticket (<rights id>.tik) or from the content list on
// Switch 2 (.nup). Falls back to the file name ([0100...]). Base games end in 000, updates in 800
// and DLC in anything else.
static std::string switch_title(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string head = read_at(in, 0, 16);
    if (head.size() == 16 && head.compare(0, 4, "PFS0") == 0) {
        const uint32_t count = le32(head, 4), names = le32(head, 8);
        if (count < 4096 && names < 1 << 20) {
            const std::string table = read_at(in, 16 + uint64_t(count) * 24, names);
            for (size_t at = 0; at < table.size();) {
                const size_t end = table.find('\0', at);
                const std::string name = lower(table.substr(at, end == std::string::npos ? std::string::npos : end - at));
                if (name.size() == 36 && name.compare(32, 4, ".tik") == 0) return name.substr(0, 16);
                if (end == std::string::npos) break;
                at = end + 1;
            }
        }
    }
    if (head.size() == 16 && head.compare(0, 4, std::string("NUP\1")) == 0) {
        // The offset of the list is at 8. It has the number of packages, followed by 0x40 byte
        // entries from 0x30 that start with the title ID (little endian).
        const std::string list = read_at(in, le32(head, 8), 0x30 + 64 * 0x40);
        const size_t count = list.size() >= 0x30 && list.compare(0, 3, "TOC") == 0 ? le32(list, 4) : 0;
        for (size_t i = 0, at = 0x30; i < count && at + 8 <= list.size(); ++i, at += 0x40) {
            char title[17];
            std::snprintf(title, sizeof title, "%08x%08x", le32(list, at + 4), le32(list, at));
            if (std::string_view(title + 13) == "000") return title;
        }
    }
    const std::string name = lower(file.filename().string());
    for (size_t at = name.find('['); at != std::string::npos; at = name.find('[', at + 1))
        if (at + 17 < name.size() && name[at + 17] == ']' && (name.compare(at + 1, 2, "01") == 0 || name.compare(at + 1, 2, "04") == 0)) return name.substr(at + 1, 16);
    return "";
}

// Folder with the name of a game stored as loose files, above the ones that are always the same.
static fs::path game_folder(fs::path at) {
    static const char* const inner[] = {"uroot", "installed", "usrdir", "ps3_game", "app0"};
    for (at = at.parent_path(); at.has_filename(); at = at.parent_path()) {
        const std::string name = lower(at.filename().string());
        const bool plain = std::any_of(std::begin(inner), std::end(inner), [&](const char* n) { return name == n; }) ||
                           (name.size() > 5 && name.compare(name.size() - 5, 5, "-base") == 0);
        if (!plain) return at;
    }
    return at;
}

std::string console_number(const Game& game) {
    const std::string console = game.system ? game.system->id : "";
    if (console == "switch" || console == "switch2") return switch_title(game.path);
    if (console == "ps2") {  // BOOT2 = cdrom0:\\SLUS_203.12;1
        const std::string boot = disc_boot(game.path);
        const size_t at = boot.find(':');
        std::string id;
        for (size_t i = at; at != std::string::npos && i < boot.size() && boot[i] != ';' && boot[i] != '\n'; ++i)
            if (std::isalnum(uint8_t(boot[i]))) id += boot[i];
        return id.size() == 9 ? id.substr(0, 4) + "-" + id.substr(4) : "";
    }
    if (console == "psp") {  // ULUS-10041|...
        std::string id = lower(game.path.extension().string()) == ".pbp" ? pbp_text(game.path, "DISC_ID") : DiscReader(std::ifstream(game.path, std::ios::binary)).find("UMD_DATA.BIN", 32);
        id = id.substr(0, id.find('|')), std::erase(id, '-');
        return id.size() == 9 ? id : "";
    }
    if (console == "3ds") {  // The title ID, backwards: of the cartridge (NCSD) or of the program (NCCH).
        std::ifstream in(game.path, std::ios::binary);
        const std::string head = read_at(in, 0x100, 0x20), kind = head.substr(0, 4);
        const size_t at = kind == "NCSD" ? 8 : kind == "NCCH" ? 0x18 : 0;
        char title[17];
        std::snprintf(title, sizeof title, "%08x%08x", le32(head, at + 4), le32(head, at));
        return at && head.size() == 0x20 ? title : "";
    }
    if (console == "gamecube" || console == "wii") {  // Four letters, as numbers in the folders of the Wii.
        std::ifstream in(game.path, std::ios::binary);
        const std::string head = read_at(in, 0, 0x208), kind = head.substr(0, 4);
        const std::string id = head.size() < 0x208 ? "" : head.substr(kind == "WBFS" ? 0x200 : kind == "RVZ\1" || kind == "WIA\1" ? 0x58 : 0, 4);
        if (id.empty() || !std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(uint8_t(c)); })) return "";
        if (console == "gamecube") return id;
        char letters[9];
        std::snprintf(letters, sizeof letters, "%08x", be32(id, 0));
        return letters;
    }
    if (console == "ps3" || console == "ps4") {
        const fs::path folder = game.path.parent_path();
        const std::string id = sfo_text(read_file(console == "ps3" ? folder.parent_path() / "PARAM.SFO" : folder / "sce_sys" / "param.sfo").value_or(std::vector<uint8_t>()), "TITLE_ID");
        return id.substr(0, 9);
    }
    if (console == "wiiu") {
        const std::string about = read_text(game.path.parent_path().parent_path() / "meta" / "meta.xml");
        const size_t at = about.find("<title_id"), from = at == std::string::npos ? at : about.find('>', at);
        return from == std::string::npos || from + 17 > about.size() ? "" : about.substr(from + 9, 8);
    }
    return "";
}

const std::vector<const char*>& disc_extensions() {
    static const std::vector<const char*> all{".iso", ".bin", ".cue", ".chd", ".cso", ".pbp", ".rvz"};
    return all;
}
static bool is_disc(const std::string& extension) {
    return std::any_of(disc_extensions().begin(), disc_extensions().end(), [&](const char* e) { return extension == e; });
}

const System* system_of(const fs::path& file) {
    const std::string extension = lower(file.extension().string()), name = lower(file.filename().string());
    if (name == "eboot.bin") {  // Loose files: PS3_GAME/USRDIR on PS3, next to sce_sys on PS4.
        const fs::path folder = file.parent_path();
        std::error_code ec;
        if (lower(folder.filename().string()) == "usrdir" && lower(folder.parent_path().filename().string()) == "ps3_game") return system_named("ps3");
        if (lower(folder.filename().string()).find("update") != std::string::npos) return nullptr;
        return fs::is_directory(folder / "sce_sys", ec) ? system_named("ps4") : nullptr;
    }
    if (is_disc(extension)) return disc_system(file, extension);
    if (extension == ".md") {  // could be Markdown, which has no null bytes
        std::ifstream in(file, std::ios::binary);
        if (read_at(in, 0, 512).find('\0') == std::string::npos) return nullptr;
    }
    for (const System& s : systems())
        if (std::any_of(s.extensions.begin(), s.extensions.end(), [&](const char* e) { return extension == e; })) {
            if (std::string(s.id) == "switch") {
                const std::string title = switch_title(file);
                if (title.size() == 16 && title.compare(13, 3, "000") != 0) return nullptr;
            }
            return &s;
        }
    return nullptr;
}

Imported import_file(const fs::path& file, const fs::path& cores, const fs::path& games) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return {Imported::Failed, file.filename().string()};
    const bool core = is_core(file);
    if (!core && !system_of(file)) return {Imported::Unknown, file.filename().string()};
    const fs::path to = (core ? cores : games) / file.filename();
    std::string name = core ? file.filename().string().substr(0, file.filename().string().size() - std::string(core_suffix()).size())
                            : clean_name(file.stem().string());
    if (!fs::equivalent(file, to, ec)) {
        fs::create_directories(to.parent_path(), ec);
        fs::copy_file(file, to, fs::copy_options::overwrite_existing, ec);
        if (ec) return log("import %s: %s", file.string().c_str(), ec.message().c_str()), Imported{Imported::Failed, name};
    }
    return {core ? Imported::Core : Imported::Game, name, to};
}

// First bytes of a file, to detect the type of program.
static std::string head_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string head(64, '\0');
    in.read(head.data(), 64);
    head.resize(size_t(in.gcount()));
    return head;
}

bool is_pc_program(const fs::path& file) {
    const std::string h = head_of(file);
    if (h.size() < 64) return false;
    if (is_windows_program(file)) return true;
#ifdef _WIN32
    return false;
#else
    // 64 bit little endian ELF for this architecture. PIE executables have the same type as
    // libraries, so check that it's not only a library.
    const auto* b = reinterpret_cast<const uint8_t*>(h.data());
    if (!(b[0] == 0x7f && b[1] == 'E' && b[2] == 'L' && b[3] == 'F' && b[4] == 2 && b[5] == 1)) return false;
    const int kind = b[16] | b[17] << 8, machine = b[18] | b[19] << 8;
#if defined(__aarch64__)
    constexpr int kMachine = 183;
#else
    constexpr int kMachine = 62;
#endif
    std::error_code ec;
    const auto perms = fs::status(file, ec).permissions();
    return machine == kMachine && (kind == 2 || kind == 3) && (perms & fs::perms::owner_exec) != fs::perms::none && file.extension() != ".so";
#endif
}

// Name of a PC game: from Steam, or its folder, since executables can have any name.
static std::string pc_name(const fs::path& exe) {
    if (std::string name = steam_title(exe); !name.empty()) return name;
    static const char* plain[] = {"bin", "build", "bin64", "binaries", "win64", "x64", "x86_64", "linux", "linux64", "game", "release"};
    for (fs::path dir = exe.parent_path(); dir.has_relative_path(); dir = dir.parent_path()) {
        const std::string name = lower(dir.filename().string());
        if (std::none_of(std::begin(plain), std::end(plain), [&](const char* p) { return name == p; }) && name != lower(exe.stem().string()))
            return clean_name(dir.filename().string());
    }
    return clean_name(exe.stem().string());
}

Library::~Library() { core_stop_ = true, stop_walk(), pause(); }

static Json json_of(const fs::path& file) {  // Returns null if it's missing or invalid.
    try {
        return Json::parse(read_text(file));
    } catch (const std::exception&) {
        return {};
    }
}

// Results from older versions of catui_media are requested again, except those found since version
// `found`.
static bool looked_for(const Json& j, int version, int found) {
    const int was = int(j["version"].as_int());
    const std::string status = j["status"].str_or("");
    return was >= version || (was >= found && status != "not_found" && status != "needs_choice");
}

// Loads what the services know about a game: iiDB match, name and whether it still has to be
// searched. LaunchBox is searched again if the name changed.
static void know(Game& g) {
    const Json iidb = json_of(g.media_dir() / "iidb.json"), launchbox = json_of(g.media_dir() / "launchbox.json");
    g.iidb = iidb["parent"]["id"].as_int(), g.iidb_name = iidb["parent"]["name"].str_or("");
    g.chosen = iidb["by"].str_or("") == kByPlayer && !g.iidb_name.empty();
    g.name = g.chosen ? g.iidb_name : g.named;
    g.media = looked_for(iidb, kMediaVersion, kMediaFound);
    g.launchbox = looked_for(launchbox, kLaunchBoxVersion, kLaunchBoxFound) && launchbox["asked"].str_or(g.named) == g.name;
}

// Uses the first image from a service. Imported ones are only used if chosen. Returns true if it changed.
static bool wear_art(Game& g, bool steam) {
    std::vector<fs::path> art = art_of(g);
    if (!steam) std::erase_if(art, [](const fs::path& p) { return p.filename().string().starts_with("steam_"); });
    const fs::path first = art.empty() || art.front().parent_path() != g.media_dir() ? fs::path() : art.front(), banner = banner_of(art);
    const bool changed = first != g.art || banner != g.banner;
    return g.art = first, g.banner = banner, changed;
}

// Implements `catui core-options <core> <pt|en>`. Prints the options as JSON.
int print_core_options(const fs::path& core, bool portuguese) {
    set_portuguese(portuguese);
    const GameOptions options = declared_options(core);
    Json out = Json::object(), groups = Json::array(), all = Json::array();
    for (const auto& [key, name] : options.groups) {
        Json g = Json::array();
        g.push(key), g.push(name), groups.push(g);
    }
    for (const GameOption& o : options.all) {
        Json one = Json::object(), values = Json::array();
        one["key"] = o.key, one["group"] = o.group, one["label"] = o.label, one["info"] = o.info, one["fallback"] = o.fallback;
        for (const auto& [value, name] : o.values) {
            Json v = Json::array();
            v.push(value), v.push(name), values.push(v);
        }
        one["values"] = values, all.push(one);
    }
    out["groups"] = groups, out["all"] = all;
    std::fputs(out.dump().c_str(), stdout);
    return 0;
}

static std::optional<GameOptions> ask_core(const std::string& path, bool pt, const std::atomic<bool>& stop) {
    constexpr uint64_t kLongest = 20000;
    const std::string self = self_path().string();
    const char* args[] = {self.c_str(), "core-options", path.c_str(), pt ? "pt" : "en", nullptr};
    SDL_Process* process = SDL_CreateProcess(args, true);
    if (!process) return log("core-options %s: no process", path.c_str()), std::nullopt;
    SDL_IOStream* from = SDL_GetProcessOutput(process);
    std::string text;
    const uint64_t start = SDL_GetTicks();
    bool ended = false;
    while (!ended && !stop && SDL_GetTicks() - start < kLongest) {
        char part[4096];
        const size_t n = SDL_ReadIO(from, part, sizeof part);
        text.append(part, n);
        if (n == 0 && !(ended = SDL_GetIOStatus(from) != SDL_IO_STATUS_NOT_READY)) SDL_Delay(2);
    }
    if (!ended) SDL_KillProcess(process, true);
    int code = -1;
    SDL_WaitProcess(process, true, &code);
    SDL_DestroyProcess(process);
    if (stop) return std::nullopt;
    if (!ended || code != 0) return log("core-options %s: no answer (code %d)", path.c_str(), code), std::nullopt;
    try {
        GameOptions out;
        const Json j = Json::parse(text);
        for (const Json& g : j["groups"].arr()) out.groups.push_back({g.arr().at(0).str_or(""), g.arr().at(1).str_or("")});
        for (const Json& o : j["all"].arr()) {
            GameOption one{o["key"].str_or(""), o["group"].str_or(""), o["label"].str_or(""), o["info"].str_or("")};
            for (const Json& v : o["values"].arr()) one.values.push_back({v.arr().at(0).str_or(""), v.arr().at(1).str_or("")});
            one.fallback = one.value = o["fallback"].str_or("");
            if (!one.key.empty() && !one.values.empty()) out.all.push_back(std::move(one));
        }
        return out;
    } catch (const std::exception& e) {
        return log("core-options %s: %s", path.c_str(), e.what()), std::nullopt;
    }
}

const GameOptions& Library::core_options(const Core& core) {
    static const GameOptions none;
    const auto known = core_options_.find(core.path);
    if (known != core_options_.end() && known->second.scan == scans_) return known->second.options;
    const GameOptions& meanwhile = known != core_options_.end() ? known->second.options : none;
    auto asked = core_asked_.find(core.path);
    if (asked == core_asked_.end()) {
        // don't retry a crashing core every frame
        if (const auto failed = core_failed_.find(core.path); failed != core_failed_.end() && SDL_GetTicks() - failed->second < 10000) return meanwhile;
        asked = core_asked_.emplace(core.path, Asked{scans_, std::async(apart_ ? std::launch::async : std::launch::deferred,
                                                                       [this, path = core.path.string(), pt = portuguese()] { return ask_core(path, pt, core_stop_); })}).first;
    }
    if (apart_ && asked->second.answer.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return meanwhile;
    const unsigned scan = asked->second.scan;
    std::optional<GameOptions> got = asked->second.answer.get();
    core_asked_.erase(asked);
    if (!got) return core_failed_[core.path] = SDL_GetTicks(), meanwhile;
    core_failed_.erase(core.path);
    Known& now = core_options_[core.path];
    now = {scan, std::move(*got)};
    return now.options;
}

void Library::forget_options(const std::string& id) {
    for (const Core& core : cores_)
        if (core.id == id) core_options_.erase(core.path);
}

// Most files in a large folder have an extension no console uses. Same as lower(extension()), without
// allocating for each one.
static bool may_be_game(std::basic_string_view<fs::path::value_type> name) {
    static const std::unordered_set<std::string> known = [] {
        std::unordered_set<std::string> all(disc_extensions().begin(), disc_extensions().end());
        for (const System& s : systems()) all.insert(s.extensions.begin(), s.extensions.end());
        return all;
    }();
    std::string extension;
    for (size_t i = name.size(); i-- > 0 && extension.size() < 8;) {
        const auto c = name[i];
        if (unsigned(c) > 127) return false;
        extension.insert(extension.begin(), char(std::tolower(int(c))));
        if (c == '.') return known.count(extension) != 0;
    }
    return false;
}

// The .bin files that aren't discs, so they're only opened once. Some games are folders with
// thousands of them. Each one is a hash of its path, size and date.
class NotDiscs {
public:
    NotDiscs() {
        const auto data = read_file(file());
        if (!data || data->size() < sizeof kVersion || std::memcmp(data->data(), &kVersion, sizeof kVersion) != 0) return;
        for (size_t at = sizeof kVersion; at + sizeof(uint64_t) <= data->size(); at += sizeof(uint64_t)) {
            uint64_t mark;
            std::memcpy(&mark, data->data() + at, sizeof mark), known_.insert(mark);
        }
    }
    static uint64_t mark(const fs::directory_entry& f) {
        std::error_code ec;
        const uint64_t about[] = {uint64_t(f.file_size(ec)), uint64_t(f.last_write_time(ec).time_since_epoch().count())};
        if (ec) return 0;
        uint64_t h = 0xcbf29ce484222325;
        auto add = [&](const void* data, size_t size) {
            for (size_t i = 0; i < size; ++i) h = (h ^ static_cast<const uint8_t*>(data)[i]) * 0x100000001b3;
        };
        const auto& path = f.path().native();
        add(path.data(), path.size() * sizeof path[0]), add(about, sizeof about);
        return h;
    }
    bool has(uint64_t mark) { return mark && known_.count(mark) && (found_.push_back(mark), true); }
    // Only after reading it, a file that can't be opened now may be a disc later. One with a .cue
    // file was skipped because of it.
    void add(uint64_t mark, const fs::path& file) {
        std::error_code ec;
        std::ifstream in(file, std::ios::binary);
        if (mark && read_at(in, 16 * 2352, 1).size() == 1 && !fs::exists(fs::path(file).replace_extension(".cue"), ec)) found_.push_back(mark);
    }
    void save() {  // Only the ones that still exist.
        std::sort(found_.begin(), found_.end()), found_.erase(std::unique(found_.begin(), found_.end()), found_.end());
        if (found_.size() == known_.size() && std::all_of(found_.begin(), found_.end(), [&](uint64_t m) { return known_.count(m) != 0; })) return;
        std::vector<uint64_t> all{kVersion};
        all.insert(all.end(), found_.begin(), found_.end());
        write_file(file(), all.data(), all.size() * sizeof(uint64_t));
    }

private:
    static constexpr uint64_t kVersion = 1;  // Change it when disc_system learns another kind of .bin.
    static fs::path file() { return data_dir() / "not-discs"; }
    std::unordered_set<uint64_t> known_;
    std::vector<uint64_t> found_;
};

// PC games have thousands of small .bin files
static bool too_small(const fs::directory_entry& file) {
    std::error_code ec;
    return lower(file.path().extension().string()) == ".bin" && file.file_size(ec) < 17 * 2048 && !ec && lower(file.path().filename().string()) != "eboot.bin";
}

std::vector<Library::Found> Library::walk(const fs::path& folder, NotDiscs& not_discs, const std::atomic<bool>& stop, const std::atomic<bool>& rest) {
    std::vector<Found> out;
    std::error_code ec;
    int unreadable = 0;
    // not a recursive_directory_iterator, a broken link would end it
    std::vector<fs::path> left{folder};
#ifdef _WIN32
    std::set<fs::path> seen;
#endif
    while (!left.empty() && !stop) {
        const fs::path dir = std::move(left.back());
        left.pop_back();
#ifdef _WIN32  // Junctions may point to a parent. Links aren't followed on other systems.
        const fs::path real = fs::canonical(dir, ec);
        if (!seen.insert(ec ? dir : real).second) continue;
#endif
        list_folder(dir, [&](const fs::path::value_type* name, Inside what) {
            while (rest && !stop) SDL_Delay(50);
            if (stop) return;
            // string() throws for some names on Windows
            try {
                if (what == Inside::Folder) {
                    if (!is_trash(fs::path(name).string())) left.push_back(dir / name);
                    return;
                }
                if (what == Inside::Other || !may_be_game(name)) return;
                const fs::directory_entry file(dir / name, ec);
                if ((what == Inside::Link && !file.is_regular_file(ec)) || too_small(file)) return;
                const bool bin = lower(file.path().extension().string()) == ".bin" && lower(file.path().filename().string()) != "eboot.bin";
                const uint64_t mark = bin ? NotDiscs::mark(file) : 0;
                if (not_discs.has(mark)) return;
                if (const System* s = system_of(file.path()); s && !file.path().string().empty()) out.push_back({file.path(), s});
                else if (bin) not_discs.add(mark, file.path());
            } catch (const std::exception&) {
                ++unreadable;
            }
        });
    }
    if (unreadable) log("%s: skipped %d files with invalid names", folder.string().c_str(), unreadable);
    return out;
}

void Library::stop_walk() {
    if (!walk_.valid()) return;
    walk_stop_ = true;
    walk_.wait();
    walk_ = {}, walk_stop_ = false;
}

void Library::scan(const std::vector<fs::path>& folders, const std::vector<Core>& installed, const std::vector<fs::path>& pc_games, const fs::path& proton,
                   const std::map<std::string, std::string>& chosen) {
    stop_walk();
    wanted_ = {folders, installed, pc_games, proton, chosen};
    std::vector<fs::path> places = folders;
    for (const Core& c : installed)
        if (!c.games.empty()) places.push_back(c.games);
    walk_rest_ = false;
    walk_ = std::async(std::launch::async, [this, places] {
        Folders out;
        NotDiscs not_discs;
        for (const fs::path& folder : places)
            if (!out.count(folder)) out[folder] = walk(folder, not_discs, walk_stop_, walk_rest_);
        if (!walk_stop_) not_discs.save();
        return out;
    });
    if (walk_.wait_for(patience) == std::future_status::ready) found_ = walk_.get();
    list_games();
}

bool Library::update() {
    walk_rest_ = false;
    if (!walk_.valid() || walk_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    found_ = walk_.get();
    list_games();
    return true;
}

static std::map<std::string, fs::path> installed_programs() {
    std::map<std::string, fs::path> out;
    for (const Emulator& e : emulators())
        if (fs::path p = emulator_program(e); !p.empty()) out[e.id] = std::move(p);
    return out;
}

bool Library::programs_changed() const { return programs_ != installed_programs(); }

void Library::relist() {
    if (!walk_.valid()) list_games();  // Otherwise update() does it.
}

void Library::list_games() {
    const auto& [folders, installed, pc_games, proton, chosen] = wanted_;
    pause();
    // Reading them again would make a frame wait.
    std::unordered_map<std::string, Image> covers;
    for (Game& g : games_)
        if (!g.cover.empty()) covers[g.cover_path().string()] = std::move(g.cover);
    auto cover_of = [&](const Game& g) {
        const std::string file = g.cover_path().string();
        std::error_code ec;
        const auto it = covers.find(file);
        return it != covers.end() && !it->second.empty() && fs::exists(file, ec) ? std::move(it->second) : load_image(file);
    };
    ++scans_, core_failed_.clear();
    games_.clear(), waiting_.clear(), cores_.clear(), places_.clear(), met_.clear(), looked_at_.clear(), ++changes_;
    next_ = media_next_ = 0, media_stop_ = MediaState::Off, launchbox_offline_ = false;
    std::error_code ec;
    for (const Core& c : installed)
        if (fs::is_regular_file(c.path, ec)) cores_.push_back({c.id, c.path, c.games, {}});
    std::sort(cores_.begin(), cores_.end(), [](const Core& a, const Core& b) { return lower(a.id) < lower(b.id); });
    // Core for each system, the first one installed from its list.
    core_of_.assign(systems().size(), -1);
    for (size_t i = 0; i < systems().size(); ++i)
        for (const char* id : systems()[i].cores) {
            const auto it = std::find_if(cores_.begin(), cores_.end(), [&](const Core& c) { return c.id == id; });
            if (it == cores_.end()) continue;
            core_of_[i] = int(it - cores_.begin()), it->systems.push_back(&systems()[i]);
            break;
        }
    // Shared folders, plus the folders assigned to a single core.
    std::vector<std::pair<fs::path, int>> places;
    for (const fs::path& f : folders) places.push_back({f, -1});
    for (size_t c = 0; c < cores_.size(); ++c)
        if (!cores_[c].games.empty()) places.push_back({cores_[c].games, int(c)});

    programs_ = installed_programs();
    std::unordered_set<std::string> seen;
    for (const auto& [folder, own] : places)
        for (const auto& [file, s] : found_[folder]) {
            const int core = core_of_[size_t(s - systems().data())];
            if (own >= 0 ? core != own : core >= 0 && !cores_[size_t(core)].games.empty()) continue;
            if (!seen.insert(file.string()).second) continue;
            Game g = made(file, *s);
            // Without a core or emulator the game stays out of the library, and nothing is
            // downloaded for it.
            if (!g.runner()) {
                waiting_.push_back(std::move(g));
                continue;
            }
            g.cover = cover_of(g), learn(g), games_.push_back(std::move(g));
        }
    const auto add_pc = [&](const fs::path& exe, const SteamGame* steam) {
        if (!fs::is_regular_file(exe, ec) || !seen.insert(exe.string()).second) return;
        const bool windows = is_windows_program(exe);
        Game g;
        g.name = g.named = steam ? steam->name : pc_name(exe), g.path = exe;
        if (steam) g.steam = steam->id, g.ways = steam->ways, g.folder = steam->folder;
        g.system = &*std::find_if(systems().begin(), systems().end(), [&](const System& s) { return std::string(s.id) == (windows ? "windows" : "linux"); });
        if (windows) g.proton = proton;
        if (const auto c = chosen.find(exe.string()); c != chosen.end()) run_with(g, c->second);
        g.cover = cover_of(g), learn(g);
        if (windows) g.icon = program_icon(exe);
        games_.push_back(std::move(g));
    };
    for (const fs::path& exe : pc_games) add_pc(exe, nullptr);
    for (const SteamGame& s : steam_) {
        // A game added by hand keeps its media and settings, even if the player chose another program.
        const std::string root = s.root.generic_string() + "/";
        if (std::none_of(pc_games.begin(), pc_games.end(), [&](const fs::path& exe) { return exe.generic_string().starts_with(root); })) add_pc(s.ways.front().program, &s);
    }
    std::sort(games_.begin(), games_.end(), [](const Game& a, const Game& b) { return lower(a.name) < lower(b.name); });
    for (size_t i = 0; i < games_.size(); ++i) places_[games_[i].path] = i;
}

Game Library::made(const fs::path& file, const System& system) const {
    Game g;
    g.name = g.named = clean_name(is_eboot(file) ? game_folder(file).filename().string() : file.stem().string());
    // The folder may only have the number of the game.
    if (is_eboot(file))
        if (const std::string title = pbp_text(file, "TITLE"); !title.empty()) g.name = g.named = title;
    g.path = file, g.system = &system;
    const size_t at = size_t(&system - systems().data());
    if (const int core = at < core_of_.size() ? core_of_[at] : -1; core >= 0) g.core = cores_[size_t(core)].path, g.core_id = cores_[size_t(core)].id;
    else
        for (const char* id : system.emulators)
            if (const auto p = programs_.find(id); g.emulator.empty() && p != programs_.end()) g.emulator = p->second, g.emulator_id = id;
    // Use the player's choice if it's still installed.
    if (const auto c = wanted_.chosen.find(file.string()); c != wanted_.chosen.end()) run_with(g, c->second);
    return g;
}

void Library::learn(Game& g) const {
    if (g.cover.empty()) g.cover = load_image(g.cover_path().string());
    know(g), note_arrivals(g), wear_art(g, steam_art_);
}

int Library::index_of(const fs::path& file) const {
    const auto it = places_.find(file);
    return it == places_.end() ? -1 : int(it->second);
}

const Game& Library::meet(const fs::path& file, const System& system) {
    if (const int i = index_of(file); i >= 0) return games_[size_t(i)];
    const auto it = met_.find(file);
    if (it != met_.end()) return it->second;
    Game g = made(file, system);
    learn(g);
    return met_.emplace(file, std::move(g)).first->second;
}

void Library::want_media(const Game& game) {
    if ((game.media && game.launchbox) || !met_.count(game.path) || std::find(looked_at_.begin(), looked_at_.end(), game.path) != looked_at_.end()) return;
    looked_at_.push_front(game.path);
    if (looked_at_.size() > 64) looked_at_.pop_back();
}

bool Job::start(const std::vector<std::string>& args, const char* variable, const std::string& value) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
// Windows includes curl, but not Python. We ship our own (platforms/windows/build.sh).
#ifdef _WIN32
    const std::string python = (self_path().parent_path() / "python" / "python.exe").string();
    if (!args.empty() && args[0] == "python3") argv[0] = python.c_str();
#endif
    SDL_Environment* env = SDL_CreateEnvironment(true);
    if (env && variable) SDL_SetEnvironmentVariable(env, variable, value.c_str(), true);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    if (env) SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
#ifdef _WIN32
    // Don't open a console window.
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    process_ = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (env) SDL_DestroyEnvironment(env);
    return process_;
}

bool Job::ended(int& code) {
    if (!process_ || !SDL_WaitProcess(process_, false, &code)) return false;
#ifdef _WIN32  // SDL always returns 0 for background processes.
    code = exit_code(SDL_GetNumberProperty(SDL_GetProcessProperties(process_), SDL_PROP_PROCESS_PID_NUMBER, 0));
#endif
    SDL_DestroyProcess(process_);
    process_ = nullptr;
    return true;
}

void Job::stop() {
    if (!process_) return;
    SDL_KillProcess(process_, true);
    int code;
    SDL_WaitProcess(process_, true, &code);
    SDL_DestroyProcess(process_);
    process_ = nullptr;
}

bool Library::make_covers() {
    if (int code = 0; covers_.busy()) {
        if (!covers_.ended(code)) return false;
        Game& g = games_[next_++];
        g.cover = load_image(g.cover_path().string());
        if (g.cover.empty()) log("no cover for %s (code %d)", g.name.c_str(), code);
        return !g.cover.empty();
    }
    // Running a Switch game in the background just for its cover takes too much memory.
    while (next_ < games_.size() && (!games_[next_].cover.empty() || games_[next_].core.empty() || core_files(games_[next_].core_id))) ++next_;
    if (next_ >= games_.size()) return false;
    const Game& g = games_[next_];
    if (!covers_.start({self_path().string(), "cover", g.core.string(), g.path.string(), g.cover_path().string()})) ++next_;
    return false;
}

void Library::set_media_key(const std::string& key) {
    if (key == media_key_) return;
    media_.stop();
    media_key_ = key, media_next_ = 0, media_stop_ = MediaState::Off;
}

void Library::set_launchbox(bool on) {
    if (on == launchbox_on_) return;
    media_.stop();
    launchbox_on_ = on, media_next_ = 0, launchbox_offline_ = false;
}

void Library::list_gallery(const Game& game) {
    std::error_code ec;
    if (media_key_.empty() || std::find(listed_.begin(), listed_.end(), game.media_dir()) != listed_.end() || !fs::exists(game.media_dir() / "iidb.json", ec)) return;
    listed_.push_back(game.media_dir());
    gets_.emplace_front(game.media_dir(), 0);
    if (gets_.size() > 1 && get_.busy()) std::swap(gets_[0], gets_[1]);
}

void Library::download(const Game& game, int64_t id) {
    if (!downloading(game, id)) gets_.emplace_back(game.media_dir(), id);
}

bool Library::downloading(const Game& game, int64_t id) const {
    return std::find(gets_.begin(), gets_.end(), std::pair(game.media_dir(), id)) != gets_.end();
}

static fs::path media_program() { return beside(kMediaProgram); }
static fs::path found_dir() { return data_dir() / "iidb"; }

void Library::read_candidates() {
    const Json found = json_of(found_dir() / kMediaFoundFile);
    if (found["query"].str_or("") != find_name_) return;
    candidates_.clear(), boxes_.clear(), finding_ = Finding::Done;
    std::error_code ec;
    for (const Json& g : found["games"].is_array() ? found["games"].arr() : Json::Array{}) {
        candidates_.push_back({g["id"].as_int(), g["name"].str_or(""), g["platform"].str_or(""), int(g["more"].as_int()), int(g["year"].as_int()), int(g["media"].as_int(-1))});
        const int64_t id = candidates_.back().id;
        if (const fs::path box = found_dir() / (std::to_string(id) + ".png"); fs::is_regular_file(box, ec)) boxes_[id] = box;
        else if (g["box"].str_or("").empty()) boxes_[id] = "";
    }
}

void Library::find(const std::string& name) {
    if (name == find_name_ && (finding_ == Finding::Looking || finding_ == Finding::Done)) return;
    find_.stop(), box_.stop(), box_wanted_ = box_asked_ = 0;
    find_name_ = name, finding_ = Finding::Looking;
    read_candidates();
}

void Library::want_box(int64_t id) {
    if (!boxes_.count(id)) box_wanted_ = id;
}

fs::path Library::box_of(int64_t id) const {
    const auto it = boxes_.find(id);
    return it == boxes_.end() ? fs::path() : it->second;
}

void Library::look_up() {
    if (int code = 0; find_.busy() && find_.ended(code)) {
        finding_ = code == int(Fetched::Refused) ? Finding::Refused : Finding::Offline;
        if (code == int(Fetched::Done)) read_candidates();
    } else if (!find_.busy() && finding_ == Finding::Looking)
        if (!find_.start({media_program().string(), kMediaFind, find_name_, found_dir().string()}, kMediaKeyVariable, media_key_)) finding_ = Finding::Offline;
    if (int code = 0; box_.busy() && box_.ended(code))
        boxes_[box_asked_] = code == int(Fetched::Done) ? found_dir() / (std::to_string(box_asked_) + ".png") : fs::path();
    if (!box_.busy() && box_wanted_ && finding_ == Finding::Done) {
        box_asked_ = std::exchange(box_wanted_, 0);
        if (!box_.start({media_program().string(), kMediaBox, found_dir().string(), std::to_string(box_asked_)})) boxes_[box_asked_] = "";
    }
}

void Library::forget_gallery(const Game& game) {
    const fs::path folder = game.media_dir();
    // Stop it, both would write to the same iidb.json.
    if (!gets_.empty() && gets_.front().first == folder) get_.stop();
    std::erase_if(gets_, [&](const auto& g) { return g.first == folder; });
    std::erase(listed_, folder);
}

void Library::choose(const Game& game, int64_t id) {
    forget_gallery(game);
    media_.stop();
    choice_ = {game.path, id};
    if (media_stop_ == MediaState::Offline) media_stop_ = MediaState::Off;
}

void Library::fetch_media() {
    look_up();
    // The player is waiting for this, so it goes first.
    if (int code = 0; get_.busy() && get_.ended(code)) {
        if (code != int(Fetched::Done)) log("iidb: %lld not %s (code %d)", static_cast<long long>(gets_.front().second), gets_.front().second ? "downloaded" : "listed", code);
        gets_.pop_front(), ++art_changes_;
    }
    // Not while another process is writing to the same iidb.json.
    if (!get_.busy() && !gets_.empty() && !(media_.busy() && gets_.front().first == asked_->media_dir())) {
        const fs::path program = media_program();
        const auto& [folder, id] = gets_.front();
        if (!(id ? get_.start({program.string(), kMediaGet, folder.string(), std::to_string(id)})
                 : get_.start({program.string(), kMediaGallery, folder.string()}, kMediaKeyVariable, media_key_)))
            gets_.pop_front(), ++art_changes_;
    }
    const bool iidb = !media_key_.empty() && media_stop_ == MediaState::Off, launchbox = launchbox_on_ && !launchbox_offline_;
    if (int code = 0; media_.busy()) {
        if (!media_.ended(code)) return;
        Game& g = *asked_;
        const char* who = asking_launchbox_ ? "launchbox" : "iidb";
        if (choosing(g) && !asking_launchbox_) {
            choice_ = {}, media_next_ = 0, ++art_changes_, ++changes_;
            if (code != int(Fetched::Done)) return log("iidb: %s is not another game now (code %d)", g.name.c_str(), code);
            return know(g), note_arrivals(g), void(wear_art(g, steam_art_));
        }
        if (code == int(Fetched::Refused)) return media_stop_ = MediaState::Refused, log("iidb: the key was refused");
        if (code == int(Fetched::Offline)) {
            if (asking_launchbox_) launchbox_offline_ = true;
            else media_stop_ = MediaState::Offline;
            return log("%s: no answer; again at the next start", who);
        }
        if (code != int(Fetched::Done)) log("%s: nothing for %s (code %d)", who, g.name.c_str(), code);
        if (asking_launchbox_) g.launchbox = true;
        else know(g), g.media = true;
        note_arrivals(g);
        if (wear_art(g, steam_art_)) ++art_changes_;
        ++changes_;
        return;
    }
    if (!choice_.first.empty()) {
        const auto it = std::find_if(games_.begin(), games_.end(), [&](const Game& g) { return g.path == choice_.first; });
        if (it == games_.end()) return void(choice_ = {});
        asked_ = &*it, asking_launchbox_ = false;
        if (!media_.start({media_program().string(), "iidb", it->system->iidb, it->path.string(), it->named, it->media_dir().string(), std::to_string(choice_.second)},
                          kMediaKeyVariable, media_key_))
            choice_ = {}, media_next_ = 0, ++art_changes_;
        return;
    }
    // iiDB goes before LaunchBox for each game, and both finish before moving on to the next.
    auto wants_iidb = [&](const Game& g) { return iidb && !g.media && *g.system->iidb; };
    auto wants_launchbox = [&](const Game& g) { return launchbox && !g.launchbox && *g.system->launchbox && !wants_iidb(g); };
    auto wants = [&](const Game& g) { return wants_iidb(g) || wants_launchbox(g); };
    while (!looked_at_.empty() && !wants(met_.at(looked_at_.front()))) looked_at_.pop_front();
    while (media_next_ < games_.size() && !wants(games_[media_next_])) ++media_next_;
    const bool looked_at = !looked_at_.empty();
    if (!looked_at && media_next_ >= games_.size()) return;
    asked_ = looked_at ? &met_.at(looked_at_.front()) : &games_[media_next_];
    const Game& g = *asked_;
    asking_launchbox_ = !wants_iidb(g);
    const std::vector<std::string> args = {media_program().string(), asking_launchbox_ ? "launchbox" : "iidb", asking_launchbox_ ? g.system->launchbox : g.system->iidb,
                                           g.path.string(), asking_launchbox_ ? g.name : g.named, g.media_dir().string()};
    if (!(asking_launchbox_ ? media_.start(args) : media_.start(args, kMediaKeyVariable, media_key_))) looked_at ? looked_at_.pop_front() : void(++media_next_);
}

const Game* Library::fetching() const { return media_.busy() ? asked_ : nullptr; }

MediaState Library::launchbox() const {
    MediaState s;
    for (const Game& g : games_)
        if (*g.system->launchbox) ++s.total, s.have += g.launchbox;
    if (!launchbox_on_) s.kind = MediaState::Off;
    else if (launchbox_offline_) s.kind = MediaState::Offline;
    else if (media_.busy() && asking_launchbox_) s.kind = MediaState::Working, s.now = asked_->name;
    else s.kind = s.have < s.total ? MediaState::Working : MediaState::Done;
    return s;
}

void Library::fake_media(double seconds) {
    fake_from_ = SDL_GetTicksNS(), fake_until_ = fake_from_ + uint64_t(seconds * 1e9);
}

MediaState Library::media() const {
    MediaState s;
    for (const Game& g : games_)
        if (*g.system->iidb) ++s.total, s.have += g.media;
    if (const uint64_t now = SDL_GetTicksNS(); now < fake_until_ && !games_.empty()) {
        const double k = double(now - fake_from_) / double(fake_until_ - fake_from_);
        s.total = std::max(s.total, int(std::min<size_t>(games_.size(), 24))), s.have = int(k * s.total);
        s.kind = MediaState::Working, s.now = games_[size_t(s.have) % games_.size()].name;
        return s;
    }
    if (media_key_.empty()) s.kind = MediaState::Off;
    else if (media_stop_ != MediaState::Off) s.kind = media_stop_;
    else if (media_.busy() && !asking_launchbox_) s.kind = MediaState::Working, s.now = asked_->name;
    else s.kind = s.have < s.total ? MediaState::Working : MediaState::Done;
    return s;
}

void Library::pause() {
    walk_rest_ = true;
    covers_.stop();
    media_.stop();
    get_.stop();  // Interrupted downloads are started again later.
    find_.stop(), box_.stop();
}

// Scores a frame by its number of colors, as long as none of them fills the screen. Title screens
// score high, logos on black score low.
static double detail(const Frame& f) {
    std::unordered_map<uint32_t, int> colors;
    int edges = 0, total = 0, dark = 0;
    for (int y = 0; y + 1 < f.height; y += 2)
        for (int x = 0; x + 1 < f.width; x += 2, ++total) {
            uint32_t c = f.pixels[y * f.stride + x];
            ++colors[c];
            edges += c != f.pixels[y * f.stride + x + 1];
            dark += std::max({c & 255, c >> 8 & 255, c >> 16 & 255}) < 48;
        }
    int most = 0;
    for (auto& [color, n] : colors) most = std::max(most, n);
    double all = std::max(1, total);
    return std::sqrt(double(std::min<size_t>(colors.size(), 120))) * std::min(edges / all, 0.4) * (1 - most / all) * (1 - 0.7 * dark / all);
}

Image copy(const Frame& f) {
    if (!f.pixels) return {};
    Image out(f.width, f.height);
    for (int y = 0; y < f.height; ++y) std::copy_n(f.pixels + y * f.stride, f.width, &out.at(0, y));
    if (f.bgra)
        for (uint32_t& c : out.px) c = (c & 0xff00ff00u) | (c >> 16 & 0xff) | (c & 0xff) << 16;
    return out;
}

bool make_cover(const Launch& launch, const fs::path& out) {
    struct Silence : AudioSink {
        void play(const int16_t*, size_t) override {}
    } silence;
    std::string error;
    Launch alone = launch;
    alone.save.clear();  // Don't touch the player's saves.
    auto session = open_libretro(alone, error);
    if (!session) {
        log("%s: %s", launch.game.string().c_str(), error.c_str());
        return false;
    }
    Image best;
    double score = 0;
    for (int i = 0; i < 60 * 40; ++i) {
        session->step({}, silence);
        if (i < 90 || i % 20) continue;
        Frame f = session->frame();
        double d = f.pixels ? detail(f) : 0;
        if (d <= score * 1.05) continue;
        score = d;
        best = copy(f);
    }
    return !best.empty() && save_png(out.string(), best);
}

}  // namespace catui
