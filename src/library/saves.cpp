#include "library/saves.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>

#include "core/profiles.hpp"
#include "library/emulators.hpp"
#include "library/save_sets.hpp"

namespace catui {
namespace {

// Save folders of an emulator, with the name used inside the profile.
std::vector<std::pair<fs::path, std::string>> places(const Emulator& e) {
    const fs::path home = emulator_home(e);
    const std::string mark = e.mark;
    if (mark == "pcsx2") return {{&e == core_files("armsx2") ? core_home(e) / "memcards" : home / "config/PCSX2/memcards", "pcsx2"}};
    if (mark == "rpcs3") return {{home / "config/rpcs3/dev_hdd0/home/00000001/savedata", "rpcs3"}};
    if (mark == "shadps4") return {{home / "data/shadPS4/home/1000/savedata", "shadps4"}};
    if (mark == "cemu") return {{home / "data/Cemu/mlc01/usr/save/00050000", "cemu"}};
    if (&e == core_files(mark)) return {{core_home(e) / "nand/user/save", mark}};
    if (std::string(e.home) != "switch") return {};
    std::vector<std::pair<fs::path, std::string>> out{{home / "data/eden/nand/user/save", "eden"}};
    if (mark != "eden") out.push_back({home / "data" / mark / "nand/user/save", mark});
    return out;
}
fs::path folder_of(const std::string& name) { return profile_data_dir() / "saves" / "emulators" / name; }

struct Weight {
    uint64_t bytes = 0;
    int64_t time = 0;
    void add(const Weight& w) { bytes += w.bytes, time = std::max(time, w.time); }
};
int64_t seconds(fs::file_time_type t) {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(t).time_since_epoch()).count();
}
Weight weigh(const fs::path& path) {
    Weight w;
    std::error_code ec;
    if (fs::is_regular_file(path, ec)) {
        w.bytes = fs::file_size(path, ec);
        if (const auto t = fs::last_write_time(path, ec); !ec) w.time = seconds(t);
        return w;
    }
    for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code each;
        if (it->is_regular_file(each)) w.add(weigh(it->path()));
    }
    return w;
}
std::vector<fs::path> inside(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    std::sort(out.begin(), out.end());
    return out;
}
std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(uint8_t(c)));
    return s;
}
std::string plain(const std::string& s) {  // Letters and digits only, used to compare names.
    std::string out;
    for (unsigned char c : s)
        if (std::isalnum(c)) out += char(std::tolower(c));
    return out;
}

// PS2 memory card image, as written by PCSX2. It has 512 byte pages, with or without 16 bytes of
// ECC each, and two pages per cluster. The superblock points to the FAT, which has two levels of
// indirection. Folders are files made of 512 byte entries, and each save is a folder in the root.
class Card {
public:
    explicit Card(const fs::path& file) : file_(file) {
        auto read = read_file(file);
        if (!read || read->size() < 512 || std::memcmp(read->data(), "Sony PS2 Memory Card Format ", 28) != 0) return;
        data_ = std::move(*read);
        page_ = u16(40), pages_ = u16(42), clusters_ = u32(48), first_ = u32(52), root_ = u32(60);
        if (page_ != 512 || pages_ != 2 || !clusters_ || clusters_ > 1 << 20) return;
        raw_ = data_.size() >= size_t(clusters_) * 2 * 528 ? 528 : 512;
        if (data_.size() < size_t(clusters_) * 2 * raw_) return;
        for (int i = 0; i < 32; ++i) tables_.push_back(u32(80 + size_t(i) * 4));
        good_ = true;
    }
    explicit operator bool() const { return good_; }

