#include "library/program_icon.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>

namespace catui {
namespace {

// Numbers of a file, which can say anything. Out of it they are 0.
struct Bytes {
    std::string all;
    uint32_t number(size_t at, size_t size) const {
        uint32_t n = 0;
        if (at > all.size() || size > all.size() - at) return 0;
        for (size_t i = 0; i < size; ++i) n |= uint32_t(uint8_t(all[at + i])) << (8 * i);
        return n;
    }
    uint32_t u16(size_t at) const { return number(at, 2); }
    uint32_t u32(size_t at) const { return number(at, 4); }
};

// The section of a program with its resources: folders inside of folders, by kind, name and language.
class Resources {
public:
    explicit Resources(const std::filesystem::path& program) : file_(program, std::ios::binary) {
        const Bytes head = read(0, 4096);
        const size_t pe = head.u32(60), sections = pe + 24 + head.u16(pe + 20);
        if (head.all.compare(0, 2, "MZ") != 0 || pe > head.all.size() || head.all.compare(pe, 4, std::string("PE\0\0", 4)) != 0) return;
        for (size_t i = 0; i < head.u16(pe + 6); ++i)
            if (const size_t at = sections + i * 40; at + 40 <= head.all.size() && head.all.compare(at, 6, std::string(".rsrc\0", 6)) == 0)
                memory_ = head.u32(at + 12), size_ = head.u32(at + 16), begins_ = head.u32(at + 20);
    }
    // The one with that number, or the first of its kind if it's 0.
    Bytes get(uint32_t kind, uint32_t id) {
        uint32_t at = 0;
        for (const uint32_t want : {kind, id, 0u})
            if (!inside(at, want)) return {};
        const Bytes where = part(at, 8);
        return part(where.u32(0) - memory_, where.u32(4));
    }

private:
    static constexpr uint32_t kFolder = 0x80000000, kMost = 4 << 20;
    Bytes read(uint64_t at, size_t size) {
        Bytes out{std::string(size, '\0')};
        file_.clear(), file_.seekg(std::streamoff(at)), file_.read(out.all.data(), std::streamsize(size));
        return out.all.resize(size_t(std::max<std::streamsize>(0, file_.gcount()))), out;
    }
    Bytes part(uint32_t at, uint32_t size) { return at < size_ && size <= std::min(kMost, size_ - at) ? read(uint64_t(begins_) + at, size) : Bytes{}; }
    bool inside(uint32_t& at, uint32_t want) {
        const Bytes head = part(at, 16);
        const uint32_t many = head.u16(12) + head.u16(14);
        const Bytes all = part(at + 16, many * 8);
        for (uint32_t i = 0; i < many && !all.all.empty(); ++i)
            if (!want || all.u32(i * 8) == want) return at = all.u32(i * 8 + 4) & ~kFolder, true;
        return false;
    }
    std::ifstream file_;
    uint32_t memory_ = 0, size_ = 0, begins_ = 0;
};

// A picture of an icon without the header of a file: the colours from the bottom up, then a mask.
Image plain(const Bytes& b) {
    constexpr int kLargest = 512;
    const size_t head = b.u32(0);
    const int w = int(b.u32(4)), h = int(b.u32(8)) / 2, bits = int(b.u16(14));
    if (head < 40 || w < 1 || h < 1 || w > kLargest || h > kLargest || (bits != 32 && bits != 24 && bits != 8)) return {};
    const size_t colours = bits == 8 ? (b.u32(32) ? std::min(256u, b.u32(32)) : 256) : 0;
    const size_t line = size_t(w * bits + 31) / 32 * 4, mask_line = size_t(w + 31) / 32 * 4, from = head + colours * 4, mask = from + line * size_t(h);
    if (b.all.size() < mask) return {};
    Image out(w, h);
    bool any = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t row = size_t(h - 1 - y), at = from + row * line + size_t(x) * size_t(bits) / 8;
            const uint32_t c = bits == 8 ? b.u32(head + b.number(at, 1) * 4) : b.number(at, size_t(bits) / 8);
            const bool clear = b.number(mask + row * mask_line + size_t(x) / 8, 1) >> (7 - x % 8) & 1;
            const uint32_t alpha = bits == 32 ? c >> 24 : clear ? 0 : 255;
            any = any || alpha;
            out.at(x, y) = (c >> 16 & 255) | (c & 0xff00) | (c & 255) << 16 | alpha << 24;
        }
    return any ? out : Image();
}

}  // namespace

Image program_icon(const std::filesystem::path& program) {
    constexpr uint32_t kIcon = 3, kGroup = 14, kEnough = 128, kLeast = 32;
    Resources all(program);
    const Bytes group = all.get(kGroup, 0);
    uint32_t best = 0, id = 0, depth = 0;
    for (uint32_t i = 0; i < group.u16(4); ++i) {
        const size_t at = 6 + size_t(i) * 14;
        if (at + 14 > group.all.size()) break;
        const uint32_t said = group.number(at, 1), wide = said ? said : 256, bits = group.u16(at + 6);
        const bool better = best < kEnough ? wide > best : wide >= kEnough && wide < best;
        if (wide >= kLeast && (better || (wide == best && bits > depth))) best = wide, id = group.u16(at + 12), depth = bits;
    }
    if (!id) return {};
    const Bytes one = all.get(kIcon, id);
    return one.all.starts_with("\x89PNG") ? image_of(one.all) : plain(one);
}

}  // namespace catui
