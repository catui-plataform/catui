#include "gfx/live.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace catui {
namespace {

constexpr int kBlock = 16, kFinest = 3, kCoarsest = 40;
constexpr size_t kHeader = 15;
constexpr uint8_t kVersion = 1;
constexpr double kRefresh = 3;  // Seconds to send every block again.

constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// Annex K of the JPEG standard, at quality 8.
constexpr uint8_t kSteps[2][64] = {
    {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55, 14, 13, 16, 24, 40,  57,  69,  56, 14, 17, 22, 29, 51,  87,  80,  62,
     18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99},
    {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
     99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99}};
float step_of(int plane, int at, int quality) { return std::max(1.f, float(kSteps[plane][at]) * float(quality) / 8); }

// cosines[u][x], so that both ways are the same matrix.
const std::array<std::array<float, 8>, 8>& cosines() {
    static const auto all = [] {
        std::array<std::array<float, 8>, 8> c{};
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x) c[size_t(u)][size_t(x)] = float((u ? 0.5 : std::sqrt(0.125)) * std::cos((2 * x + 1) * u * 3.14159265358979 / 16));
        return c;
    }();
    return all;
}
void forward(const float* in, float* out) {
    const auto& c = cosines();
    float half[64];
    for (int y = 0; y < 8; ++y)
        for (int u = 0; u < 8; ++u) {
            float sum = 0;
            for (int x = 0; x < 8; ++x) sum += in[y * 8 + x] * c[size_t(u)][size_t(x)];
            half[y * 8 + u] = sum;
        }
    std::fill(out, out + 64, 0.f);
    for (int v = 0; v < 8; ++v)
        for (int y = 0; y < 8; ++y)
            for (int u = 0; u < 8; ++u) out[v * 8 + u] += half[y * 8 + u] * c[size_t(v)][size_t(y)];
}
// rows: how many rows of `in` have something, most only have the first ones.
void inverse(const float* in, int rows, float* out) {
    const auto& c = cosines();
    float half[64] = {};
    for (int v = 0; v < rows; ++v)
        for (int u = 0; u < 8; ++u) {
            const float k = in[v * 8 + u];
            if (k == 0) continue;
            for (int x = 0; x < 8; ++x) half[v * 8 + x] += k * c[size_t(u)][size_t(x)];
        }
    std::fill(out, out + 64, 0.f);
    for (int y = 0; y < 8; ++y)
        for (int v = 0; v < rows; ++v)
            for (int x = 0; x < 8; ++x) out[y * 8 + x] += half[v * 8 + x] * c[size_t(v)][size_t(y)];
}

// Adaptive binary range coder, the one of LZMA.
using Chance = uint16_t;
struct Writer {
    std::string out;
    uint64_t low = 0, waiting = 1;
    uint32_t range = 0xffffffffu;
    uint8_t cache = 0;
    void shift() {
        if (low < 0xff000000u || low > 0xffffffffu) {
            for (uint8_t carry = uint8_t(low >> 32), byte = cache; waiting; --waiting, byte = 0xff) out += char(uint8_t(byte + carry));
            cache = uint8_t(low >> 24);
        }
        ++waiting, low = (low & 0x00ffffffu) << 8;
    }
    void bit(Chance& p, bool on) {
        const uint32_t bound = (range >> 11) * p;
        if (!on) range = bound, p = Chance(p + ((2048 - p) >> 4));
        else low += bound, range -= bound, p = Chance(p - (p >> 4));
        while (range < 1u << 24) range <<= 8, shift();
    }
    void plain(bool on) {
        range >>= 1;
        if (on) low += range;
        while (range < 1u << 24) range <<= 8, shift();
    }
    size_t size() const { return out.size() + size_t(waiting) + 4; }
    void end() { for (int i = 0; i < 5; ++i) shift(); }
};
struct Reader {
    std::string_view in;
    size_t at = 0;
    uint32_t range = 0xffffffffu, code = 0;
    explicit Reader(std::string_view from) : in(from) { for (int i = 0; i < 5; ++i) code = code << 8 | byte(); }
    uint8_t byte() { return at < in.size() ? uint8_t(in[at++]) : (++at, uint8_t(0)); }
    bool past() const { return at > in.size() + 4; }
    void more() { while (range < 1u << 24) range <<= 8, code = code << 8 | byte(); }
    bool bit(Chance& p) {
        const uint32_t bound = (range >> 11) * p;
        const bool on = code >= bound;
        if (!on) range = bound, p = Chance(p + ((2048 - p) >> 4));
        else code -= bound, range -= bound, p = Chance(p - (p >> 4));
        return more(), on;
    }
    bool plain() {
        range >>= 1;
        const bool on = code >= range;
        if (on) code -= range;
        return more(), on;
    }
};