    struct Entry {
        std::string name;
        uint16_t mode = 0;
        uint32_t length = 0, cluster = 0;
        int64_t time = 0;
        uint32_t at_cluster = 0, at = 0;  // Location of the entry: data cluster and offset.
        bool folder() const { return mode & 0x20; }
    };
    std::vector<Entry> folder(uint32_t cluster, uint32_t count) const {
        std::vector<Entry> out;
        for (uint32_t i = 0; i < count && i < 4096 && cluster != kEnd; ++i) {
            const std::vector<uint8_t> c = cluster_of(first_ + cluster);
            if (c.empty()) break;
            const uint8_t* b = c.data() + (i & 1) * 512;
            Entry e;
            e.mode = uint16_t(b[0] | b[1] << 8), e.length = le(b + 4), e.cluster = le(b + 16);
            e.name.assign(reinterpret_cast<const char*>(b + 64), strnlen(reinterpret_cast<const char*>(b + 64), 32));
            e.time = clock(b + 24), e.at_cluster = cluster, e.at = (i & 1) * 512;
            if ((e.mode & 0x8000) && e.name != "." && e.name != "..") out.push_back(e);
            if (i & 1) cluster = next(cluster);
        }
        return out;
    }
    std::vector<Entry> saves() const {
        // The first entry (".") has the number of entries.
        const std::vector<uint8_t> c = cluster_of(first_ + root_);
        return c.empty() ? std::vector<Entry>() : folder(root_, le(c.data() + 4));
    }
    std::vector<uint8_t> read(const Entry& e) const {
        std::vector<uint8_t> out;
        for (uint32_t c = e.cluster; c != kEnd && out.size() < e.length; c = next(c)) {
            const std::vector<uint8_t> part = cluster_of(first_ + c);
            if (part.empty()) break;
            out.insert(out.end(), part.begin(), part.end());
        }
        out.resize(std::min<size_t>(out.size(), e.length));
        return out;
    }

    // Deletes a save by freeing its clusters and its entry, like the console does.
    bool remove(const std::string& name) {
        for (const Entry& e : saves()) {
            if (e.name != name || !e.folder()) continue;
            for (const Entry& f : folder(e.cluster, e.length)) free(f.cluster);
            free(e.cluster);
            std::vector<uint8_t> c = cluster_of(first_ + e.at_cluster);
            c[e.at + 1] &= 0x7f;
            put(first_ + e.at_cluster, c);
            return write_file(file_, data_.data(), data_.size());
        }
        return false;
    }

private:
    static constexpr uint32_t kEnd = 0x7fffffff;
    static uint32_t le(const uint8_t* b) { return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24; }
    uint16_t u16(size_t at) const { return uint16_t(data_[at] | data_[at + 1] << 8); }
    uint32_t u32(size_t at) const { return le(&data_[at]); }
    // Console time: seconds, minutes, hours, day, month, year. Always in Japan time (UTC+9).
    static int64_t clock(const uint8_t* b) {
        std::tm t{};
        t.tm_sec = b[1], t.tm_min = b[2], t.tm_hour = b[3], t.tm_mday = b[4], t.tm_mon = b[5] - 1, t.tm_year = (b[6] | b[7] << 8) - 1900;
#ifdef _WIN32
        const int64_t at = _mkgmtime(&t);
#else
        const int64_t at = timegm(&t);
#endif
        return at > 9 * 3600 ? at - 9 * 3600 : 0;
    }
    std::vector<uint8_t> cluster_of(uint32_t n) const {
        std::vector<uint8_t> out;
        if (n >= clusters_) return out;
        for (uint32_t p = n * 2; p < n * 2 + 2; ++p) out.insert(out.end(), data_.begin() + long(size_t(p) * raw_), data_.begin() + long(size_t(p) * raw_ + 512));
        return out;
    }
    void put(uint32_t n, const std::vector<uint8_t>& c) {
        for (uint32_t half = 0; half < 2; ++half) {
            uint8_t* page = &data_[(size_t(n) * 2 + half) * raw_];
            std::memcpy(page, c.data() + half * 512, 512);
            if (raw_ == 528)  // 3 bytes of ECC for every 128 bytes.
                for (int i = 0; i < 4; ++i) check(page + i * 128, page + 512 + i * 3);
        }
    }
    // Hamming code: column parity, then line parity.
    static void check(const uint8_t* data, uint8_t* ecc) {
        auto parity = [](unsigned v) { return __builtin_popcount(v) & 1; };
        uint8_t column = 0, odd = 0, even = 0;
        for (int i = 0; i < 128; ++i) {
            const unsigned b = data[i];
            static constexpr unsigned kMask[] = {0x55, 0x33, 0x0f, 0, 0xaa, 0xcc, 0xf0};
            for (int m = 0; m < 7; ++m)
                if (kMask[m]) column ^= uint8_t(parity(b & kMask[m]) << m);
            if (parity(b)) even ^= uint8_t(~i), odd ^= uint8_t(i);
        }
        ecc[0] = uint8_t(~column) & 0x77, ecc[1] = uint8_t(~even) & 0x7f, ecc[2] = uint8_t(~odd) & 0x7f;
    }
    uint32_t table(uint32_t n) const {
        const uint32_t of = n / 256 / 256;
        if (of >= tables_.size()) return kEnd;
        const std::vector<uint8_t> c = cluster_of(tables_[of]);
        return c.empty() ? kEnd : le(&c[(n / 256 % 256) * 4]);
    }
    uint32_t next(uint32_t n) const {
        const uint32_t at = table(n);
        const std::vector<uint8_t> c = at == kEnd ? std::vector<uint8_t>() : cluster_of(at);
        if (c.empty()) return kEnd;
        const uint32_t v = le(&c[(n % 256) * 4]);
        return v & 0x80000000u ? v & 0x7fffffffu : kEnd;
    }
    void free(uint32_t n) {
        for (uint32_t steps = 0; n != kEnd && steps < clusters_; ++steps) {
            const uint32_t after = next(n), at = table(n);
            if (at == kEnd) return;
            std::vector<uint8_t> c = cluster_of(at);
            c[(n % 256) * 4 + 3] &= 0x7f;
            put(at, c), n = after;
        }
    }

