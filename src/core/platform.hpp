// Files, folders and time. Everything that depends on the system stays in platform.cpp.
#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace catui {
namespace fs = std::filesystem;

std::optional<std::vector<uint8_t>> read_file(const fs::path& path);
// Calls `each` with the name of everything in a folder and what it is, without asking the disk
// about each file. Much faster than directory_iterator for large folders. False if it can't be read.
enum class Inside { File, Folder, Link, Other };
bool list_folder(const fs::path& folder, const std::function<void(const fs::path::value_type* name, Inside what)>& each);
std::string read_text(const fs::path& path);  // Returns an empty string if the file is missing.
// flush: make sure it survives a power loss. Slow, so not for the main thread.
bool write_file(const fs::path& path, const void* data, size_t size, bool flush = false);
// Flushed, on another thread. Don't mix with write_file on the same file.
void write_later(const fs::path& path, std::string data);
void finish_writes();  // call before deleting these files
// Named lock shared between CATui processes, like the active profile or a running emulator.
// Released automatically when the process exits.
class Hold {
public:
    Hold() = default;
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
    ~Hold() { release(); }
    // what may only contain letters and digits. Returns false if another process holds the lock.
    bool take(const std::string& what);
    void release();
    static bool taken(const std::string& what) { return !Hold().take(what); }

private:
#ifdef _WIN32
    void* file_ = nullptr;
#else
    int file_ = -1;
#endif
};
// Memory mapped file, for files that are too big to load, like animation frames.
class MappedFile {
public:
    MappedFile() = default;
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&& o) noexcept { *this = std::move(o); }
    MappedFile& operator=(MappedFile&& o) noexcept;
    ~MappedFile() { close(); }
    bool open(const fs::path& path);  // Returns false if the file is empty or can't be read.
    void close();
    const uint8_t* data() const { return data_; }
    size_t size() const { return size_; }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    void* handle_ = nullptr;
};

// Next to the executable, or in the source tree for development builds.
fs::path asset_path(const std::string& name);
fs::path config_dir();
fs::path data_dir();
inline constexpr const char* kOldFolder = "catui2";  // Name of both folders in 1.0.0.
void find_folders();  // Call after renaming them. Not thread safe.
fs::path home_dir();
fs::path self_path();
// Path of another CATui executable, like "catui_party".
fs::path beside(const std::string& program);

std::string clock_text();
// Local time of the next UTC midnight, when the server resets its daily limit.
std::string midnight_text();

// Shown on the about page. Read once. Fields are empty when unknown.
struct SystemInfo {
    std::string os, cpu, memory, arch, runtime;
};
const SystemInfo& system_info();
std::string user_name();  // Name of the system account, or an empty string.
bool system_portuguese();
bool portuguese();
void set_portuguese(bool on);

// Opens the file manager over the current screen (App::pick_files), or the picker of the system if the
// player prefers it. kind says what is wanted ("Pictures") and
// extensions which files ("png;jpg"). The result is returned by take_chosen_file().
void choose_file(const std::string& kind, const std::string& extensions, const fs::path& from);
void choose_folder(const fs::path& from);
inline void choose_image_file() { choose_file("Pictures", "png;jpg;jpeg;bmp", home_dir() / "Pictures"); }
std::string take_chosen_file();
bool choosing_file();
struct FileWanted {
    bool folder = false;
    std::string kind, extensions;
    fs::path from;
};
std::optional<FileWanted> take_file_wanted();  // For the file manager, once for each request.
void end_choosing(const std::string& path, const std::string& trouble = "");  // Empty if the player gave up.
std::string take_choosing_trouble();  // Why the last picker gave nothing, or an empty string.
// If it can't be opened, the file manager is used anyway.
void use_system_picker(bool on);
bool open_folder_picker(const fs::path& from);  // Of the system. False if there is none.
void open_in_system(const std::string& url);
void open_folder(const fs::path& folder);
std::string lower(std::string s);  // ASCII only.
fs::path real_path(const fs::path& p);  // Without links, or as it is if that fails.
// On Windows, full screen is always a borderless window: one that covers the monitor exactly is given
// the monitor alone by the graphics card, so this one (an HWND, `whole` in full screen) also has a line
// above it, out of sight. Returns how many lines that is, 0 on other systems. Called in each frame.
int share_monitor(void* window, bool whole);
#ifdef _WIN32
// Exit code of a finished process whose handle is still open, or -1 if unknown.
int exit_code(int64_t process);
// Text of the current user's registry, or an empty string.
std::string registry_text(const char* key, const char* name);
uint32_t registry_number(const char* key, const char* name);  // 0 if there is none.
// Checks that a process id still belongs to a program of this name (without .exe).
bool is_running(int64_t process, const std::string& program);
#else
bool is_running(const std::string& program);  // Any process with this name, of up to 15 characters.
#endif

// Non-blocking connection to another local program, like Discord's "discord-ipc-0". Uses a Unix
// socket, searched for in XDG_RUNTIME_DIR, TMPDIR, /tmp and the given subfolders, or a named pipe
// on Windows.
class LocalLink {
public:
    LocalLink() = default;
    LocalLink(const LocalLink&) = delete;
    LocalLink& operator=(const LocalLink&) = delete;
    ~LocalLink() { close(); }
    bool open(const std::string& name, const std::vector<std::string>& folders = {});
    bool is_open() const { return handle_ != kNone; }
    void close();
    bool send(const std::string& bytes);  // Closes the connection if not everything could be sent.
    // Appends the received data. Returns false if the connection was closed.
    bool receive(std::string& into);

private:
    static constexpr intptr_t kNone = -1;
    intptr_t handle_ = kNone;
};
int process_id();
bool wait_for_end(int process);  // Waits up to a minute. Returns false on timeout.

std::string base64(const std::string& bytes);
std::string from_base64(const std::string& text);

// Reserves stdout for a protocol. Everything else that prints to it goes to stderr instead.
std::FILE* take_stdout();

// Windows only: attaches to the parent console. If there is none and this is the main window, logs
// to logs/catui.txt.
void find_terminal(bool window);

void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

inline const char* tr(const char* pt, const char* en) { return portuguese() ? pt : en; }

}  // namespace catui
