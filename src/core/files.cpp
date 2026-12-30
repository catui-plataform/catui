#include "core/files.hpp"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

#include "core/zip.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace catui {
namespace {

constexpr const char* kPart = ".catui-part";

bool is_hidden(const fs::path& path, const std::string& name) {
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(path.c_str());
    return name[0] == '.' || (a != INVALID_FILE_ATTRIBUTES && a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
#else
    (void)path;
    return name[0] == '.';
#endif
}

// Empty for names that can't be converted, which throw on Windows.
std::string name_of(const fs::path& path) {
    try {
        return path.filename().string();
    } catch (const std::exception&) {
        return "";
    }
}

// Not a recursive_directory_iterator, because a broken link or a folder without permission ends it. Links
// are not followed. each returns false to stay out of a folder.
void walk(const fs::path& folder, const std::function<bool(const fs::directory_entry&)>& each, const std::atomic<bool>& stop) {
    std::vector<fs::path> left{folder};
    while (!left.empty() && !stop) {
        const fs::path dir = std::move(left.back());
        left.pop_back();
        std::error_code ec, own;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end && !stop; it.increment(ec))
            if (each(*it) && !it->is_symlink(own) && it->is_directory(own)) left.push_back(it->path());
    }
}

bool entry_of(const fs::directory_entry& it, FileEntry& e) {
    std::error_code ec;
    e.path = it.path(), e.name = name_of(e.path);
    if (e.name.empty() || e.name.ends_with(kPart)) return false;
    e.folder = it.is_directory(ec), e.hidden = is_hidden(e.path, e.name);
    if (const auto t = it.last_write_time(ec); !ec) e.time = file_seconds(t);
    if (!e.folder)
        if (const auto bytes = it.file_size(ec); !ec) e.bytes = bytes;
    return true;
}

void look_inside(FileEntry& e) {
    std::error_code ec;
    fs::directory_iterator it(e.path, ec), end;
    if (ec) return;
    for (e.items = 0; !ec && it != end; it.increment(ec), ++e.items)
        if (e.some.size() < 16) e.some.push_back(it->path());
}

bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return fs::equivalent(a, b, ec) && !ec;
}

bool there(const fs::path& p) {
    std::error_code ec;
    return fs::exists(fs::symlink_status(p, ec));
}

std::string percent(const std::string& text) {
    std::string out;
    for (const char c : text)
        if (std::isalnum(uint8_t(c)) || std::strchr("/-_.~", c)) out += c;
        else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", uint8_t(c));
            out += hex;
        }
    return out;
}
std::string from_percent(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '%' && i + 2 < text.size()) out += char(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16)), i += 2;
        else out += text[i];
    return out;
}

std::string trash_name() {
#if defined(_WIN32) || defined(__ANDROID__)
    // Without the user id: on Android it changes when the app is installed again.
    return ".Trash-catui";
#else
    return ".Trash-" + std::to_string(getuid());
#endif
}

struct Can {
    fs::path folder;
    fs::path base;  // Paths in it are relative to this one, or absolute if it's empty.
};

#if !defined(_WIN32) && !defined(__ANDROID__)
Can home_can() {
    const char* data = std::getenv("XDG_DATA_HOME");
    return {(data && *data ? fs::path(data) : home_dir() / ".local/share") / "Trash", {}};
}
bool same_drive(const fs::path& a, fs::path b) {
    struct stat x{}, y{};
    while (!there(b) && b.has_relative_path()) b = b.parent_path();
    return lstat(a.c_str(), &x) == 0 && stat(b.c_str(), &y) == 0 && x.st_dev == y.st_dev;
}
#endif

std::vector<Can> cans() {
    std::vector<Can> all;
#if !defined(_WIN32) && !defined(__ANDROID__)
    all.push_back(home_can());
#endif
    for (const Volume& v : volumes()) all.push_back({v.root / trash_name(), v.root});
    return all;
}

std::optional<Can> can_for(const fs::path& file) {
#if !defined(_WIN32) && !defined(__ANDROID__)
    if (const Can home = home_can(); same_drive(file, home.folder)) return home;
#endif
    std::optional<Can> best;
    for (const Volume& v : volumes())
        if (is_within(file, v.root) && (!best || v.root.native().size() > best->base.native().size())) best = Can{v.root / trash_name(), v.root};
    return best;
}