struct Chances {
    static constexpr int kPlaces = 8, kUnary = 14;
    Chance next = 1024, any[2] = {1024, 1024};
    Chance sig[2][kPlaces][2], last[2][kPlaces], more[2][3][2];
    int before[3] = {};  // First coefficient of the last block of each plane.
    Chances() {
        std::fill_n(&sig[0][0][0], sizeof sig / sizeof(Chance), Chance(1024));
        std::fill_n(&last[0][0], sizeof last / sizeof(Chance), Chance(1536));
        std::fill_n(&more[0][0][0], sizeof more / sizeof(Chance), Chance(1200));
    }
    static int place(int i) { return i < 1 ? 0 : i < 3 ? 1 : i < 6 ? 2 : i < 10 ? 3 : i < 15 ? 4 : i < 21 ? 5 : i < 36 ? 6 : 7; }
};
constexpr int kMostLevel = 2047;

void write_number(Writer& to, unsigned v) {  // Exp-Golomb.
    int bits = 0;
    while ((v + 1) >> (bits + 1)) ++bits;
    for (int i = 0; i < bits; ++i) to.plain(true);
    to.plain(false);
    for (int i = bits - 1; i >= 0; --i) to.plain((v + 1) >> i & 1);
}
unsigned read_number(Reader& from) {
    int bits = 0;
    while (bits < 16 && from.plain()) ++bits;
    unsigned v = 1;
    for (int i = 0; i < bits; ++i) v = v << 1 | unsigned(from.plain());
    return v - 1;
}

void write_block(Writer& to, Chances& c, int plane, const int* levels) {
    const int kind = plane > 0;
    int last = 63;
    while (last >= 0 && !levels[last]) --last;
    to.bit(c.any[kind], last >= 0);
    bool zero = false;
    int large = 0;
    for (int i = 0; i <= last; ++i) {
        const int at = Chances::place(i), v = std::abs(levels[i]);
        to.bit(c.sig[kind][at][zero], v != 0);
        if ((zero = !v)) continue;
        int n = 1;
        for (; n < v && n < Chances::kUnary; ++n) to.bit(c.more[kind][large][n > 1], true);
        if (n < Chances::kUnary) to.bit(c.more[kind][large][n > 1], false);
        else write_number(to, unsigned(v - n));
        if (v > 1 && large < 2) ++large;
        to.plain(levels[i] < 0);
        if (i < 63) to.bit(c.last[kind][at], i == last);
    }
}
bool read_block(Reader& from, Chances& c, int plane, int* levels) {
    const int kind = plane > 0;
    std::fill(levels, levels + 64, 0);
    if (!from.bit(c.any[kind])) return true;
    bool zero = false;
    int large = 0;
    for (int i = 0; i < 64; ++i) {
        if (from.past()) return false;
        const int at = Chances::place(i);
        if ((zero = !from.bit(c.sig[kind][at][zero]))) continue;
        int v = 1;
        while (v < Chances::kUnary && from.bit(c.more[kind][large][v > 1])) ++v;
        if (v == Chances::kUnary) v += int(read_number(from));
        if (v > kMostLevel) return false;
        if (v > 1 && large < 2) ++large;
        levels[i] = from.plain() ? -v : v;
        if (i < 63 && from.bit(c.last[kind][at])) break;
    }
    return true;
}

void put16(std::string& out, unsigned v) { out += char(v & 255), out += char(v >> 8 & 255); }
unsigned get16(std::string_view in, size_t at) { return unsigned(uint8_t(in[at])) | unsigned(uint8_t(in[at + 1])) << 8; }
uint8_t byte_of(float v) { return uint8_t(std::clamp(int(std::lround(v)), 0, 255)); }

}  // namespace

