// Reads the sectors of a disc image in the CHD format (version 5), enough to know which game it is. Only the
// start of the disc is meant to be read, a hunk at a time. Follows chd.cpp and chdcodec.cpp of MAME.
#pragma once
#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace catui {

class Chd {
public:
    static bool is(const std::string& head) { return head.compare(0, 8, "MComprHD") == 0; }
    explicit Chd(std::ifstream& in);
    // 2048 bytes of data, without the headers of a CD. Empty if it can't be read, as with a codec we don't have.
    std::string sector(uint32_t n);

private:
    struct Hunk {
        uint64_t at = 0;
        uint32_t size = 0;
        uint8_t kind = 0;
    };
    bool read_map(uint64_t at);
    std::string hunk(uint32_t n, int depth = 0);
    std::ifstream& in_;
    uint32_t codecs_[4] = {}, hunk_size_ = 0, unit_ = 0;
    std::vector<Hunk> hunks_;
    std::map<uint32_t, std::string> read_;
    int start_ = -1;  // Of the data in the sector of a CD.
};

}  // namespace catui
