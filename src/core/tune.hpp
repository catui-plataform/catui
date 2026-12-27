// Song composed by a player for their profile page: four tracks of large steps, with the
// sounds of the 8-bit consoles. It's stored and sent as a short text code, and played by audio/chip.
#pragma once
#include <array>
#include <cstdint>
#include <iterator>
#include <string>

namespace catui {

struct Tune {
    enum Track { Melody, Guitar, Bass, Drums, kTracks };
    static constexpr int kPart = 16, kParts = 2, kSteps = kPart * kParts;
    static constexpr int kNotes = 8, kLowNotes = 15;  // One octave of the major scale, starting on the key. Two for the guitar and the bass.
    static constexpr int kDrums = 4;
    static constexpr double kTimes[] = {0.32, 0.27, 0.24, 0.2174, 0.19, 0.17, 0.15};  // seconds per step
    static constexpr int kSpeeds = int(std::size(kTimes)), kKeys = 12;
    static constexpr int kLongest = 100;  // Limit of a code, also checked by the server.

    // 0 for an empty step, or the note from 1 to most(track).
    std::array<std::array<uint8_t, kSteps>, kTracks> notes{};
    uint8_t speed = 2;
    uint8_t key = 0;  // semitones above C

    bool operator==(const Tune&) const = default;
    static int most(int track) { return track == Drums ? kDrums : track == Melody ? kNotes : kLowNotes; }
    static int semitones(int note);  // above the first note of the track
    // The second part only plays if there is something in it.
    int steps() const;
    double step_time() const { return kTimes[speed]; }
    int bpm() const { return int(30 / step_time() + 0.5); }  // two steps per beat
    int shift() const { return key > 6 ? key - kKeys : key; }  // the higher keys go down, to stay in the same range
    bool has(int track) const;
    bool empty() const { return *this == Tune{.speed = speed, .key = key}; }

    std::string code() const;  // Empty if there are no notes.
    // Finds a code anywhere in the text. Returns an empty tune if there is none, or if it's damaged.
    // rest: receives the text without the code.
    static Tune from(const std::string& text, std::string* rest = nullptr);
};

}  // namespace catui
