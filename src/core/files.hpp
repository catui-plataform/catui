// The files of the player: listing folders, drives, the trash, and jobs that copy, move, zip and delete
// on their own thread.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/platform.hpp"

namespace catui {

struct FileEntry {
    fs::path path;
    std::string name;
    bool folder = false, hidden = false;
    uint64_t bytes = 0;
    int64_t time = 0;
    int items = -1;  // Inside a folder. -1 if it can't be read.
    std::vector<fs::path> some;  // The first few of them.
    fs::path from;  // Only in the trash: where it was.
};

int64_t file_seconds(fs::file_time_type t);
// False if the folder can't be read.
bool list_folder(const fs::path& folder, std::vector<FileEntry>& out);
// Everything inside that matches, up to `most`. stop is checked between files.
std::vector<FileEntry> search_files(const fs::path& folder, const std::function<bool(const fs::path&)>& matches, size_t most, const std::atomic<bool>& stop);
struct Weighed {
    uint64_t bytes = 0;
    int files = 0;
};
Weighed weigh_files(const std::vector<fs::path>& files, const std::atomic<bool>& stop);

struct Volume {
    enum Kind { Disk, Stick, Card } kind = Disk;
    fs::path root;
    std::string name;  // Empty for the main one.
    uint64_t size = 0, free = 0;
};
std::vector<Volume> volumes();
enum class UserFolder { Downloads, Pictures, Music, Videos, Documents };
fs::path user_folder(UserFolder which);  // Empty if there is none.

// "name (2).ext" if it's already taken.
fs::path free_name(const fs::path& wanted);
// Same file, or inside of it.
bool is_within(const fs::path& path, const fs::path& folder);
std::string clean_file_name(const std::string& name);  // Without what no system accepts. May be empty.

// The trash of the desktop on Linux (freedesktop.org). Other systems have none that programs can
// restore from, so there it's a folder of our own with the same layout, one per drive.
bool trash_file(const fs::path& file, fs::path& placed);
std::vector<FileEntry> list_trash();
bool restore_file(const fs::path& trashed, fs::path& placed);
bool is_trash(const std::string& folder_name);

struct FileTask {
    enum What { Copy, Move, Zip, Unzip, Erase } what = Copy;
    enum Clash { KeepBoth, Replace, Skip } clash = KeepBoth;
    std::vector<fs::path> files;
    fs::path to;  // Folder, or the new file for Zip.
};
struct FileResult {
    FileTask task;
    int done = 0, failed = 0;
    bool stopped = false;
    std::string trouble;
    // Where each file was and where it is now.
    std::vector<std::pair<fs::path, fs::path>> placed;
};

// One job at a time. Files are written with a temporary name, so stopping never leaves half of one.
class FileJob {
public:
    ~FileJob() { finish(); }
    bool start(FileTask task);  // False if there is one already.
    bool running() const { return running_; }
    const FileTask& task() const { return task_; }
    float progress() const;
    void stop() { stop_ = true; }
    void finish();  // Stops it and waits.
    std::optional<FileResult> take();  // Once, when it ends.
    void wait();

private:
    void run();
    bool step(uint64_t bytes) { return done_ += bytes, !stop_; }
    bool copy(const fs::path& from, const fs::path& to);
    bool place(const fs::path& from, const fs::path& to, bool move);
    void zip();
    void unzip(const fs::path& file);
    void erase(const fs::path& file);
    void fail(const std::string& why);
    FileTask task_;
    FileResult result_;
    std::thread thread_;
    std::atomic<bool> running_{false}, stop_{false}, ready_{false};
    std::atomic<uint64_t> done_{0}, total_{0};
};

}  // namespace catui
