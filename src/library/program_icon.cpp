#include "library/program_icon.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

#include "core/windows_program.hpp"

namespace catui {
namespace {

// A picture of an icon without the header of a file: the colours from the bottom up, then a mask.
Image plain(const ProgramBytes& b) {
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
    constexpr uint32_t kEnough = 128, kLeast = 32;
    ProgramResources all(program);
    const ProgramBytes group = all.get(ProgramResources::kIconGroup, 0);
    uint32_t best = 0, id = 0, depth = 0;
    for (uint32_t i = 0; i < group.u16(4); ++i) {
        const size_t at = 6 + size_t(i) * 14;
        if (at + 14 > group.all.size()) break;
        const uint32_t said = group.number(at, 1), wide = said ? said : 256, bits = group.u16(at + 6);
        const bool better = best < kEnough ? wide > best : wide >= kEnough && wide < best;
        if (wide >= kLeast && (better || (wide == best && bits > depth))) best = wide, id = group.u16(at + 12), depth = bits;
    }
    if (!id) return {};
    const ProgramBytes one = all.get(ProgramResources::kIcon, id);
    return one.all.starts_with("\x89PNG") ? image_of(one.all) : plain(one);
}

}  // namespace catui
