#include "library/chd.hpp"

#include <algorithm>
#include <array>

#include "stb_image.h"

namespace catui {
namespace {

constexpr uint32_t kFrame = 2352 + 96;  // A sector of a CD and its subcode.
constexpr uint32_t tag(const char (&t)[5]) { return uint32_t(uint8_t(t[0])) << 24 | uint32_t(uint8_t(t[1])) << 16 | uint32_t(uint8_t(t[2])) << 8 | uint8_t(t[3]); }

uint64_t big(const std::string& b, size_t at, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i) v = v << 8 | (at + size_t(i) < b.size() ? uint8_t(b[at + size_t(i)]) : 0);
    return v;
}

class Bits {
public:
    explicit Bits(const std::string& data) : data_(data) {}
    uint32_t take(int n) {
        uint32_t v = 0;
        for (; n > 0; --n, ++at_) v = v << 1 | (at_ / 8 < data_.size() ? uint8_t(data_[at_ / 8]) >> (7 - at_ % 8) & 1 : 0);
        return v;
    }
    bool over() const { return at_ > data_.size() * 8; }

private:
    const std::string& data_;
    size_t at_ = 0;
};

// Raw LZMA with the settings of CHD: lc 3, lp 0, pb 2 and a known size.
class Lzma {
public:
    Lzma(const std::string& in, size_t at) : in_(in), at_(at) {}
    std::string run(size_t size) {
        std::string out;
        out.reserve(size);
        for (int i = 0; i < 5; ++i) code_ = code_ << 8 | byte();
        uint32_t state = 0, rep[4] = {};
        while (out.size() < size && !bad_) {
            const uint32_t pos = uint32_t(out.size()) & 3;
            if (!bit(match_[state * 16 + pos])) {
                uint16_t* probs = &literal_[size_t(0x300) * (out.empty() ? 0 : uint8_t(out.back()) >> 5)];
                uint32_t symbol = 1;
                if (state >= 7) {
                    uint32_t matched = uint8_t(out[out.size() - rep[0] - 1]);
                    while (symbol < 0x100) {
                        const uint32_t top = matched >> 7 & 1, got = bit(probs[((1 + top) << 8) + symbol]);
                        matched <<= 1, symbol = symbol << 1 | got;
                        if (top != got) break;
                    }
                }
                while (symbol < 0x100) symbol = symbol << 1 | bit(probs[symbol]);
                out += char(symbol);
                state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                continue;
            }
            uint32_t length;
            if (bit(rep_[state])) {
                if (out.empty()) return "";
                if (!bit(rep0_[state])) {
                    if (!bit(rep0_long_[state * 16 + pos])) {
                        if (rep[0] >= out.size()) return "";
                        out += out[out.size() - rep[0] - 1], state = state < 7 ? 9 : 11;
                        continue;
                    }
                } else {
                    uint32_t far;
                    if (!bit(rep1_[state])) far = rep[1];
                    else {
                        if (!bit(rep2_[state])) far = rep[2];
                        else far = rep[3], rep[3] = rep[2];
                        rep[2] = rep[1];
                    }
                    rep[1] = rep[0], rep[0] = far;
                }
                length = rep_length_.take(*this, pos), state = state < 7 ? 8 : 11;
            } else {
                rep[3] = rep[2], rep[2] = rep[1], rep[1] = rep[0];
                length = length_.take(*this, pos), state = state < 7 ? 7 : 10;
                rep[0] = distance(length);
            }
            if (rep[0] >= out.size()) return "";
            for (length += 2; length && out.size() < size; --length) out += out[out.size() - rep[0] - 1];
        }
        return bad_ ? "" : out;
    }

private:
    template <size_t N>
    struct Probs : std::array<uint16_t, N> {
        Probs() { this->fill(1024); }
    };
    struct Length {
        Probs<2> choice;
        Probs<16 * 8> low, mid;
        Probs<256> high;
        uint32_t take(Lzma& from, uint32_t pos) {
            if (!from.bit(choice[0])) return from.tree(&low[pos * 8], 3);
            if (!from.bit(choice[1])) return 8 + from.tree(&mid[pos * 8], 3);
            return 16 + from.tree(high.data(), 8);
        }
    };
    uint32_t byte() {
        if (at_ >= in_.size()) return bad_ = at_++ > in_.size() + 8, 0;
        return uint8_t(in_[at_++]);
    }
    void normal() {
        if (range_ < 1u << 24) range_ <<= 8, code_ = code_ << 8 | byte();
    }
    uint32_t bit(uint16_t& p) {
        const uint32_t bound = (range_ >> 11) * p;
        uint32_t out = 0;
        if (code_ < bound) range_ = bound, p = uint16_t(p + ((2048 - p) >> 5));
        else range_ -= bound, code_ -= bound, p = uint16_t(p - (p >> 5)), out = 1;
        return normal(), out;
    }
    uint32_t tree(uint16_t* probs, int bits) {
        uint32_t m = 1;
        for (int i = 0; i < bits; ++i) m = m << 1 | bit(probs[m]);
        return m - (1u << bits);
    }
    uint32_t back(uint16_t* probs, int bits) {
        uint32_t m = 1, out = 0;
        for (int i = 0; i < bits; ++i) {
            const uint32_t b = bit(probs[m]);
            m = m << 1 | b, out |= b << i;
        }
        return out;
    }
    uint32_t distance(uint32_t length) {
        const uint32_t slot = tree(&slots_[std::min<uint32_t>(length, 3) * 64], 6);
        if (slot < 4) return slot;
        const int bits = int(slot >> 1) - 1;
        const uint32_t base = (2 | (slot & 1)) << bits;
        if (slot < 14) return base + back(&near_[base - slot], bits);
        uint32_t direct = 0;
        for (int i = 0; i < bits - 4; ++i) {
            range_ >>= 1;
            const uint32_t one = code_ >= range_;
            if (one) code_ -= range_;
            direct = direct << 1 | one, normal();
        }
        return base + (direct << 4) + back(align_.data(), 4);
    }