    fs::path file_;
    std::vector<uint8_t> data_;
    std::vector<uint32_t> tables_;
    uint32_t page_ = 0, pages_ = 0, clusters_ = 0, first_ = 0, root_ = 0;
    size_t raw_ = 512;
    bool good_ = false;
};

// Title from icon.sys. It uses full-width Shift-JIS characters, of which we only convert the Latin
// ones.
std::string ps2_title(const std::vector<uint8_t>& icon) {
    std::string out;
    if (icon.size() < 0xc0 + 68 || std::memcmp(icon.data(), "PS2D", 4) != 0) return out;
    for (size_t i = 0xc0; i + 1 < 0xc0 + 68 && icon[i]; ++i) {
        const uint8_t a = icon[i], b = icon[i + 1];
        if (a < 0x80) {
            out += char(a);
            continue;
        }
        ++i;
        if (a == 0x82 && b >= 0x4f && b <= 0x58) out += char('0' + b - 0x4f);
        else if (a == 0x82 && b >= 0x60 && b <= 0x79) out += char('A' + b - 0x60);
        else if (a == 0x82 && b >= 0x81 && b <= 0x9a) out += char('a' + b - 0x81);
        else if (a == 0x81) out += b == 0x46 ? ':' : b == 0x7c || b == 0x5d ? '-' : b == 0x66 ? '\'' : b == 0x44 ? '.' : ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (out.find("  ") != std::string::npos) out.erase(out.find("  "), 1);
    return out;
}

// A card of the PS1 that was only formatted.
bool is_empty_card(const fs::path& file) {
    std::error_code ec;
    if (fs::file_size(file, ec) != 128 * 1024 || ec) return false;
    std::ifstream in(file, std::ios::binary);
    std::array<char, 16 * 128> index{};
    if (!in.read(index.data(), std::streamsize(index.size())) || index[0] != 'M' || index[1] != 'C') return false;
    for (size_t i = 1; i < 16; ++i)
        if (uint8_t(index[i * 128]) == 0x51) return false;  // The first block of a save.
    return true;
}

// Description of the first save on a memory card of the Dreamcast, or an empty string if it has none. It has
// 256 blocks of 512 bytes: the last one says where the directory is, and a save starts with its text.
std::string vmu_title(const std::vector<uint8_t>& vmu) {
    constexpr size_t kBlock = 512, kBlocks = 256, kEntry = 32;
    constexpr uint8_t kData = 0x33;
    const auto u16 = [&](size_t at) { return size_t(vmu[at] | vmu[at + 1] << 8); };
    const size_t root = (kBlocks - 1) * kBlock, first = u16(root + 0x4a), count = u16(root + 0x4c);
    if (first >= kBlocks || count > first + 1) return "";
    for (size_t block = first; block + count > first; --block) {
        for (size_t at = block * kBlock; at < (block + 1) * kBlock; at += kEntry) {
            if (vmu[at] != kData) continue;
            const size_t header = (u16(at + 2) + u16(at + 0x1a)) * kBlock;
            std::string text;  // Japanese games use Shift-JIS here, so use the file name.
            for (size_t i = header; i < header + 16 && i < vmu.size() && vmu[i] >= ' ' && vmu[i] < 0x7f; ++i) text += char(vmu[i]);
            if (text.size() < 3) text.assign(reinterpret_cast<const char*>(&vmu[at + 4]), strnlen(reinterpret_cast<const char*>(&vmu[at + 4]), 12));
            text.erase(text.find_last_not_of(' ') + 1);
            return text.empty() ? "vmu" : text;
        }
        if (!block) break;
    }
    return "";
}

std::string between(const std::string& s, const std::string& from, const std::string& to) {
    const size_t a = s.find(from);
    if (a == std::string::npos) return "";
    const size_t start = s.find('>', a);
    const size_t end = start == std::string::npos ? start : s.find(to, start);
    return end == std::string::npos ? "" : s.substr(start + 1, end - start - 1);
}

}  // namespace

