#include "core/platform.hpp"

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_version.h>

#include <atomic>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#ifdef _WIN32
#include <io.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>
#undef near
#undef far
#else
#include <cerrno>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#ifdef __ANDROID__
#include <android/log.h>
#include <dlfcn.h>
#include <sys/system_properties.h>
#endif

#include "core/worker.hpp"

namespace catui {

namespace {
struct Writes {
    std::mutex lock;
    std::map<fs::path, std::shared_ptr<const std::string>> pending;
    Worker worker;  // last, its jobs use the members above
    ~Writes() { worker.wait(); }
};
Writes& writes() {
    static Writes all;
    return all;
}
}  // namespace

void write_later(const fs::path& path, std::string data) {
    Writes& w = writes();
    const auto text = std::make_shared<const std::string>(std::move(data));
    {
        const std::lock_guard hold(w.lock);
        w.pending[path] = text;
    }
    w.worker.add([&w, path, text] {
        auto latest = [&] {
            const auto it = w.pending.find(path);
            return it != w.pending.end() && it->second == text;
        };
        {
            const std::lock_guard hold(w.lock);
            if (!latest()) return;
        }
        if (!write_file(path, text->data(), text->size(), true)) log("could not write %s", path.string().c_str());
        const std::lock_guard hold(w.lock);
        if (latest()) w.pending.erase(path);
    });
}

void finish_writes() { writes().worker.wait(); }

std::optional<std::vector<uint8_t>> read_file(const fs::path& path) {
    {
        Writes& w = writes();
        const std::lock_guard hold(w.lock);
        if (const auto it = w.pending.find(path); it != w.pending.end()) return std::vector<uint8_t>(it->second->begin(), it->second->end());
    }
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())) && !data.empty()) return std::nullopt;
    return data;
}

std::string read_text(const fs::path& path) {
    auto data = read_file(path);
    return data ? std::string(data->begin(), data->end()) : "";
}

// Without this, a power loss after the rename can leave an empty file.
static void flush_to_disk(const fs::path& path) {
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) FlushFileBuffers(file), CloseHandle(file);
#else
    if (const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC); file >= 0) ::fsync(file), ::close(file);
#endif
}

bool write_file(const fs::path& path, const void* data, size_t size, bool flush) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path part = path;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(static_cast<const char*>(data), std::streamsize(size));
        out.flush();
        if (!out) return false;
    }
    if (flush) flush_to_disk(part);
    fs::rename(part, path, ec);
#ifndef _WIN32
    if (flush && !ec) flush_to_disk(path.parent_path());
#endif
    return !ec;
}

bool Hold::take(const std::string& what) {
    release();
    const fs::path file = data_dir() / "locks" / (what + ".lock");
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
#ifdef _WIN32
    const HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() != ERROR_SHARING_VIOLATION;
    file_ = h;
#else
    // Child processes may outlive us, so they must not inherit the lock.
    file_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file_ < 0) return true;  // Don't lock the player out if the folder is not writable.
    if (::flock(file_, LOCK_EX | LOCK_NB) != 0) return release(), false;
#endif
    return true;
}
void Hold::release() {
#ifdef _WIN32
    if (file_) CloseHandle(file_);
    file_ = nullptr;
#else
    if (file_ >= 0) ::close(file_);
    file_ = -1;
#endif
}

MappedFile& MappedFile::operator=(MappedFile&& o) noexcept {
    if (this != &o) close(), data_ = std::exchange(o.data_, nullptr), size_ = std::exchange(o.size_, 0), handle_ = std::exchange(o.handle_, nullptr);
    return *this;
}

