#include "core/old_folders.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <thread>

#include "core/kept.hpp"

namespace catui {
namespace {

// Matches only the last two folder names. The start of the path may be escaped in emulator configs.
std::string renamed(std::string text, const std::string& parent) {
    const auto separator = [](char c) { return c == '/' || c == '\\'; };
    for (const char* between : {"/", "\\", "\\\\"}) {
        const std::string old = parent + between + kOldFolder;
        for (size_t at = 0; (at = text.find(old, at)) != std::string::npos; ++at) {
            const size_t end = at + old.size();
            if (at > 0 && !separator(text[at - 1])) continue;
            if (end < text.size() && (std::isalnum(uint8_t(text[end])) || std::strchr("-_.", text[end]))) continue;
            text.replace(end - std::strlen(kOldFolder), std::strlen(kOldFolder), "catui");
        }
    }
    return text;
}

std::string renamed(const std::string& text) {
    return renamed(renamed(text, data_dir().parent_path().filename().string()), config_dir().parent_path().filename().string());
}

void fix_text(const fs::path& file) {
    constexpr const char* kKinds[] = {".json", ".ini", ".toml", ".cfg", ".conf", ".xml", ".yml", ".yaml"};
    std::error_code ec;
    if (std::find(std::begin(kKinds), std::end(kKinds), file.extension().string()) == std::end(kKinds) || fs::file_size(file, ec) > 4 << 20 || ec) return;
    const std::string before = read_text(file), after = renamed(before);
    if (after != before && !write_file(file, after.data(), after.size())) log("%s: could not be updated", file.string().c_str());
}

void fix_link(const fs::path& link) {
    std::error_code ec;
    const std::string before = fs::read_symlink(link, ec).string(), after = renamed(before);
    if (ec || after == before) return;
    // Windows may refuse to create links, so only remove the old one when the new one exists
    const fs::path made = link.string() + ".new";
    fs::create_directory_symlink(after, made, ec);
    if (!ec) fs::remove(link, ec);
    if (!ec) fs::rename(made, link, ec);
    if (ec) log("%s: %s", link.string().c_str(), ec.message().c_str());
}

void fix_paths(const fs::path& folder) {
    std::vector<fs::path> links, files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code each;
        if (it->is_symlink(each)) links.push_back(it->path());
        else if (it->is_regular_file(each)) files.push_back(it->path());
    }
    for (const fs::path& link : links) fix_link(link);
    for (const fs::path& file : files) fix_text(file);
}

bool in_use() {
    std::error_code ec;
    for (fs::directory_iterator it(data_dir() / "locks", ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".lock" && Hold::taken(it->path().stem().string())) return true;
    return false;
}

// Moves what is missing in the new folder. Existing files are never replaced.
void merge(const fs::path& from, const fs::path& into) {
    std::error_code ec;
    fs::create_directories(into, ec);
    std::vector<fs::path> all;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) all.push_back(it->path());
    for (const fs::path& one : all) {
        const fs::path to = into / one.filename();
        std::error_code failed;
        if (!fs::exists(fs::symlink_status(to, failed))) fs::rename(one, to, failed);
        else if (fs::is_directory(fs::symlink_status(one, failed)) && fs::is_directory(fs::symlink_status(to, failed))) merge(one, to);
    }
    fs::remove(from, ec);  // only if it's empty
}

// A folder with the new name may already exist, made by something else or by a CATui that didn't see
// the old one. The profiles in the old folder would be ignored.
bool join_old_folders() {
    const fs::path config = config_dir(), data = data_dir(), old_config = config.parent_path() / kOldFolder, old_data = data.parent_path() / kOldFolder;
    std::error_code ec;
    const bool both = config.filename() != kOldFolder && fs::is_directory(old_config, ec);
    if (!both && !(data.filename() != kOldFolder && fs::is_directory(old_data, ec))) return false;
    auto free_name = [&](const fs::path& folder, const char* what) {
        fs::path out;
        int n = 1;
        do out = folder.parent_path() / (std::string("catui-") + what + std::to_string(n++));
        while (fs::exists(out, ec));
        return out;
    };
    // Nobody has played with the new one, so its settings are only the defaults.
    if (both && fs::exists(old_config / "config.json", ec) && !read_kept(config / "profiles.json")["profiles"].size() && !fs::exists(config / "profiles", ec) && !fs::exists(config / "home.json", ec))
        fs::rename(config, free_name(config, "unused"), ec);
    for (const auto& [from, into] : {std::pair{old_config, config}, std::pair{old_data, data}}) {
        if (into.filename() == kOldFolder || !fs::is_directory(from, ec)) continue;
        merge(from, into);
        // the rest exists in both, so keep it out of the way of the next start
        if (fs::exists(from, ec)) fs::rename(from, free_name(from, "old"), ec);
    }
    return true;
}

bool move(const fs::path& from) {
    if (from.filename() != kOldFolder) return true;
    std::error_code ec;
#ifdef _WIN32
    constexpr int kTries = 20;  // The updater runs from this folder and may still be closing.
#else
    constexpr int kTries = 1;
#endif
    for (int i = 0; i < kTries; ++i) {
        if (i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        fs::rename(from, from.parent_path() / "catui", ec);
        if (!ec) return find_folders(), true;
    }
    log("%s: %s", from.string().c_str(), ec.message().c_str());
    return false;
}

}  // namespace

void move_old_folders() {
    if (in_use()) return;
    const bool joined = join_old_folders();
    if (!joined && data_dir().filename() != kOldFolder && config_dir().filename() != kOldFolder) return;
    if (!move(data_dir())) return;
    for (const char* part : {"emulators", "store"}) fix_paths(data_dir() / part);
    fix_paths(config_dir());
    std::error_code ec;
    fs::remove_all(data_dir() / "art-small", ec);  // cache, its names are hashes of the old paths
    // The config folder goes last: while it has the old name, the next start does all of this again
    move(config_dir());
}

}  // namespace catui