std::string now_text() {
    const std::time_t now = std::time(nullptr);
    char text[24];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%S", std::localtime(&now));
    return text;
}
int64_t from_text(const std::string& text) {
    std::tm t{};
    t.tm_isdst = -1;
    if (std::sscanf(text.c_str(), "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return 0;
    t.tm_year -= 1900, --t.tm_mon;
    return int64_t(std::mktime(&t));
}

fs::path info_of(const fs::path& trashed) {
    fs::path info = trashed.parent_path().parent_path() / "info" / trashed.filename();
    return info += ".trashinfo";
}

}  // namespace

int64_t file_seconds(fs::file_time_type t) { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(t).time_since_epoch()).count(); }

bool list_folder(const fs::path& folder, std::vector<FileEntry>& out) {
    out.clear();
    std::error_code ec;
    fs::directory_iterator it(folder, ec), end;
    if (ec) return false;
    for (; !ec && it != end; it.increment(ec)) {
        FileEntry e;
        if (!entry_of(*it, e)) continue;
        if (e.folder) look_inside(e);
        out.push_back(std::move(e));
    }
    return true;
}

std::vector<FileEntry> search_files(const fs::path& folder, const std::function<bool(const fs::path&)>& matches, size_t most, const std::atomic<bool>& stop) {
    std::vector<FileEntry> out;
    walk(folder, [&](const fs::directory_entry& it) {
        const std::string name = name_of(it.path());
        if (is_trash(name) || out.size() >= most) return false;
        if (FileEntry e; !name.empty() && matches(it.path()) && entry_of(it, e)) {
            if (e.folder) look_inside(e);
            out.push_back(std::move(e));
        }
        return true;
    }, stop);
    return out;
}

Weighed weigh_files(const std::vector<fs::path>& files, const std::atomic<bool>& stop) {
    Weighed w;
    auto add = [&](const fs::directory_entry& it) {
        std::error_code ec;
        if (it.is_symlink(ec) || !it.is_regular_file(ec)) return;
        const uint64_t bytes = it.file_size(ec);
        w.bytes += ec ? 0 : bytes, ++w.files;
    };
    for (const fs::path& f : files) {
        std::error_code ec;
        const fs::directory_entry top(f, ec);
        add(top);
        if (top.is_symlink(ec) || !top.is_directory(ec)) continue;
        walk(f, [&](const fs::directory_entry& it) { return add(it), true; }, stop);
    }
    return w;
}

std::vector<Volume> volumes() {
    std::vector<Volume> all;
    auto add = [&](Volume::Kind kind, const fs::path& root, std::string name) {
        std::error_code ec;
        const fs::space_info space = fs::space(root, ec);
        if (ec || !space.capacity || std::any_of(all.begin(), all.end(), [&](const Volume& v) { return v.root == root; })) return;
        all.push_back({kind, root, std::move(name), space.capacity, space.available});
    };
#ifdef _WIN32
    const DWORD drives = GetLogicalDrives();
    wchar_t system[MAX_PATH] = L"C:";
    GetWindowsDirectoryW(system, MAX_PATH);
    for (int i = 0; i < 26; ++i) {
        if (!(drives >> i & 1)) continue;
        const wchar_t root[] = {wchar_t(L'A' + i), L':', L'\\', 0};
        const UINT type = GetDriveTypeW(root);
        wchar_t label[MAX_PATH] = {};
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_CDROM || !GetVolumeInformationW(root, label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0)) continue;
        const std::string letter = std::string(1, char('A' + i)) + ":";
        add(type == DRIVE_REMOVABLE ? Volume::Stick : Volume::Disk, root, system[0] == root[0] ? "" : *label ? fs::path(label).string() + " " + letter : letter);
        if (system[0] == root[0] && all.size() > 1) std::rotate(all.begin(), all.end() - 1, all.end());
    }
#else
#ifdef __ANDROID__
    // HOME is a folder in the storage everyone sees (Main.java).
    add(Volume::Disk, home_dir().parent_path(), "");
#else
    add(Volume::Disk, "/", "");
#endif
    std::ifstream mounts("/proc/self/mounts");
    for (std::string line; std::getline(mounts, line);) {
        std::istringstream in(line);
        std::string device, escaped, root;
        in >> device >> escaped;
        for (size_t i = 0; i < escaped.size(); ++i)
            if (escaped[i] == '\\' && i + 3 < escaped.size()) root += char(std::strtol(escaped.substr(i + 1, 3).c_str(), nullptr, 8)), i += 3;
            else root += escaped[i];
        const std::string name = fs::path(root).filename().string();
#ifdef __ANDROID__
        if (root.starts_with("/storage/") && name != "emulated" && name != "self" && fs::path(root).parent_path() == "/storage") add(Volume::Card, root, name);
#else
        if (root.starts_with("/run/media/") || root.starts_with("/media/") || (root.starts_with("/mnt/") && device.starts_with("/dev/")))
            add(device.starts_with("/dev/mmcblk") ? Volume::Card : Volume::Stick, root, name);
#endif
    }
