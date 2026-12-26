#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"
#include "stb_truetype.h"

#include "core/pack.hpp"

namespace catui {

std::string packed(const std::vector<uint8_t>& bytes) {
    int size = 0;
    unsigned char* small = stbi_zlib_compress(const_cast<unsigned char*>(bytes.data()), int(bytes.size()), &size, 5);
    if (!small) return "";
    std::string out(reinterpret_cast<const char*>(small), size_t(size));
    STBIW_FREE(small);
    return out;
}

std::vector<uint8_t> unpacked(const std::string& small, size_t most) {
    int size = 0;
    char* whole = stbi_zlib_decode_malloc(small.data(), int(small.size()), &size);
    if (!whole) return {};
    std::vector<uint8_t> out;
    if (size > 0 && size_t(size) <= most) out.assign(whole, whole + size);
    stbi_image_free(whole);
    return out;
}

}  // namespace catui
