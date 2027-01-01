#include "library/disc.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "libchdr/chd.h"
#include "stb_image.h"

namespace catui {
namespace {

constexpr uint32_t kFrame = 2352 + 96;  // A sector of a CD and its subcode.
constexpr uint32_t kLargestBlock = 1 << 20;
const std::string kSync("\0\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\0", 12);  // Start of a raw sector.

// Where its data starts.
size_t start_of(const std::string& raw) { return raw.compare(0, kSync.size(), kSync) != 0 ? 0 : raw.size() > 15 && raw[15] == 2 ? 24 : 16; }

const core_file_callbacks kFile = {
    [](void* in) -> uint64_t {
        auto& file = *static_cast<std::ifstream*>(in);
        file.clear(), file.seekg(0, std::ios::end);
        return uint64_t(file.tellg());
    },
    [](void* to, size_t size, size_t count, void* in) -> size_t {
        auto& file = *static_cast<std::ifstream*>(in);
        file.read(static_cast<char*>(to), std::streamsize(size * count));
        return size ? size_t(file.gcount()) / size : 0;
    },
    [](void*) { return 0; },
    [](void* in, int64_t at, int from) {
        auto& file = *static_cast<std::ifstream*>(in);
        file.clear(), file.seekg(std::streamoff(at), from == SEEK_SET ? std::ios::beg : from == SEEK_CUR ? std::ios::cur : std::ios::end);
        return file ? 0 : -1;
    }};

}  // namespace

std::string read_at(std::ifstream& in, uint64_t at, size_t size) {
    std::string out(size, '\0');
    in.clear(), in.seekg(std::streamoff(at)), in.read(out.data(), std::streamsize(size));
    out.resize(size_t(in.gcount()));
    return out;
}

uint32_t le32(const std::string& b, size_t at) {
    return at + 4 <= b.size() ? uint32_t(uint8_t(b[at])) | uint32_t(uint8_t(b[at + 1])) << 8 | uint32_t(uint8_t(b[at + 2])) << 16 | uint32_t(uint8_t(b[at + 3])) << 24 : 0;
}

void DiscImage::Close::operator()(_chd_file* chd) const { chd_close(chd); }

DiscImage::DiscImage(std::ifstream in) : in_(std::move(in)) {
    const std::string head = read_at(in_, 0, 24);
    if (head.compare(0, 8, "MComprHD") == 0) open_chd();
    else if (head.compare(0, 4, "CISO") == 0) {
        block_ = le32(head, 16), align_ = head.size() > 21 ? uint8_t(head[21]) : 0;
        // Version 2 has other compressions.
        if (head.size() < 24 || head[20] > 1 || block_ < 2048 || block_ % 2048 || block_ > kLargestBlock || align_ > 31) tracks_.clear();
    } else raw_ = int(start_of(head));
}

void DiscImage::open_chd() {
    tracks_.clear();
    chd_file* chd = nullptr;
    if (chd_open_core_file_callbacks(&kFile, &in_, CHD_OPEN_READ, nullptr, &chd) != CHDERR_NONE) return;
    chd_.reset(chd);
    const chd_header& head = *chd_get_header(chd);
    block_ = head.hunkbytes, unit_ = head.unitbytes;
    if (!block_ || block_ > kLargestBlock || !unit_ || block_ % unit_ || (unit_ != kFrame && unit_ != 2048)) return;
    if (unit_ == 2048) return tracks_.push_back({0, uint32_t(head.logicalbytes / 2048)});
    // Every track starts at a multiple of 4 sectors in the file. The gap before it is only there if its type starts with V.
    uint64_t at = 0;
    for (uint32_t i = 0, next = 0; i < 99; ++i) {
        char text[256] = "", type[32] = "", gap_type[32] = "";
        int frames = 0, pad = 0, gap = 0;
        const auto get = [&](uint32_t tag) { return chd_get_metadata(chd, tag, i, text, sizeof text - 1, nullptr, nullptr, nullptr) == CHDERR_NONE; };
        if (get(CDROM_TRACK_METADATA2_TAG)) std::sscanf(text, "TRACK:%*d TYPE:%31s SUBTYPE:%*s FRAMES:%d PREGAP:%d PGTYPE:%31s", type, &frames, &gap, gap_type);
        else if (get(GDROM_TRACK_METADATA_TAG)) std::sscanf(text, "TRACK:%*d TYPE:%31s SUBTYPE:%*s FRAMES:%d PAD:%d PREGAP:%d PGTYPE:%31s", type, &frames, &pad, &gap, gap_type);
        else if (get(CDROM_TRACK_METADATA_TAG)) std::sscanf(text, "TRACK:%*d TYPE:%31s SUBTYPE:%*s FRAMES:%d", type, &frames);
        else break;
        if (frames <= 0 || gap < 0 || pad < 0 || pad > frames) break;
        const uint32_t inside = gap_type[0] == 'V' ? uint32_t(std::min(gap, frames)) : 0;
        tracks_.push_back({next + uint32_t(gap), uint32_t(frames) - inside - uint32_t(pad), std::strcmp(type, "AUDIO") != 0, at + inside});
        next += uint32_t(frames) + uint32_t(gap) - inside, at += uint64_t(frames + 3) / 4 * 4;
    }
    if (!tracks_.empty()) tracks_[0].start = 0;  // The gap of the first one is before the disc starts.
}

std::string DiscImage::from_chd(uint32_t n) {
    for (const Track& t : tracks_) {
        if (n < t.start || n - t.start >= t.size) continue;
        const uint64_t at = (t.at + n - t.start) * unit_, block = at / block_;
        if (block != last_is_) {
            last_.resize(block_), last_is_ = block;
            if (chd_read(chd_.get(), uint32_t(block), last_.data()) != CHDERR_NONE) last_.clear();
        }
        if (last_.empty()) return "";
        const std::string all = last_.substr(size_t(at % block_), unit_ == 2048 ? 2048 : 2352);
        return all.substr(unit_ == 2048 ? 0 : start_of(all), 2048);
    }
    return "";
}

std::string DiscImage::from_cso(uint32_t n) {
    const uint64_t at = uint64_t(n) * 2048, block = at / block_;
    if (block != last_is_) {
        last_.clear(), last_is_ = block;
        const std::string index = read_at(in_, 24 + block * 4, 8);
        const uint32_t from = le32(index, 0), to = le32(index, 4);
        const uint64_t start = uint64_t(from & 0x7fffffff) << align_, end = uint64_t(to & 0x7fffffff) << align_;
        if (index.size() < 8 || end <= start || end - start > block_ * 2ull) return "";
        last_ = read_at(in_, start, size_t(end - start));
        if (!(from >> 31)) {
            last_.append(8, '\0');  // The decoder of stb reads a little past the end.
            std::string out(block_, '\0');
            const int size = stbi_zlib_decode_noheader_buffer(out.data(), int(out.size()), last_.data(), int(last_.size()));
            out.resize(size_t(std::max(size, 0))), last_ = std::move(out);
        }
    }
    const size_t inside = size_t(at % block_);
    return last_.size() >= inside + 2048 ? last_.substr(inside, 2048) : "";
}

std::string DiscImage::sector(uint32_t n) {
    if (tracks_.empty()) return "";
    if (chd_) return from_chd(n);
    if (block_) return from_cso(n);
    return raw_ ? read_at(in_, uint64_t(n) * 2352 + uint64_t(raw_), 2048) : read_at(in_, uint64_t(n) * 2048, 2048);
}

std::string DiscImage::sectors(uint32_t from, size_t size) {
    std::string out;
    for (uint32_t i = 0; out.size() < size; ++i) {
        const std::string one = sector(from + i);
        if (one.empty()) break;
        out += one;
    }
    return out.substr(0, size);
}

std::string DiscImage::find(std::string_view wanted, size_t most) {
    const std::string pvd = sector(16);
    if (pvd.size() < 2048 || pvd.compare(0, 6, "\1CD001") != 0) return "";
    const std::string root = sectors(le32(pvd, 158), std::min<size_t>(le32(pvd, 166), 64 * 1024));
    for (size_t at = 0; at < root.size() && uint8_t(root[at]) > 33;) {
        const size_t length = uint8_t(root[at]), name = uint8_t(root[at + 32]);
        if (at + 33 + name <= root.size() && root.compare(at + 33, std::min(name, wanted.size()), wanted) == 0) return sectors(le32(root, at + 2), std::min<size_t>(le32(root, at + 10), most));
        at += length;
    }
    return "";
}

}  // namespace catui