#ifdef _WIN32
bool MappedFile::open(const fs::path& path) {
    close();
    HANDLE file = CreateFileW(path.wstring().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    HANDLE map = GetFileSizeEx(file, &size) && size.QuadPart > 0 ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    CloseHandle(file);
    if (!map) return false;
    data_ = static_cast<const uint8_t*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    if (!data_) return CloseHandle(map), false;
    handle_ = map, size_ = size_t(size.QuadPart);
    return true;
}
void MappedFile::close() {
    if (data_) UnmapViewOfFile(data_);
    if (handle_) CloseHandle(handle_);
    data_ = nullptr, size_ = 0, handle_ = nullptr;
}
#else
bool MappedFile::open(const fs::path& path) {
    close();
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    void* at = fstat(fd, &st) == 0 && st.st_size > 0 ? mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    ::close(fd);
    if (at == MAP_FAILED) return false;
    data_ = static_cast<const uint8_t*>(at), size_ = size_t(st.st_size);
    return true;
}
void MappedFile::close() {
    if (data_) munmap(const_cast<uint8_t*>(data_), size_);
    data_ = nullptr, size_ = 0;
}
#endif

#ifdef _WIN32
static fs::path folder(const wchar_t* var) {
    const wchar_t* v = _wgetenv(var);
    return v && *v ? fs::path(v) : fs::path(".");
}
fs::path home_dir() { return folder(L"USERPROFILE"); }
static fs::path config_base() { return folder(L"APPDATA"); }
static fs::path data_base() { return folder(L"LOCALAPPDATA"); }
#else
static fs::path env_dir(const char* var, const char* fallback) {
    const char* v = std::getenv(var);
    return v && *v ? fs::path(v) : home_dir() / fallback;
}
fs::path home_dir() {
    const char* v = std::getenv("HOME");
    return v ? v : ".";
}
static fs::path config_base() { return env_dir("XDG_CONFIG_HOME", ".config"); }
static fs::path data_base() { return env_dir("XDG_DATA_HOME", ".local/share"); }
#endif

// Returns the 1.0.0 folder while it could not be renamed.
static fs::path folder_in(const fs::path& base) {
    std::error_code ec;
    return !fs::exists(base / "catui", ec) && fs::exists(base / kOldFolder, ec) ? base / kOldFolder : base / "catui";
}
struct Folders {
    fs::path config = folder_in(config_base()), data = folder_in(data_base());
};
static Folders& folders() {
    static Folders found;
    return found;
}
fs::path config_dir() { return folders().config; }
fs::path data_dir() { return folders().data; }
void find_folders() { folders() = {}; }

fs::path asset_path(const std::string& name) {
    static const fs::path root = [] {
#ifdef __ANDROID__
        // Assets are extracted from the package on startup (platforms/android/java).
        const char* unpacked = std::getenv("CATUI_ASSETS");
        return fs::path(unpacked ? unpacked : "assets");
#endif
        const char* base = SDL_GetBasePath();
        fs::path beside = fs::path(base ? base : ".") / "assets";
        return fs::exists(beside) ? beside : fs::path(CATUI_SOURCE_DIR) / "assets";
    }();
    return root / name;
}

fs::path self_path() {
// The app is a library loaded by a system process. This is the executable next to it
// (platforms/android/program.cpp).
#ifdef __ANDROID__
    Dl_info here{};
    return dladdr(reinterpret_cast<const void*>(&self_path), &here) && here.dli_fname ? fs::path(here.dli_fname).parent_path() / "libcatui.so" : fs::path("libcatui.so");
#elif defined(__linux__)
    std::error_code ec;
    // The path ends with " (deleted)" if CATui was rebuilt while running. Use the new binary.
    std::string self = fs::read_symlink("/proc/self/exe", ec).string();
    const std::string gone = " (deleted)";
    if (self.size() > gone.size() && self.ends_with(gone)) self.resize(self.size() - gone.size());
    return self;
#else
    const char* base = SDL_GetBasePath();
    return fs::path(base ? base : ".") / "catui.exe";
#endif
}

fs::path beside(const std::string& program) {
#ifdef _WIN32
    return self_path().parent_path() / (program + ".exe");
#elif defined(__ANDROID__)
    // Android only extracts executables named like this.
    return self_path().parent_path() / ("lib" + program + ".so");
#else
    return self_path().parent_path() / program;
#endif
}

std::string clock_text() {
    std::time_t now = std::time(nullptr);
    char text[8];
    std::strftime(text, sizeof text, "%H:%M", std::localtime(&now));
    return text;
}

std::string midnight_text() {
    const std::time_t next = (std::time(nullptr) / 86400 + 1) * 86400;
    char text[8];
    std::strftime(text, sizeof text, "%H:%M", std::localtime(&next));
    return text;
}

static std::string trim(std::string s) {
    const size_t a = s.find_first_not_of(" \t\""), b = s.find_last_not_of(" \t\"\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
// Value after `separator` in the first line that starts with `key`.
[[maybe_unused]] static std::string field(const fs::path& file, const std::string& key, char separator) {
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);)
        if (line.rfind(key, 0) == 0 && line.find(separator) != std::string::npos) return trim(line.substr(line.find(separator) + 1));
    return "";
}

const SystemInfo& system_info() {
    static const SystemInfo info = [] {
        SystemInfo i;
#if defined(__x86_64__) || defined(_M_X64)
        i.arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
        i.arch = "arm64";
#elif defined(__arm__)
        i.arch = "arm";
#else
        i.arch = "?";
#endif
        const int sdl = SDL_GetVersion();
        i.runtime = "SDL " + std::to_string(SDL_VERSIONNUM_MAJOR(sdl)) + "." + std::to_string(SDL_VERSIONNUM_MINOR(sdl)) + "." +
                    std::to_string(SDL_VERSIONNUM_MICRO(sdl));
        if (const int ram = SDL_GetSystemRAM(); ram > 0) {
            char text[32];
            std::snprintf(text, sizeof text, "%.1f GiB", double(ram) / 1024);
            i.memory = text;
        }
#ifdef _WIN32
        const auto said = [](const wchar_t* key, const wchar_t* name) {
            wchar_t text[256];
            DWORD size = sizeof text;
            return RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS ? trim(fs::path(text).string()) : std::string();
        };
        const std::string build = said(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
        // Windows 11 still reports itself as 10.
        i.os = std::atoi(build.c_str()) >= 22000 ? "Windows 11" : "Windows 10";
        i.cpu = said(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
#elif defined(__APPLE__)
        i.os = "macOS";
#elif defined(__ANDROID__)
        char text[PROP_VALUE_MAX] = {};
        i.os = "Android" + (__system_property_get("ro.build.version.release", text) > 0 ? std::string(" ") + text : "");
        if (__system_property_get("ro.product.model", text) > 0) i.cpu = std::string(text) + ", " + std::to_string(SDL_GetNumLogicalCPUCores()) + " cores";
#else
        i.os = field("/etc/os-release", "PRETTY_NAME", '=');
        i.cpu = field("/proc/cpuinfo", "model name", ':');
        if (i.os.empty()) i.os = "Linux";
#endif
        if (i.cpu.empty()) i.cpu = std::to_string(SDL_GetNumLogicalCPUCores()) + " cores";
        return i;
    }();
    return info;
}

std::string user_name() {
#ifdef _WIN32
    const char* v = std::getenv("USERNAME");
#else
    const char* v = std::getenv("USER");
#endif
    return v ? v : "";
}

bool system_portuguese() {
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* v = std::getenv(var); v && *v) return std::strncmp(v, "pt", 2) == 0;
#ifdef _WIN32
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
#else
    return false;
#endif
}
static bool& language() {
    static bool pt = system_portuguese();
    return pt;
}
bool portuguese() { return language(); }
void set_portuguese(bool on) { language() = on; }

std::FILE* take_stdout() {
    std::fflush(stdout);
#ifdef _WIN32
    std::FILE* out = _fdopen(_dup(1), "wb");
    _dup2(2, 1);
#else
    std::FILE* out = fdopen(dup(1), "w");
    dup2(2, 1);
#endif
    return out ? out : stderr;
}

#ifdef _WIN32
// Logs a backtrace as module offsets, like catui.exe+1a2b3c. Resolve them with llvm-addr2line on a
// build with CATUI_SYMBOLS.
static LONG WINAPI crashed(EXCEPTION_POINTERS* e) {
    log("crashed: %08lx", (unsigned long)e->ExceptionRecord->ExceptionCode);
#ifdef _M_X64
    CONTEXT at = *e->ContextRecord;
    for (int i = 0; i < 24 && at.Rip; ++i) {
        HMODULE module = nullptr;
        wchar_t name[MAX_PATH] = L"?";
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at.Rip), &module))
            GetModuleFileNameW(module, name, MAX_PATH);
        log("  %s+%llx", fs::path(name).filename().string().c_str(), (unsigned long long)(at.Rip - reinterpret_cast<DWORD64>(module)));
        DWORD64 base = 0, frame = 0;
        void* data = nullptr;
        if (auto* f = RtlLookupFunctionEntry(at.Rip, &base, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, at.Rip, f, &at, &data, &frame, nullptr);
        else if (!module && i) break;
        else at.Rip = *reinterpret_cast<DWORD64*>(at.Rsp), at.Rsp += 8;  // Leaf function, or a jump to an invalid address.
    }
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

void find_terminal([[maybe_unused]] bool window) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(crashed);
    const HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    if (err && err != INVALID_HANDLE_VALUE) return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) return void((std::freopen("CONOUT$", "w", stdout), std::freopen("CONOUT$", "w", stderr)));
    if (!window) return;
    const fs::path file = data_dir() / "logs" / "catui.txt";
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (_wfreopen(file.c_str(), L"w", stderr)) std::setvbuf(stderr, nullptr, _IONBF, 0);
#endif
}