#endif
    return all;
}

fs::path user_folder(UserFolder which) {
    std::error_code ec;
#ifdef __ANDROID__
    static constexpr const char* kNames[] = {"Download", "Pictures", "Music", "Movies", "Documents"};
    const fs::path at = home_dir().parent_path() / kNames[size_t(which)];
#else
    static constexpr SDL_Folder kFolders[] = {SDL_FOLDER_DOWNLOADS, SDL_FOLDER_PICTURES, SDL_FOLDER_MUSIC, SDL_FOLDER_VIDEOS, SDL_FOLDER_DOCUMENTS};
    const char* found = SDL_GetUserFolder(kFolders[size_t(which)]);
    fs::path at = found ? fs::path(found) : fs::path();
    if (!at.has_filename()) at = at.parent_path();
    if (at == home_dir()) return {};
#endif
    return !at.empty() && fs::is_directory(at, ec) ? at : fs::path();
}

fs::path free_name(const fs::path& wanted) {
    if (!there(wanted)) return wanted;
    std::error_code ec;
    const bool folder = fs::is_directory(wanted, ec);
    const std::string name = wanted.filename().string(), end = folder ? "" : wanted.extension().string(), stem = name.substr(0, name.size() - end.size());
    for (int n = 2;; ++n)
        if (const fs::path p = wanted.parent_path() / (stem + " (" + std::to_string(n) + ")" + end); !there(p)) return p;
}

bool is_within(const fs::path& path, const fs::path& folder) {
    const fs::path rest = path.lexically_normal().lexically_relative(folder.lexically_normal());
    return !rest.empty() && *rest.begin() != "..";
}

std::string clean_file_name(const std::string& name) {
    std::string out;
    for (const char c : name)
        if (uint8_t(c) >= 32 && !std::strchr("<>:\"/\\|?*", c)) out += c;
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    out.erase(0, out.find_first_not_of(' ') == std::string::npos ? out.size() : out.find_first_not_of(' '));
    return out;
}

bool trash_file(const fs::path& file, fs::path& placed) {
    const std::optional<Can> can = can_for(file);
    std::error_code ec;
    if (!can || is_within(can->folder, file)) return false;
    fs::create_directories(can->folder / "files", ec), fs::create_directories(can->folder / "info", ec);
#ifndef _WIN32
    chmod(can->folder.c_str(), 0700);
#endif
    placed = free_name(can->folder / "files" / file.filename());
    for (int n = 2; there(info_of(placed)); ++n) placed = free_name(can->folder / "files" / (file.stem().string() + " (" + std::to_string(n) + ")" + file.extension().string()));
    const fs::path from = can->base.empty() ? file : file.lexically_relative(can->base);
    const std::string info = "[Trash Info]\nPath=" + percent(from.generic_string()) + "\nDeletionDate=" + now_text() + "\n";
    // The info comes first, so a file in the trash always has where to go back to.
    if (!write_file(info_of(placed), info.data(), info.size())) return false;
    fs::rename(file, placed, ec);
    if (ec) log("trash: %s: %s", file.string().c_str(), ec.message().c_str()), fs::remove(info_of(placed), ec);
    return there(placed);
}

static fs::path trashed_from(const fs::path& trashed, int64_t* time) {
    const std::string info = read_text(info_of(trashed));
    auto value = [&](const char* key) {
        const size_t at = info.find(key);
        return at == std::string::npos ? std::string() : info.substr(at + std::strlen(key), info.find('\n', at + 1) - at - std::strlen(key));
    };
    if (time) *time = from_text(value("\nDeletionDate="));
    const fs::path from = from_percent(value("\nPath="));
    return from.empty() || from.is_absolute() ? from : trashed.parent_path().parent_path().parent_path() / from;
}

std::vector<FileEntry> list_trash() {
    std::vector<FileEntry> all;
    for (const Can& can : cans()) {
        std::vector<FileEntry> some;
        list_folder(can.folder / "files", some);
        for (FileEntry& e : some) {
            int64_t time = 0;
            e.from = trashed_from(e.path, &time);
            if (time) e.time = time;
            if (!e.from.empty()) e.name = e.from.filename().string();
            e.hidden = false, all.push_back(std::move(e));
        }
    }
    return all;
}

