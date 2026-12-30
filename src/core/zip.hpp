// Reads and writes zip files as a stream, so a disc image never has to fit in memory.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace catui {

namespace fs = std::filesystem;

// Called with the bytes just processed. Return false to stop.
using ZipStep = std::function<bool(uint64_t)>;

struct ZipEntry {
    std::string name;  // UTF-8, with / between folders and at the end of one.
    uint64_t packed = 0, size = 0, at = 0;  // at: position of its local header.
    uint32_t crc = 0;
    uint16_t method = 0, flags = 0;
    int64_t time = 0;
    bool wide = false;  // Written with 64 bit sizes.
    bool folder() const { return !name.empty() && name.back() == '/'; }
};

// Empty if it isn't a zip or is damaged.
std::optional<std::vector<ZipEntry>> read_zip(const fs::path& file);
// False if it was stopped, damaged, encrypted, or `out` failed.
bool unzip_entry(std::ifstream& in, const ZipEntry& entry, std::ostream& out, const ZipStep& step);
// Without anything that would leave the folder it's extracted to. Empty if nothing is left.
fs::path safe_zip_path(const std::string& name);

class ZipWriter {
public:
    explicit ZipWriter(const fs::path& file) : out_(file, std::ios::binary) {}
    bool add_folder(std::string name, int64_t time);
    bool add(const std::string& name, const fs::path& file, int64_t time, const ZipStep& step);
    bool finish();

private:
    void header(const ZipEntry& e, bool central);
    std::ofstream out_;
    std::vector<ZipEntry> entries_;
};

}  // namespace catui