void log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
#ifdef __ANDROID__
    __android_log_vprint(ANDROID_LOG_INFO, "catui", fmt, args);
#else
    std::fputs("[catui] ", stderr);
    std::vfprintf(stderr, fmt, args);
    std::fputc('\n', stderr);
#endif
    va_end(args);
}

}  // namespace catui

namespace catui {
static std::mutex g_chosen_lock;
static std::string g_chosen, g_choosing_trouble;
static std::optional<FileWanted> g_wanted, g_asked;  // g_asked: the one the system is choosing.
static std::atomic<bool> g_choosing{false};
static bool g_system_picker = false;

bool choosing_file() { return g_choosing; }
void use_system_picker(bool on) { g_system_picker = on; }

// Called on any thread.
void end_choosing(const std::string& path, const std::string& trouble) {
    const std::lock_guard<std::mutex> hold(g_chosen_lock);
    if (!path.empty()) g_chosen = path;
    g_choosing_trouble = trouble, g_wanted.reset(), g_choosing = false;
}
static void choose_here() {
    const std::lock_guard<std::mutex> hold(g_chosen_lock);
    g_wanted = g_asked;
}
std::optional<FileWanted> take_file_wanted() {
    const std::lock_guard<std::mutex> hold(g_chosen_lock);
    return std::exchange(g_wanted, std::nullopt);
}
std::string take_chosen_file() {
    const std::lock_guard<std::mutex> hold(g_chosen_lock);
    return std::exchange(g_chosen, {});
}
std::string take_choosing_trouble() {
    const std::lock_guard<std::mutex> hold(g_chosen_lock);
    return std::exchange(g_choosing_trouble, {});
}

// files is null if the picker could not be opened, and empty if the player closed it.
static void chosen_by_sdl(void*, const char* const* files, int) {
    if (files) return end_choosing(files[0] ? files[0] : "");
    log("the file picker of the system: %s", SDL_GetError());
    choose_here();
}

#ifndef __ANDROID__  // platforms/android/folders.cpp
bool open_folder_picker(const fs::path& from) { return SDL_ShowOpenFolderDialog(chosen_by_sdl, nullptr, nullptr, from.string().c_str(), false), true; }
#endif

static void choose(FileWanted wanted) {
    if (g_choosing.exchange(true)) return;
    g_asked = std::move(wanted);
    if (!g_system_picker) return choose_here();
    if (g_asked->folder) {
        if (!open_folder_picker(g_asked->from)) choose_here();
        return;
    }
    static std::string name, pattern, from, all;  // These must stay valid until the dialog is closed.
    static SDL_DialogFileFilter kFilters[2];
    name = g_asked->kind, pattern = g_asked->extensions, from = g_asked->from.string(), all = tr("todos os arquivos", "all files");
    // Needed for files without an extension, like Linux executables.
    kFilters[0] = {name.c_str(), pattern.c_str()}, kFilters[1] = {all.c_str(), "*"};
    SDL_ShowOpenFileDialog(chosen_by_sdl, nullptr, nullptr, kFilters, 2, from.c_str(), false);
}
void choose_file(const std::string& kind, const std::string& extensions, const fs::path& from) { choose({false, kind, extensions, from}); }
void choose_folder(const fs::path& from) { choose({true, "", "", from}); }

bool open_in_system(const std::string& url) {
    if (SDL_OpenURL(url.c_str())) return true;
    return log("%s: %s", url.c_str(), SDL_GetError()), false;
}

bool list_folder(const fs::path& folder, const std::function<void(const fs::path::value_type* name, Inside what)>& each) {
#ifdef _WIN32
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code failed;
        const auto type = it->symlink_status(failed).type();
        const Inside what = type == fs::file_type::directory ? Inside::Folder : type == fs::file_type::regular ? Inside::File : type == fs::file_type::symlink ? Inside::Link : Inside::Other;
        each(it->path().filename().c_str(), what);
    }
    return !ec;
#else
    DIR* const dir = opendir(folder.c_str());
    if (!dir) return false;
    while (const dirent* e = readdir(dir)) {
        const char* const name = e->d_name;
        if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) continue;
        unsigned char type = e->d_type;
        if (struct stat s{}; type == DT_UNKNOWN && fstatat(dirfd(dir), name, &s, AT_SYMLINK_NOFOLLOW) == 0)  // Some file systems don't say.
            type = S_ISDIR(s.st_mode) ? DT_DIR : S_ISREG(s.st_mode) ? DT_REG : S_ISLNK(s.st_mode) ? DT_LNK : DT_UNKNOWN;
        each(name, type == DT_DIR ? Inside::Folder : type == DT_REG ? Inside::File : type == DT_LNK ? Inside::Link : Inside::Other);
    }
    closedir(dir);
    return true;