bool restore_file(const fs::path& trashed, fs::path& placed) {
    const fs::path from = trashed_from(trashed, nullptr);
    if (from.empty()) return false;
    std::error_code ec;
    fs::create_directories(from.parent_path(), ec);
    placed = free_name(from);
    fs::rename(trashed, placed, ec);
    if (ec) return log("trash: %s: %s", placed.string().c_str(), ec.message().c_str()), false;
    fs::remove(info_of(trashed), ec);
    return true;
}

bool is_trash(const std::string& name) { return name.starts_with(".Trash-") || name == "$RECYCLE.BIN"; }

bool FileJob::start(FileTask task) {
    if (running_ || ready_) return false;
    if (thread_.joinable()) thread_.join();
    task_ = std::move(task), result_ = {}, done_ = 0, total_ = 0, stop_ = false, running_ = true;
    thread_ = std::thread([this] { run(); });
    return true;
}

float FileJob::progress() const {
    const uint64_t total = total_;
    return total ? std::min(1.f, float(double(done_) / double(total))) : 0;
}

void FileJob::wait() {
    if (thread_.joinable()) thread_.join();
}
void FileJob::finish() { stop(), wait(); }

std::optional<FileResult> FileJob::take() {
    if (!ready_) return {};
    wait(), ready_ = false;
    return std::move(result_);
}

void FileJob::fail(const std::string& why) {
    ++result_.failed;
    if (result_.trouble.empty()) result_.trouble = why;
}

bool FileJob::copy(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (fs::is_symlink(from, ec)) return fs::copy_symlink(from, to, ec), !ec;
    fs::path part = to;
    part += kPart;
    bool ok = false;
    {
        std::ifstream in(from, std::ios::binary);
        std::ofstream out(part, std::ios::binary);
        std::vector<char> buffer(1 << 20);
        while (in && out && !stop_) {
            in.read(buffer.data(), std::streamsize(buffer.size()));
            out.write(buffer.data(), in.gcount());
            if (!step(uint64_t(in.gcount()))) break;
        }
        out.close();
        ok = in.eof() && out && !stop_;
    }
    if (ok) {
        // Drives without them (exFAT) refuse both, which is fine.
        fs::permissions(part, fs::status(from, ec).permissions(), ec);
        fs::last_write_time(part, fs::last_write_time(from, ec), ec);
        fs::rename(part, to, ec), ok = !ec;
    }
    if (!ok) fs::remove(part, ec);
    return ok;
}

bool FileJob::place(const fs::path& from, const fs::path& to, bool move) {
    std::error_code ec;
    if (stop_) return false;
    const bool folder = fs::is_directory(fs::symlink_status(from, ec)), over = there(to);
    if (over && fs::is_directory(fs::symlink_status(to, ec)) != folder) return false;
    if (move && !(over && folder)) {
        fs::rename(from, to, ec);
        if (!ec) return true;
    }
    if (!folder) return copy(from, to) && (!move || fs::remove(from, ec));
    if (!over && !fs::create_directory(to, ec)) return false;
    // Read before copying, in case it's being copied into the same folder.
    std::vector<fs::path> inside;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) inside.push_back(it->path());
    if (ec) return false;
    bool ok = true;
    for (const fs::path& p : inside) ok = place(p, to / p.filename(), move) && ok;
    if (!over) fs::permissions(to, fs::status(from, ec).permissions(), ec), fs::last_write_time(to, fs::last_write_time(from, ec), ec);
    // Fails if something inside could not be moved, which keeps it.
    return ok && (!move || fs::remove(from, ec));
}

void FileJob::zip() {
    fs::path part = task_.to;
    part += kPart;
    std::error_code ec;
    ZipWriter out(part);
    bool ok = true;
    const ZipStep by = [this](uint64_t n) { return step(n); };
    auto time_of = [](const fs::path& p) {
        std::error_code each;
        const auto t = fs::last_write_time(p, each);
        return each ? int64_t(0) : file_seconds(t);
    };
    for (const fs::path& f : task_.files) {
        const fs::path base = f.parent_path();
        std::vector<fs::path> all{f};
        if (fs::is_directory(f, ec)) walk(f, [&](const fs::directory_entry& it) { return all.push_back(it.path()), true; }, stop_);
        for (const fs::path& p : all) {
            const std::string name = p.lexically_relative(base).generic_string();
            if (fs::is_symlink(p, ec) && fs::is_directory(p, ec)) continue;
            if (fs::is_directory(p, ec)) ok = ok && out.add_folder(name, time_of(p));
            else if (fs::is_regular_file(p, ec)) ok = ok && out.add(name, p, time_of(p), by);
        }
        if (ok) ++result_.done;
    }
    ok = ok && !stop_ && out.finish();
    if (ok) fs::rename(part, task_.to, ec), ok = !ec;
    if (ok) return void(result_.placed.push_back({{}, task_.to}));
    fs::remove(part, ec), result_.done = 0;
    if (!stop_) fail(tr("não deu pra criar o zip", "the zip could not be made"));
}

