#include "core/tune.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

namespace catui {

static constexpr std::string_view kMark = "catui-";
// No characters that chat apps use for formatting.
static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
static constexpr uint32_t kVersion = 1;

namespace {

struct Writer {
    std::vector<bool> bits;
    void put(uint32_t value, int count) {
        while (count-- > 0) bits.push_back(value >> count & 1);
    }
};

struct Reader {
    std::vector<bool> bits;
    size_t at = 0;
    bool over = false;
    uint32_t take(int count) {
        uint32_t value = 0;
        while (count-- > 0) {
            if (at >= bits.size()) return over = true, 0;
            value = value << 1 | uint32_t(bits[at++]);
        }
        return value;
    }
};

}  // namespace

static uint32_t check_of(const std::vector<bool>& bits, size_t count) {  // CRC-8
    uint32_t crc = 0xff;
    for (size_t i = 0; i < count; ++i) crc = ((crc << 1) ^ ((crc >> 7 ^ uint32_t(bits[i])) & 1 ? 0x07 : 0)) & 0xff;
    return crc;
}

int Tune::steps() const {
    for (const auto& track : notes)
        if (std::any_of(track.begin() + kPart, track.end(), [](uint8_t n) { return n != 0; })) return kSteps;
    return kPart;
}

static int bits_of(int track) { return track == Tune::Drums ? 2 : 3; }

// Bits: version, speed, number of parts, the steps of each track and a checksum. An empty step is a
// single bit.
std::string Tune::code() const {
    if (empty()) return "";
    Writer w;
    w.put(kVersion, 3), w.put(speed, 2), w.put(steps() > kPart, 1);
    for (int track = 0; track < kTracks; ++track)
        for (int s = 0; s < steps(); ++s) {
            const uint32_t note = notes[size_t(track)][size_t(s)];
            w.put(note != 0, 1);
            if (note) w.put(note - 1, bits_of(track));
        }
    w.put(check_of(w.bits, w.bits.size()), 8);
    while (w.bits.size() % 6) w.bits.push_back(false);
    std::string out(kMark);
    for (size_t i = 0; i < w.bits.size(); i += 6) {
        size_t digit = 0;
        for (size_t k = 0; k < 6; ++k) digit = digit << 1 | size_t(w.bits[i + k]);
        out += kDigits[digit];
    }
    return out;
}

Tune Tune::from(const std::string& text, std::string* rest) {
    if (rest) *rest = text;
    const size_t mark = text.find(kMark);
    if (mark == std::string::npos) return {};
    Reader r;
    for (size_t i = mark + kMark.size(); i < text.size() && i < mark + size_t(kLongest); ++i) {
        const size_t digit = kDigits.find(text[i]);
        if (digit == std::string_view::npos) break;
        for (int k = 5; k >= 0; --k) r.bits.push_back(digit >> k & 1);
    }
    Tune t;
    if (r.take(3) != kVersion || (t.speed = uint8_t(r.take(2))) >= kSpeeds) return {};
    const int count = r.take(1) ? kSteps : kPart;
    for (int track = 0; track < kTracks; ++track)
        for (int s = 0; s < count; ++s)
            if (r.take(1)) t.notes[size_t(track)][size_t(s)] = uint8_t(r.take(bits_of(track)) + 1);
    const size_t end = r.at;
    if (r.take(8) != check_of(r.bits, end) || r.over) return {};
    if (rest) {
        const size_t last = std::min(text.size(), mark + kMark.size() + (r.at + 5) / 6);
        const std::string before = text.substr(0, text.find_last_not_of(' ', mark ? mark - 1 : 0) + 1), after = text.substr(std::min(text.size(), text.find_first_not_of(' ', last)));
        *rest = mark ? before + (before.empty() || after.empty() ? "" : " ") + after : after;
    }
    return t;
}

}  // namespace catui
