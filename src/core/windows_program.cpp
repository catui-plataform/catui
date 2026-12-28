#include "core/windows_program.hpp"

#include <algorithm>

namespace catui {

namespace {
constexpr uint32_t kFolder = 0x80000000, kMost = 4 << 20;
}

bool is_windows_program(const std::filesystem::path& file) {
    char head[2] = {};
    return std::ifstream(file, std::ios::binary).read(head, 2) && head[0] == 'M' && head[1] == 'Z';
}

uint32_t ProgramBytes::number(size_t at, size_t size) const {
    uint32_t n = 0;
    if (at > all.size() || size > all.size() - at) return 0;
    for (size_t i = 0; i < size; ++i) n |= uint32_t(uint8_t(all[at + i])) << (8 * i);
    return n;
}

ProgramResources::ProgramResources(const std::filesystem::path& program) : file_(program, std::ios::binary) {
    const ProgramBytes head = read(0, 4096);
    const size_t pe = head.u32(60), sections = pe + 24 + head.u16(pe + 20);
    if (head.all.compare(0, 2, "MZ") != 0 || pe > head.all.size() || head.all.compare(pe, 4, std::string("PE\0\0", 4)) != 0) return;
    for (size_t i = 0; i < head.u16(pe + 6); ++i)
        if (const size_t at = sections + i * 40; at + 40 <= head.all.size() && head.all.compare(at, 6, std::string(".rsrc\0", 6)) == 0)
            memory_ = head.u32(at + 12), size_ = head.u32(at + 16), begins_ = head.u32(at + 20);
}

ProgramBytes ProgramResources::get(uint32_t kind, uint32_t id) {
    uint32_t at = 0;
    for (const uint32_t want : {kind, id, 0u})
        if (!inside(at, want)) return {};
    const ProgramBytes where = part(at, 8);
    return part(where.u32(0) - memory_, where.u32(4));
}

ProgramBytes ProgramResources::read(uint64_t at, size_t size) {
    ProgramBytes out{std::string(size, '\0')};
    file_.clear(), file_.seekg(std::streamoff(at)), file_.read(out.all.data(), std::streamsize(size));
    return out.all.resize(size_t(std::max<std::streamsize>(0, file_.gcount()))), out;
}
ProgramBytes ProgramResources::part(uint32_t at, uint32_t size) {
    return at < size_ && size <= std::min(kMost, size_ - at) ? read(uint64_t(begins_) + at, size) : ProgramBytes{};
}
bool ProgramResources::inside(uint32_t& at, uint32_t want) {
    const ProgramBytes head = part(at, 16);
    const uint32_t many = head.u16(12) + head.u16(14);
    const ProgramBytes all = part(at + 16, many * 8);
    for (uint32_t i = 0; i < many && !all.all.empty(); ++i)
        if (!want || all.u32(i * 8) == want) return at = all.u32(i * 8 + 4) & ~kFolder, true;
    return false;
}

}  // namespace catui
