// Reads the sectors of a disc image: plain (.iso), raw (.bin) or compressed (.cso, .chd).
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct _chd_file;

namespace catui {

// Empty past the end, shorter near it.
std::string read_at(std::ifstream& in, uint64_t at, size_t size);
uint32_t le32(const std::string& b, size_t at);

class DiscImage {
public:
    struct Track {
        uint32_t start = 0, size = 0;  // In sectors, without the gap before it.
        bool data = true;
        uint64_t at = 0;  // Where it is in the CHD, in sectors.
    };

    explicit DiscImage(std::ifstream in);
    explicit DiscImage(const std::filesystem::path& file) : DiscImage(std::ifstream(file, std::ios::binary)) {}
    DiscImage(const DiscImage&) = delete;
    DiscImage& operator=(const DiscImage&) = delete;

    bool iso() { return sector(16).compare(0, 6, "\1CD001") == 0; }
    std::string sector(uint32_t n);  // 2048 bytes of data, or empty.
    std::string sectors(uint32_t from, size_t size);
    // Contents of a file or folder in the root of the disc, up to `most` bytes.
    std::string find(std::string_view wanted, size_t most);
    // Only a CHD has them all. The others count as a single one of unknown size.
    const std::vector<Track>& tracks() const { return tracks_; }

private:
    struct Close {
        void operator()(_chd_file* chd) const;
    };
    void open_chd();
    std::string from_chd(uint32_t n);
    std::string from_cso(uint32_t n);

    std::ifstream in_;
    std::unique_ptr<_chd_file, Close> chd_;
    std::vector<Track> tracks_{Track{}};
    uint32_t block_ = 0, unit_ = 0;  // Size of a compressed block, and of a sector of the CHD.
    int align_ = 0, raw_ = 0;  // raw_: where the data of a raw sector starts.
    std::string last_;  // Last block read.
    uint64_t last_is_ = ~0ull;
};

}  // namespace catui