void FileJob::unzip(const fs::path& file) {
    const auto entries = read_zip(file);
    if (!entries) return fail(tr("esse zip está com problema", "this zip is damaged"));
    std::error_code ec;
    if (const fs::space_info space = fs::space(task_.to, ec); !ec && space.available < total_) return fail(tr("não cabe aqui", "there is not enough room"));
    std::ifstream in(file, std::ios::binary);
    // Extracted apart and moved when it's whole.
    const fs::path apart = free_name(task_.to / (file.stem().string() + kPart));
    bool ok = fs::create_directory(apart, ec);
    for (const ZipEntry& e : *entries) {
        if (!ok || stop_) break;
        const fs::path inside = safe_zip_path(e.name);
        if (inside.empty()) continue;
        const fs::path to = apart / inside;
        fs::create_directories(e.folder() ? to : to.parent_path(), ec);
        if (e.folder()) continue;
        std::ofstream out(to, std::ios::binary);
        ok = out && unzip_entry(in, e, out, [this](uint64_t n) { return step(n); });
    }
    std::vector<fs::path> top;
    if (ok && !stop_)
        for (fs::directory_iterator it(apart, ec), end; !ec && it != end; it.increment(ec)) top.push_back(it->path());
    // A single folder inside doesn't need another around it.
    const bool alone = top.size() == 1;
    if (ok && !stop_ && !top.empty()) {
        const fs::path from = alone ? top[0] : apart, to = free_name(task_.to / (alone ? top[0].filename() : file.stem()));
        fs::rename(from, to, ec), ok = !ec;
        if (ok) result_.placed.push_back({{}, to}), ++result_.done;
    }
    fs::remove_all(apart, ec);
    if (!ok && !stop_) fail(tr("não deu pra extrair o zip", "the zip could not be extracted"));
}

void FileJob::erase(const fs::path& file) {
    std::error_code ec;
    const fs::path info = info_of(file);
    const bool trashed = is_trash(file.parent_path().parent_path().filename().string()) || file.parent_path().parent_path().filename() == "Trash";
    if (fs::remove_all(file, ec); ec || there(file)) return fail(tr("não deu pra apagar ", "could not delete ") + file.filename().string());
    if (trashed) fs::remove(info, ec);
    ++result_.done;
}

void FileJob::run() {
    std::error_code ec;
    if (task_.what == FileTask::Unzip) {
        uint64_t total = 0;
        for (const fs::path& f : task_.files)
            if (const auto entries = read_zip(f))
                for (const ZipEntry& e : *entries) total += e.size;
        total_ = total;
    } else if (task_.what != FileTask::Erase) total_ = weigh_files(task_.files, stop_).bytes;
    if (task_.what == FileTask::Zip) zip();
    else
        for (const fs::path& f : task_.files) {
            if (stop_) break;
            if (task_.what == FileTask::Unzip) unzip(f);
            else if (task_.what == FileTask::Erase) erase(f);
            else {
                const bool move = task_.what == FileTask::Move;
                fs::path to = task_.to / f.filename();
                if (is_within(task_.to, f)) {
                    fail(tr("uma pasta não cabe nela mesma", "a folder does not fit in itself"));
                    continue;
                }
                const bool itself = same_file(f, to);
                if (itself && move) continue;
                if (there(to)) {
                    if (task_.clash == FileTask::Skip && !itself) continue;
                    if (task_.clash == FileTask::KeepBoth || itself) to = free_name(to);
                }
                if (const fs::space_info space = fs::space(task_.to, ec); !move && !ec && space.available < total_ - std::min<uint64_t>(total_, done_)) {
                    fail(tr("não cabe aqui", "there is not enough room"));
                    break;
                }
                if (place(f, to, move)) result_.placed.push_back({f, to}), ++result_.done;
                else if (!stop_) fail((move ? tr("não deu pra mover ", "could not move ") : tr("não deu pra copiar ", "could not copy ")) + f.filename().string());
            }
        }
    result_.stopped = stop_, result_.task = task_;
    ready_ = true, running_ = false;
}

}  // namespace catui