    const std::string& in_;
    size_t at_;
    uint32_t range_ = 0xffffffff, code_ = 0;
    bool bad_ = false;
    Probs<0x300 * 8> literal_;
    Probs<12 * 16> match_, rep0_long_;
    Probs<12> rep_, rep0_, rep1_, rep2_;
    Probs<4 * 64> slots_;
    Probs<128> near_;
    Probs<16> align_;
    Length length_, rep_length_;
};

std::string inflate(const std::string& in, size_t at, size_t size) {
    std::string packed = in.substr(std::min(at, in.size()));
    packed.append(8, '\0');  // The decoder of stb reads a little past the end.
    std::string out(size, '\0');
    return stbi_zlib_decode_noheader_buffer(out.data(), int(size), packed.data(), int(packed.size())) == int(size) ? out : "";
}

std::string read_at(std::ifstream& in, uint64_t at, size_t size) {
    std::string out(size, '\0');
    in.clear(), in.seekg(std::streamoff(at)), in.read(out.data(), std::streamsize(size));
    out.resize(size_t(in.gcount()));
    return out;
}

}  // namespace

Chd::Chd(std::ifstream& in) : in_(in) {
    const std::string head = read_at(in, 0, 124);
    if (head.size() < 124 || !is(head) || big(head, 12, 4) != 5) return;
    for (size_t i = 0; i < 4; ++i) codecs_[i] = uint32_t(big(head, 16 + i * 4, 4));
    const uint64_t size = big(head, 32, 8);
    hunk_size_ = uint32_t(big(head, 56, 4)), unit_ = uint32_t(big(head, 60, 4));
    if (!hunk_size_ || hunk_size_ > 1 << 20 || !unit_ || size / hunk_size_ > 1 << 24) return;
    hunks_.resize(size_t((size + hunk_size_ - 1) / hunk_size_));
    if (!read_map(big(head, 40, 8))) hunks_.clear();
}

