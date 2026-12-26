// zlib compression for network data. The implementation is in gfx/stb.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace catui {

std::string packed(const std::vector<uint8_t>& bytes);
// Returns an empty vector if the data is invalid or larger than `most`.
std::vector<uint8_t> unpacked(const std::string& small, size_t most);

// FNV-1a over 8 bytes at a time. Not cryptographic.
inline uint64_t fingerprint(const void* data, size_t size) {
    const auto* at = static_cast<const uint8_t*>(data);
    uint64_t h = 14695981039346656037ull;
    for (; size >= 8; at += 8, size -= 8) {
        uint64_t eight;
        __builtin_memcpy(&eight, at, 8);
        h = (h ^ eight) * 1099511628211ull, h ^= h >> 29;
    }
    for (; size; ++at, --size) h = (h ^ *at) * 1099511628211ull;
    return h;
}

}  // namespace catui