Rect live_size(int w, int h) {
    if (w < 1 || h < 1) return {};
    const double k = std::min({1.0, double(kLiveWide) / w, double(kLiveTall) / h});
    return {0, 0, std::max(1, int(std::lround(w * k))), std::max(1, int(std::lround(h * k)))};
}

Image live_shrink(const uint32_t* px, int w, int h, int stride, bool bgra) {
    const Rect to = live_size(w, h);
    Image out(to.w, to.h);
    for (int y = 0; y < to.h; ++y) {
        const int y0 = y * h / to.h, y1 = std::max(y0 + 1, (y + 1) * h / to.h);
        for (int x = 0; x < to.w; ++x) {
            const int x0 = x * w / to.w, x1 = std::max(x0 + 1, (x + 1) * w / to.w), n = (x1 - x0) * (y1 - y0);
            uint32_t p;
            if (n == 1) p = px[size_t(y0) * size_t(stride) + size_t(x0)];
            else {
                uint32_t sum[3] = {};
                for (int sy = y0; sy < y1; ++sy)
                    for (int sx = x0; sx < x1; ++sx) {
                        const uint32_t q = px[size_t(sy) * size_t(stride) + size_t(sx)];
                        for (int k = 0; k < 3; ++k) sum[k] += q >> (8 * k) & 255;
                    }
                p = sum[0] / uint32_t(n) | sum[1] / uint32_t(n) << 8 | sum[2] / uint32_t(n) << 16;
            }
            out.at(x, y) = 0xff000000u | (bgra ? (p & 0xff00u) | (p >> 16 & 255) | (p & 255) << 16 : p & 0xffffffu);
        }
    }
    return out;
}

size_t LiveEncoder::Planes::at(int plane, int n) const {
    const int across = w / kBlock, side = plane ? kBlock / 2 : kBlock;
    return size_t(n / across * side) * size_t(wide(plane)) + size_t(n % across * side);
}

void LiveEncoder::split(const Image& image, Planes& out) {
    out.w = (image.w + kBlock - 1) / kBlock * kBlock, out.h = (image.h + kBlock - 1) / kBlock * kBlock;
    const size_t whole = size_t(out.w) * size_t(out.h);
    out.px[0].resize(whole), out.px[1].resize(whole / 4), out.px[2].resize(whole / 4);
    auto at = [&](int x, int y) { return image.at(std::min(x, image.w - 1), std::min(y, image.h - 1)); };
    for (int y = 0; y < out.h; y += 2)
        for (int x = 0; x < out.w; x += 2) {
            int r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; ++i) {
                const Color p = at(x + (i & 1), y + (i >> 1));
                const int pr = int(p & 255), pg = int(p >> 8 & 255), pb = int(p >> 16 & 255);
                out.px[0][size_t(y + (i >> 1)) * size_t(out.w) + size_t(x + (i & 1))] = uint8_t((77 * pr + 150 * pg + 29 * pb + 128) >> 8);
                r += pr, g += pg, b += pb;
            }
            const size_t c = size_t(y / 2) * size_t(out.w / 2) + size_t(x / 2);
            out.px[1][c] = uint8_t(std::clamp((-43 * r - 85 * g + 128 * b + 512) / 1024 + 128, 0, 255));
            out.px[2][c] = uint8_t(std::clamp((128 * r - 107 * g - 21 * b + 512) / 1024 + 128, 0, 255));
        }
}