std::string sfo_text(const std::vector<uint8_t>& b, const std::string& key) {
    auto u32 = [&](size_t at) { return at + 4 <= b.size() ? uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24 : 0u; };
    if (b.size() < 20 || std::memcmp(b.data(), "\0PSF", 4) != 0) return "";
    const uint32_t keys = u32(8), values = u32(12), count = std::min(u32(16), 256u);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t e = 20 + size_t(i) * 16;
        if (e + 16 > b.size()) break;
        const size_t name = keys + (b[e] | b[e + 1] << 8), at = size_t(values) + u32(e + 12), size = u32(e + 4);
        if (name + key.size() >= b.size() || std::memcmp(&b[name], key.c_str(), key.size() + 1) != 0 || at + size > b.size()) continue;
        return std::string(reinterpret_cast<const char*>(&b[at]), strnlen(reinterpret_cast<const char*>(&b[at]), size));
    }
    return "";
}

fs::path state_slot(const fs::path& state, int slot) {
    return slot <= 1 ? state : state.parent_path() / (state.stem().string() + ".slot" + std::to_string(slot) + state.extension().string());
}
fs::path state_picture(const fs::path& slot) { return fs::path(slot).replace_extension(".png"); }
fs::path state_achievements(const fs::path& slot) { return fs::path(slot).replace_extension(".achievements"); }
int64_t written(const fs::path& file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    return ec ? 0 : seconds(t);
}

std::string hold_of(const Emulator& e) { return std::string("emulator-") + e.id; }

void settle_saves(const Emulator& e) {
    std::error_code ec;
    for (const auto& [place, name] : places(e)) {
        const fs::path to = folder_of(name);
        const fs::file_status now = fs::symlink_status(place, ec);
        if (fs::is_symlink(now)) {
            if (fs::read_symlink(place, ec) == to && fs::is_directory(to, ec)) continue;
            fs::remove(place, ec);  // Only removes the symlink.
        } else if (fs::exists(now)) {
            if (fs::is_empty(place, ec)) fs::remove(place, ec);
            else {
                fs::path kept = to;  // If the profile already has saves, keep these next to them.
                if (fs::is_empty(to, ec)) fs::remove(to, ec);
                for (int n = 2; fs::exists(kept, ec); ++n) kept = to.string() + "-" + std::to_string(n);
                fs::create_directories(kept.parent_path(), ec);
                fs::rename(place, kept, ec);
                if (ec) {
                    log("saves of %s: %s", name.c_str(), ec.message().c_str());
                    continue;
                }
            }
        }
        fs::create_directories(to, ec), fs::create_directories(place.parent_path(), ec);
        fs::create_directory_symlink(to, place, ec);
        if (ec) log("saves of %s: %s", name.c_str(), ec.message().c_str());
    }
}

