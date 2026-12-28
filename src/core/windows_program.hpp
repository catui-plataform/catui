// Windows programs and libraries (.exe, .dll) read as files, the same on any system.
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace catui {

bool is_windows_program(const std::filesystem::path& file);

// Part of a file, which could be damaged. Numbers outside of it are 0.
struct ProgramBytes {
    std::string all;
    uint32_t number(size_t at, size_t size) const;
    uint32_t u16(size_t at) const { return number(at, 2); }
    uint32_t u32(size_t at) const { return number(at, 4); }
};

// Resources of a program: folders by kind, id and language. Only reads what is asked for.
class ProgramResources {
public:
    static constexpr uint32_t kIcon = 3, kData = 10, kIconGroup = 14;
    explicit ProgramResources(const std::filesystem::path& program);
    // The one with that id, or the first of its kind if it's 0. Empty if there is none.
    ProgramBytes get(uint32_t kind, uint32_t id);

private:
    ProgramBytes read(uint64_t at, size_t size);
    ProgramBytes part(uint32_t at, uint32_t size);
    bool inside(uint32_t& at, uint32_t want);
    std::ifstream file_;
    uint32_t memory_ = 0, size_ = 0, begins_ = 0;  // The section, in memory and in the file.
};

}  // namespace catui