std::vector<std::string> LiveEncoder::pack(const Planes& from, const std::vector<int>& blocks, int w, int h, float aspect, int quality, size_t most) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < blocks.size()) {
        Writer to;
        Chances c;
        const int first = blocks[i];
        int count = 0, before = first - 1;
        while (i < blocks.size()) {
            const Writer was = to;
            const Chances were = c;
            to.bit(c.next, blocks[i] != before + 1);
            if (blocks[i] != before + 1) write_number(to, unsigned(blocks[i] - before - 2));
            for (int part = 0; part < 6; ++part) {
                const int plane = part < 4 ? 0 : part - 3, stride = from.wide(plane);
                const uint8_t* const px = &from.px[size_t(plane)][from.at(plane, blocks[i])] + (plane ? 0 : part / 2 * 8 * stride + part % 2 * 8);
                float in[64], freq[64];
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x) in[y * 8 + x] = float(px[y * stride + x]) - 128;
                forward(in, freq);
                int levels[64];
                for (int k = 0; k < 64; ++k) {
                    const int at = kZigzag[k];
                    const float v = freq[at] / step_of(plane > 0, at, quality);
                    levels[k] = std::clamp(int(std::fabs(v) + (k ? 0.35f : 0.5f)), 0, kMostLevel / 2) * (v < 0 ? -1 : 1);
                }
                const int own = levels[0];
                levels[0] -= std::exchange(c.before[plane], own);
                write_block(to, c, plane, levels);
            }
            if (count && kHeader + to.size() > most) {
                to = was, c = were;
                break;
            }
            before = blocks[i++];
            if (++count == 0xffff) break;
        }
        to.end();
        std::string packet;
        packet += char(kVersion << 1 | int(i == blocks.size())), packet += char(stream_);
        put16(packet, seq_++), put16(packet, unsigned(w)), put16(packet, unsigned(h)), put16(packet, unsigned(std::clamp(aspect * 1000, 0.f, 65535.f)));
        packet += char(quality), put16(packet, unsigned(first)), put16(packet, unsigned(count));
        out.push_back(packet + to.out);
    }
    return out;
}

std::vector<std::string> LiveEncoder::encode(const Image& image, float aspect, double seconds, double rate) {
    if (image.empty() || image.w > kLiveWide || image.h > kLiveTall) return {};
    left_ = std::min(left_ + rate * seconds, rate * 0.2), turn_ += seconds;
    if (left_ < 0) return {};
    split(image, now_);
    const int all = now_.w / kBlock * (now_.h / kBlock);
    if (w_ != image.w || h_ != image.h) w_ = image.w, h_ = image.h, sent_ = now_, quality_.assign(size_t(all), 0), next_ = 0, ++stream_, whole_ = true;
    if (std::exchange(whole_, false)) std::fill(quality_.begin(), quality_.end(), uint8_t(0));

    const int quality = int(std::lround(coarse_));
    // Calls row(plane, position, width) for each row of pixels of a block.
    auto rows = [&](int n, auto row) {
        for (int plane = 0; plane < 3; ++plane)
            for (int y = 0, side = plane ? kBlock / 2 : kBlock; y < side; ++y) row(size_t(plane), now_.at(plane, n) + size_t(y) * size_t(now_.wide(plane)), side);
    };
    auto differs = [&](int n) {
        int sum = 0;
        rows(n, [&](size_t plane, size_t at, int wide) {
            const uint8_t *a = &now_.px[plane][at], *b = &sent_.px[plane][at];
            for (int x = 0; x < wide; ++x) sum += std::abs(int(a[x]) - int(b[x])) * (plane ? 2 : 1);
        });
        return sum > 96;
    };
    std::vector<uint8_t> chosen(size_t(all), 0);
    int changed = 0;
    for (int n = 0; n < all; ++n)
        if (!quality_[size_t(n)] || differs(n)) chosen[size_t(n)] = 1, ++changed;
    // Those that stopped changing are sent better once, and all of them again after a while.
    int extra = std::max(0, all / 8 - changed);
    for (int n = 0; n < all && extra > 0; ++n)
        if (!chosen[size_t(n)] && int(quality_[size_t(n)]) > quality + 2) chosen[size_t(n)] = 1, --extra;
    for (const double each = kRefresh / all; turn_ >= each; turn_ -= each, next_ = (next_ + 1) % all) chosen[size_t(next_)] = 1;
    blocks_.clear();
    for (int n = 0; n < all; ++n)
        if (chosen[size_t(n)]) blocks_.push_back(n);
    std::vector<std::string> out = pack(now_, blocks_, w_, h_, aspect, quality, kLivePacket);

    double used = 0;
    for (const std::string& one : out) used += double(one.size());
    left_ -= used;
    // Follows what one picture may take at 30 per second.
    const double each = rate / 30;
    coarse_ = std::clamp(coarse_ * (used > each ? std::min(1.35, std::pow(used / each, 0.35)) : used < each * 0.7 ? 0.94 : 1), double(kFinest), double(kCoarsest));
    for (const int n : blocks_) {
        quality_[size_t(n)] = uint8_t(quality);
        rows(n, [&](size_t plane, size_t at, int wide) { std::copy_n(&now_.px[plane][at], wide, &sent_.px[plane][at]); });
    }
    return out;
}