void keep_shared_save(const Launch& launch) {
    std::error_code ec;
    const fs::path old = launch.save.parent_path() / (launch.game.stem().string() + ".srm");
    if (launch.save.empty() || old == launch.save || fs::exists(launch.save, ec) || !fs::is_regular_file(old, ec)) return;
    fs::copy_file(old, launch.save, ec);
    log("%s: %s", launch.save.filename().string().c_str(), ec ? ec.message().c_str() : "copied from the shared one");
}

std::vector<Game> ready_saves(const Library& library) {
    std::error_code ec;
    for (const Emulator& e : emulators())
        if (Hold hold; fs::is_directory(emulator_home(e), ec) && hold.take(hold_of(e))) settle_saves(e);
    std::vector<Game> out;
    for (const std::vector<Game>* list : {&library.games(), &library.waiting()})
        for (const Game& g : *list) {
            Game copy;
            copy.name = g.name, copy.path = g.path, copy.system = g.system, copy.core = g.core, copy.core_id = g.core_id, copy.emulator = g.emulator, copy.emulator_id = g.emulator_id;
            out.push_back(std::move(copy));
        }
    return out;
}

std::vector<GameSaves> find_saves(const std::vector<Game>& games) {
    std::vector<GameSaves> all;
    const auto system = [](const std::string& id) -> const System* {
        for (const System& s : systems())
            if (id == s.id) return &s;
        return nullptr;
    };
    // number: of a game without a name, which is only told apart by it.
    std::map<std::string, std::string> numbered_names;
    auto put = [&](const Game* game, const System* of, std::string name, Save save, const std::string& number = "") {
        const fs::path path = game ? game->path : fs::path();
        if (!game && name.empty()) {
            const std::string plain_name = tr("jogo de ", "game of ") + lower(of ? of->tag : "?");
            auto [it, added] = numbered_names.try_emplace(std::string(of ? of->id : "") + number);
            if (added) {
                const auto same = std::count_if(numbered_names.begin(), numbered_names.end(), [&](const auto& n) { return n.second.starts_with(plain_name); });
                it->second = plain_name + (same ? " (" + std::to_string(same + 1) + ")" : "");
            }
            name = it->second;
            if (save.name.empty()) save.name = number;
        }
        auto it = std::find_if(all.begin(), all.end(), [&](const GameSaves& g) { return game ? g.game == path : g.game.empty() && g.system == of && g.name == name; });
        if (it == all.end()) all.push_back({game ? game->name : name, game ? game->system : of, path}), it = all.end() - 1;
        it->bytes += save.bytes, it->time = std::max(it->time, save.time), it->saves.push_back(std::move(save));
    };
    auto own = [](std::string name, const fs::path& path, fs::path picture = {}) {
        const Weight w = weigh(path);
        Save s;
        s.name = std::move(name), s.paths = {path}, s.bytes = w.bytes, s.time = w.time, s.picture = std::move(picture);
        return s;
    };

    // Cores: one folder per console, files named after the game.
    std::map<std::pair<std::string, std::string>, const Game*> stems;
    for (const Game& g : games)
        if (g.system) stems[{g.system->id, g.stem()}] = &g;
    for (const char* kind : {"saves", "states"})
        for (const fs::path& console : inside(profile_data_dir() / kind)) {
            const System* of = system(console.filename().string());
            if (!of) continue;
            std::map<std::pair<std::string, int>, Save> found;
            const bool states = kind[2] == 'a' && kind[3] == 't';
            for (const fs::path& file : inside(console)) {
                std::error_code ec;
                // Handled along with their state.
                if (!fs::is_regular_file(file, ec) || file.extension() == ".png" || file.extension() == ".achievements") continue;
                std::string stem = file.stem().string();
                if (std::string(of->id) == "ps1" && is_empty_card(file)) continue;
                std::string title;
                if (std::string(of->id) == "dreamcast" && !states && lower(file.extension().string()) == ".bin") {
                    const auto vmu = read_file(file);
                    if (!vmu || vmu->size() != 128 * 1024 || (title = vmu_title(*vmu)).empty()) continue;  // The core makes one for every slot.
                }
                int slot = states ? 1 : 0;
                if (const size_t at = stem.rfind(".slot"); states && at != std::string::npos && at + 6 == stem.size() && std::isdigit(uint8_t(stem[at + 5]))) slot = stem[at + 5] - '0', stem.resize(at);
                Save& s = found[{stem, slot}];
                const Weight w = weigh(file);
                if (!title.empty()) s.name = title;
                s.kind = states ? Save::State : Save::Battery, s.slot = slot, s.paths.push_back(file), s.bytes += w.bytes, s.time = std::max(s.time, w.time);
                if (const fs::path picture = state_picture(file); states && fs::exists(picture, ec)) s.paths.push_back(picture), s.picture = picture;
                if (const fs::path earning = state_achievements(file); states && fs::exists(earning, ec)) s.paths.push_back(earning);
            }
            for (auto& [of_game, save] : found) {
                const auto it = stems.find({of->id, of_game.first});
                const std::string card = save_set_shared(std::string(of->id) + "/" + of_game.first) ? of_game.first.substr(of_game.first.find_last_not_of("0123456789ABCD") + 1) : "";
                put(it == stems.end() ? nullptr : it->second, of, card.empty() ? clean_name(of_game.first) : tr("cartão de memória ", "memory card ") + card, std::move(save));
            }
        }

    // Standalone emulators: matched by serial number.
    // By console, since Eden and its forks run the same games.
    std::map<std::pair<std::string, std::string>, const Game*> numbers;
    for (const Game& g : games)
        if (g.system)
            if (const std::string id = upper(console_number(g)); !id.empty()) numbers[{std::string(g.system->id).substr(0, 6), id}] = &g;
    auto numbered = [&](const char* console, const std::string& id) -> const Game* {
        const auto it = numbers.find({std::string(console).substr(0, 6), upper(id)});
        return it == numbers.end() ? nullptr : it->second;
    };
    auto named = [&](const char* console, const std::string& name) -> const Game* {
        const std::string want = plain(name);
        for (const Game& g : games)
            if (!want.empty() && g.system && std::string(g.system->id) == console && plain(g.name) == want) return &g;
        return nullptr;
    };
    for (const fs::path& file : inside(folder_of("pcsx2"))) {
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) continue;
        const Card card(file);
        if (!card) continue;
        for (const Card::Entry& e : card.saves()) {
            if (!e.folder()) continue;
            Save s;
            s.paths = {file}, s.on_card = e.name, s.time = e.time;
            for (const Card::Entry& f : card.folder(e.cluster, e.length)) {
                s.bytes += f.length;
                if (f.name == "icon.sys") s.name = ps2_title(card.read(f));
            }
            // The folder name contains the serial number, like BASLUS-20312.
            const std::string id = e.name.size() >= 12 && e.name[6] == '-' ? e.name.substr(2, 10) : "";
            const Game* game = id.empty() ? nullptr : numbered("ps2", id);
            const std::string called = s.name;
            put(game, system("ps2"), called, std::move(s), id.empty() ? e.name : id);
        }
    }
    for (const fs::path& folder : inside(folder_of("rpcs3"))) {
        const std::vector<uint8_t> sfo = read_file(folder / "PARAM.SFO").value_or(std::vector<uint8_t>());
        if (sfo.empty()) continue;
        std::error_code ec;
        const fs::path icon = fs::exists(folder / "ICON0.PNG", ec) ? folder / "ICON0.PNG" : fs::path();
        const std::string title = sfo_text(sfo, "TITLE"), detail = sfo_text(sfo, "SUB_TITLE");
        const Game* game = numbered("ps3", folder.filename().string().substr(0, 9));
        put(game, system("ps3"), title.empty() ? folder.filename().string() : title, own(detail.empty() ? title : detail, folder, icon));
    }
    for (const fs::path& title : inside(folder_of("shadps4")))
        for (const fs::path& folder : inside(title)) {
            const fs::path about = folder / "sce_sys";
            const std::vector<uint8_t> sfo = read_file(about / "param.sfo").value_or(std::vector<uint8_t>());
            std::error_code ec;
            if (folder.filename() == "sce_sys" || !fs::is_directory(folder, ec) || (sfo.empty() && weigh(folder).bytes == 0)) continue;
            const fs::path icon = fs::exists(about / "icon0.png", ec) ? about / "icon0.png" : fs::path();
            const std::string name = sfo_text(sfo, "MAINTITLE"), detail = sfo_text(sfo, "SUBTITLE");
            put(numbered("ps4", title.filename().string()), system("ps4"), name.empty() ? title.filename().string() : name,
                own(!detail.empty() ? detail : !name.empty() ? name : folder.filename().string(), folder, icon));
        }
    const std::pair<fs::path, bool> switches[] = {{folder_of("eden"), false}, {folder_of("eglantine"), true}, {folder_of("lichii"), true}, {folder_of("suyu"), false}};
    for (const auto& [folder, later] : switches)
        for (const fs::path& space : inside(folder)) {
            if (space.filename() == "cache") continue;
            for (const fs::path& user : inside(space))
                for (const fs::path& title : inside(user)) {
                    const std::string id = title.filename().string();
                    if (id.size() != 16) continue;
                    Save s = own("", title);
                    if (!s.bytes) continue;
                    put(numbered("switch", id), system(later ? "switch2" : "switch"), "", std::move(s), id);
                }
        }
    for (const fs::path& title : inside(folder_of("cemu"))) {
        Save s = own("", title);
        std::error_code ec;
        if (weigh(title / "user").bytes == 0) continue;
        std::string about = read_text(title / "meta" / "meta.xml"), name = between(about, "<shortname_en", "</");
        if (name.empty()) name = between(about, "<longname_en", "</");
        const Game* game = numbered("wiiu", title.filename().string());
        put(game ? game : named("wiiu", name), system("wiiu"), name, std::move(s), title.filename().string());
    }
    // Cores that keep the saves as the console does.
    for (const SaveSet& set : save_sets()) {
        const std::string console = save_set_console(set.name), number = save_set_number(set.name), last = set.name.substr(set.name.rfind('/') + 1);
        if ((console != "3ds" && console != "psp" && console != "gamecube" && console != "wii") || last.starts_with("extdata-")) continue;
        Save s;
        s.bytes = set.bytes, s.time = set.time;
        std::string name = save_set_shared(set.name) ? tr("cartão de memória", "memory card") : "";
        for (const fs::path& file : set.files) {
            s.paths.push_back(saves_folder() / file);
            const std::string what = lower(file.filename().string());
            if (console == "psp" && what == "param.sfo" && name.empty()) {
                const std::vector<uint8_t> sfo = read_file(s.paths.back()).value_or(std::vector<uint8_t>());
                name = sfo_text(sfo, "TITLE"), s.name = sfo_text(sfo, "SAVEDATA_TITLE");
            }
            if (console == "psp" && what == "icon0.png" && s.picture.empty()) s.picture = s.paths.back();
        }
        put(number.empty() ? nullptr : numbered(console.c_str(), number), system(console), name, std::move(s), number.empty() ? last : upper(number));
    }

    for (GameSaves& g : all) std::sort(g.saves.begin(), g.saves.end(), [](const Save& a, const Save& b) { return a.time > b.time; });
    std::sort(all.begin(), all.end(), [](const GameSaves& a, const GameSaves& b) { return plain(a.name) < plain(b.name); });
    return all;
}

bool delete_save(const Save& save) {
    if (!save.on_card.empty()) return !save.paths.empty() && Card(save.paths.front()).remove(save.on_card);
    const std::string root = (profile_data_dir() / "").lexically_normal().string();
    bool done = !save.paths.empty();
    for (const fs::path& path : save.paths) {  // Make sure we only delete files inside the profile.
        const std::string at = path.lexically_normal().string();
        std::error_code ec;
        if (at.size() <= root.size() || at.compare(0, root.size(), root) != 0) return false;
        fs::remove_all(path, ec);
        done &= !ec;
    }
    return done;
}

}  // namespace catui