bool Chd::read_map(uint64_t at) {
    enum { None = 4, Self, Parent, RunSmall, RunLarge, SelfAgain, SelfNext, ParentSelf, ParentAgain, ParentNext };
    if (!codecs_[0]) {  // Not compressed: only where each one is.
        const std::string map = read_at(in_, at, hunks_.size() * 4);
        for (size_t i = 0; i < hunks_.size(); ++i) hunks_[i] = {big(map, i * 4, 4) * hunk_size_, hunk_size_, None};
        return map.size() == hunks_.size() * 4;
    }
    const std::string head = read_at(in_, at, 16);
    const uint64_t packed = big(head, 0, 4);
    if (head.size() < 16 || packed > 64 << 20) return false;
    const std::string map = read_at(in_, at + 16, size_t(packed));
    const int length_bits = uint8_t(head[12]), self_bits = uint8_t(head[13]), parent_bits = uint8_t(head[14]);
    Bits bits(map);

    // The kinds, with a Huffman code of 16 symbols and up to 8 bits.
    std::array<int, 16> sizes{};
    for (size_t i = 0; i < 16;) {
        uint32_t n = bits.take(4);
        if (n != 1 || (n = bits.take(4)) == 1) {
            sizes[i++] = int(n);
            continue;
        }
        for (uint32_t times = bits.take(4) + 3; times && i < 16; --times) sizes[i++] = int(n);
    }
    std::array<std::pair<uint8_t, uint8_t>, 256> codes{};  // Symbol and size, by the next 8 bits.
    uint32_t next = 0;
    for (int size = 8; size > 0; --size) {
        for (size_t i = 0; i < 16; ++i)
            if (sizes[i] == size) {
                for (uint32_t k = next << (8 - size), end = (next + 1) << (8 - size); k < end && k < 256; ++k) codes[k] = {uint8_t(i), uint8_t(size)};
                ++next;
            }
        next >>= 1;
    }
    auto symbol = [&]() -> uint32_t {
        for (uint32_t size = 1, code = 0; size <= 8; ++size) {
            code = code << 1 | bits.take(1);
            if (const auto [is, needs] = codes[code << (8 - size)]; needs == size) return is;
        }
        return 255;
    };
    uint32_t times = 0;
    uint8_t last = 0;
    for (Hunk& h : hunks_) {
        if (times) --times;
        else {
            const uint32_t kind = symbol();
            if (kind > ParentNext) return false;
            if (kind == RunSmall) times = 2 + symbol();
            else if (kind == RunLarge) times = 2 + 16 + (symbol() << 4), times += symbol();
            else last = uint8_t(kind);
        }
        h.kind = last;
    }
    uint64_t from = big(head, 4, 6), self = 0;
    for (Hunk& h : hunks_) {
        switch (h.kind) {
            case 0: case 1: case 2: case 3: h.at = from, h.size = bits.take(length_bits), from += h.size, bits.take(16); break;
            case None: h.at = from, h.size = hunk_size_, from += h.size, bits.take(16); break;
            case Self: h.at = self = bits.take(self_bits); break;
            case SelfNext: ++self; [[fallthrough]];
            case SelfAgain: h.at = self, h.kind = Self; break;
            case Parent: bits.take(parent_bits); [[fallthrough]];
            default: h.kind = Parent;  // In another file.
        }
    }
    return !bits.over();
}

std::string Chd::hunk(uint32_t n, int depth) {
    if (n >= hunks_.size() || depth > 4) return "";
    if (const auto it = read_.find(n); it != read_.end()) return it->second;
    const Hunk& h = hunks_[n];
    if (h.kind == 5) return hunk(uint32_t(h.at), depth + 1);
    if (h.kind > 5 || h.size > hunk_size_ + 1024) return "";
    const std::string packed = read_at(in_, h.at, h.size);
    std::string out;
    if (packed.size() != h.size) return "";
    if (h.kind == 4) out = packed;
    else if (const uint32_t codec = codecs_[h.kind]; codec == tag("lzma")) out = Lzma(packed, 0).run(hunk_size_);
    else if (codec == tag("zlib")) out = inflate(packed, 0, hunk_size_);
    else if (codec == tag("cdlz") || codec == tag("cdzl")) {  // The sectors together, then their subcodes.
        const uint32_t frames = hunk_size_ / kFrame, start = (frames + 7) / 8 + (hunk_size_ < 65536 ? 2 : 3);
        const std::string data = codec == tag("cdlz") ? Lzma(packed, start).run(size_t(frames) * 2352) : inflate(packed, start, size_t(frames) * 2352);
        for (uint32_t i = 0; i < frames && !data.empty(); ++i) out += data.substr(size_t(i) * 2352, 2352), out.append(kFrame - 2352, '\0');
    }
    if (read_.size() > 32) read_.clear();
    return read_[n] = out;
}

std::string Chd::sector(uint32_t n) {
    if (hunks_.empty()) return "";
    const bool cd = unit_ == kFrame;
    const uint64_t at = uint64_t(n) * (cd ? kFrame : 2048);
    const std::string all = hunk(uint32_t(at / hunk_size_));
    const size_t from = size_t(at % hunk_size_);
    if (!cd) return all.size() >= from + 2048 ? all.substr(from, 2048) : "";
    if (all.size() < from + 2352) return "";
    // Some were made from an image with only the data.
    if (start_ < 0 && n == 16)
        for (const int start : {0, 16, 24})
            if (all.compare(from + size_t(start), 6, "\1CD001") == 0) start_ = start;
    return start_ < 0 ? "" : all.substr(from + size_t(start_), 2048);
}

}  // namespace catui