std::string LiveEncoder::still(const Image& image, float aspect, size_t most) {
    if (image.empty() || image.w > kLiveWide || image.h > kLiveTall) return {};
    Planes planes;
    split(image, planes);
    std::vector<int> all(size_t(planes.w / kBlock * (planes.h / kBlock)));
    for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
    for (int quality = 10;; quality = std::min(kCoarsest, quality * 2)) {
        std::vector<std::string> out = pack(planes, all, image.w, image.h, aspect, quality, SIZE_MAX);
        if (out.size() == 1 && (out[0].size() <= most || quality == kCoarsest)) return std::move(out[0]);
        if (quality == kCoarsest) return {};
    }
}

bool LiveDecoder::take(std::string_view p) {
    if (p.size() < kHeader || uint8_t(p[0]) >> 1 != kVersion) return false;
    const int w = int(get16(p, 4)), h = int(get16(p, 6)), quality = uint8_t(p[10]), count = int(get16(p, 13));
    if (w < 1 || h < 1 || w > kLiveWide || h > kLiveTall || !quality) return false;
    const uint16_t seq = uint16_t(get16(p, 2));
    if (stream_ != uint8_t(p[1]) || image_.w != w || image_.h != h) {
        stream_ = uint8_t(p[1]), image_ = Image(w, h, 0xff000000u), seq_ = uint16_t(seq - 1);
    }
    // Late packets have an older picture. A large jump is a sender that started again.
    const int ahead = int16_t(uint16_t(seq - seq_));
    if (ahead <= 0 && ahead > -1000) return false;
    ++came_, missed_ += ahead > 0 && ahead < 1000 ? unsigned(ahead - 1) : 0, seq_ = seq;
    aspect_ = float(get16(p, 8)) / 1000;

    const int across = (w + kBlock - 1) / kBlock, all = across * ((h + kBlock - 1) / kBlock);
    Reader from(p.substr(kHeader));
    Chances c;
    int n = int(get16(p, 11)) - 1;
    for (int i = 0; i < count; ++i) {
        ++n;
        if (from.bit(c.next)) n += int(read_number(from)) + 1;
        if (n < 0 || n >= all || from.past()) return false;
        float planes[6][64];
        for (int part = 0; part < 6; ++part) {
            const int plane = part < 4 ? 0 : part - 3;
            int levels[64], rows = 1;
            if (!read_block(from, c, plane, levels)) return false;
            c.before[plane] = levels[0] = std::clamp(levels[0] + c.before[plane], -kMostLevel, kMostLevel);
            float freq[64] = {};
            for (int k = 0; k < 64; ++k)
                if (levels[k]) freq[kZigzag[k]] = float(levels[k]) * step_of(plane > 0, kZigzag[k], quality), rows = std::max(rows, kZigzag[k] / 8 + 1);
            inverse(freq, rows, planes[part]);
        }
        const int bx = n % across * kBlock, by = n / across * kBlock;
        for (int y = 0; y < std::min(kBlock, h - by); ++y)
            for (int x = 0; x < std::min(kBlock, w - bx); ++x) {
                const float l = planes[y / 8 * 2 + x / 8][y % 8 * 8 + x % 8] + 128, cb = planes[4][y / 2 * 8 + x / 2], cr = planes[5][y / 2 * 8 + x / 2];
                image_.at(bx + x, by + y) = rgb(uint32_t(byte_of(l + 1.402f * cr)) << 16 | uint32_t(byte_of(l - 0.344f * cb - 0.714f * cr)) << 8 | byte_of(l + 1.772f * cb));
            }
    }
    return p[0] & 1;
}

float LiveDecoder::take_loss() {
    const unsigned all = came_ + missed_;
    const float out = all ? float(missed_) / float(all) : 0;
    return came_ = missed_ = 0, out;
}

}  // namespace catui