#endif
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

fs::path real_path(const fs::path& p) {
    std::error_code ec;
    const fs::path out = fs::canonical(p, ec);
    return ec ? p : out;
}

void open_folder(const fs::path& folder) {
#ifdef _WIN32
    open_in_system("file:///" + folder.generic_string());
#else
    open_in_system("file://" + folder.string());
#endif
}

#ifdef _WIN32
int exit_code(int64_t process) {
    DWORD code = DWORD(-1);
    if (const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(process))) GetExitCodeProcess(h, &code), CloseHandle(h);
    return int(code);
}

std::string registry_text(const char* key, const char* name) {
    wchar_t text[1024];
    DWORD size = sizeof text;
    if (RegGetValueW(HKEY_CURRENT_USER, fs::path(key).c_str(), fs::path(name).c_str(), RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS) return "";
    return fs::path(text).string();
}

uint32_t registry_number(const char* key, const char* name) {
    DWORD number = 0, size = sizeof number;
    return RegGetValueW(HKEY_CURRENT_USER, fs::path(key).c_str(), fs::path(name).c_str(), RRF_RT_REG_DWORD, nullptr, &number, &size) == ERROR_SUCCESS ? number : 0;
}

int share_monitor(void* window, bool whole) {
    const HWND w = static_cast<HWND>(window);
    MONITORINFO on{};
    on.cbSize = sizeof on;
    RECT at{};
    if (!w || IsIconic(w) || !GetWindowRect(w, &at) || !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &on)) return 0;
    RECT full = on.rcMonitor;
    if (whole && EqualRect(&at, &full)) SetWindowPos(w, nullptr, full.left, full.top - 1, full.right - full.left, full.bottom - full.top + 1, SWP_NOZORDER | SWP_NOACTIVATE), GetWindowRect(w, &at);
    --full.top;
    const bool hidden = EqualRect(&at, &full);
    // The taskbar would come over it while a PC game shown in it has the focus.
    static bool marked = false;
    static ITaskbarList2* bar = [] {
        ITaskbarList2* made = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made))) && FAILED(made->HrInit())) made->Release(), made = nullptr;
        return made;
    }();
    if (bar && hidden != marked) bar->MarkFullscreenWindow(w, marked = hidden);
    return hidden;
}
bool is_running(int64_t process, const std::string& program) {
    const HANDLE h = process > 0 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, DWORD(process)) : nullptr;
    if (!h) return false;
    wchar_t file[MAX_PATH * 2];
    DWORD size = DWORD(std::size(file));
    const bool same = WaitForSingleObject(h, 0) == WAIT_TIMEOUT && QueryFullProcessImageNameW(h, 0, file, &size) && _wcsicmp(fs::path(file).stem().c_str(), fs::path(program).c_str()) == 0;
    CloseHandle(h);
    return same;
}
#else
int share_monitor(void*, bool) { return 0; }
bool is_running(const std::string& program) {
    std::error_code ec;
    // These files report no size, so read them by line.
    for (auto it = fs::directory_iterator("/proc", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::ifstream comm(it->path() / "comm");
        if (std::string name; std::getline(comm, name) && name == program) return true;
    }
    return false;
}
#endif

#ifdef _WIN32
bool LocalLink::open(const std::string& name, const std::vector<std::string>&) {
    close();
    HANDLE pipe = CreateFileA(("\\\\.\\pipe\\" + name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return false;
    handle_ = reinterpret_cast<intptr_t>(pipe);
    return true;
}
void LocalLink::close() {
    if (handle_ != kNone) CloseHandle(reinterpret_cast<HANDLE>(handle_));
    handle_ = kNone;
}
bool LocalLink::send(const std::string& bytes) {
    DWORD wrote = 0;
    if (handle_ != kNone && WriteFile(reinterpret_cast<HANDLE>(handle_), bytes.data(), DWORD(bytes.size()), &wrote, nullptr) && wrote == bytes.size()) return true;
    return close(), false;
}
bool LocalLink::receive(std::string& into) {
    const HANDLE pipe = reinterpret_cast<HANDLE>(handle_);
    for (DWORD ready = 0;;) {
        if (handle_ == kNone || !PeekNamedPipe(pipe, nullptr, 0, nullptr, &ready, nullptr)) return close(), false;
        if (!ready) return true;
        char chunk[4096];
        DWORD got = 0;
        if (!ReadFile(pipe, chunk, std::min<DWORD>(ready, sizeof chunk), &got, nullptr) || !got) return close(), false;
        into.append(chunk, got);
    }
}
int process_id() { return int(GetCurrentProcessId()); }
bool wait_for_end(int process) {
    const HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(process));
    if (!h) return true;
    const bool ended = WaitForSingleObject(h, 60'000) == WAIT_OBJECT_0;
    CloseHandle(h);
    return ended;
}
#else
bool LocalLink::open(const std::string& name, const std::vector<std::string>& folders) {
    close();
    std::vector<std::string> roots;
    for (const char* var : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"})
        if (const char* v = std::getenv(var); v && *v) roots.emplace_back(v);
    roots.emplace_back("/tmp");
    for (const std::string& root : roots)
        for (size_t i = 0; i <= folders.size(); ++i) {
            const std::string path = root + "/" + (i ? folders[i - 1] + "/" : "") + name;
            sockaddr_un at{};
            if (path.size() >= sizeof at.sun_path) continue;
            at.sun_family = AF_UNIX;
            std::memcpy(at.sun_path, path.c_str(), path.size() + 1);
            const int s = socket(AF_UNIX, SOCK_STREAM, 0);
            if (s < 0) return false;
            fcntl(s, F_SETFD, FD_CLOEXEC);
            // Local socket, so this doesn't block.
            if (connect(s, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0) {
                fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
                return handle_ = s, true;
            }
            ::close(s);
        }
    return false;
}
void LocalLink::close() {
    if (handle_ != kNone) ::close(int(handle_));
    handle_ = kNone;
}
bool LocalLink::send(const std::string& bytes) {
#ifdef MSG_NOSIGNAL
    constexpr int kQuiet = MSG_NOSIGNAL;  // Don't raise SIGPIPE if the other side is gone.
#else
    constexpr int kQuiet = 0;
#endif
    for (size_t at = 0; handle_ != kNone && at < bytes.size();) {
        const ssize_t n = ::send(int(handle_), bytes.data() + at, bytes.size() - at, kQuiet);
        if (n <= 0) break;
        at += size_t(n);
        if (at == bytes.size()) return true;
    }
    return close(), false;
}
bool LocalLink::receive(std::string& into) {
    for (char chunk[4096]; handle_ != kNone;) {
        const ssize_t n = ::recv(int(handle_), chunk, sizeof chunk, 0);
        if (n > 0) into.append(chunk, size_t(n));
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return true;
        else break;
    }
    return close(), false;
}
int process_id() { return int(getpid()); }
bool wait_for_end(int process) {
    for (int i = 0; i < 600; ++i, ::usleep(100'000))
        if (::kill(process, 0) != 0) return true;
    return false;
}
#endif
std::string base64(const std::string& in) {
    static const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        uint32_t n = uint8_t(in[i]) << 16 | (i + 1 < in.size() ? uint8_t(in[i + 1]) << 8 : 0) | (i + 2 < in.size() ? uint8_t(in[i + 2]) : 0);
        out += digits[n >> 18 & 63], out += digits[n >> 12 & 63];
        out += i + 1 < in.size() ? digits[n >> 6 & 63] : '=';
        out += i + 2 < in.size() ? digits[n & 63] : '=';
    }
    return out;
}

std::string from_base64(const std::string& in) {
    std::string out;
    uint32_t bits = 0;
    int have = 0;
    for (const char ch : in) {
        const int v = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52 : ch == '+' ? 62 : ch == '/' ? 63 : -1;
        if (v < 0) break;
        bits = bits << 6 | uint32_t(v), have += 6;
        if (have >= 8) have -= 8, out += char(bits >> have & 255);
    }
    return out;
}

}  // namespace catui
