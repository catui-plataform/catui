// Song composed by a player for their profile page: three tracks of large steps, each with the
// sound of a channel of the 8-bit consoles. It's stored and sent as a short text code, and played by audio/chip.
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace catui {

struct Tune {
    enum Track { Melody, Bass, Drums, kTracks };
    static constexpr int kPart = 16, kParts = 2, kSteps = kPart * kParts;
    static constexpr int kNotes = 8;  // One octave of the major scale, from C to C.
    static constexpr int kDrums = 4;
    static constexpr int kSpeeds = 3;
    static constexpr int kLongest = 100;  // Limit of a code, also checked by the server.

    // 0 for an empty step, or the note from 1 to kNotes (kDrums for the drums).
    std::array<std::array<uint8_t, kSteps>, kTracks> notes{};
    uint8_t speed = 1;

    bool operator==(const Tune&) const = default;
    static int most(int track) { return track == Drums ? kDrums : kNotes; }
    // The second part only plays if there is something in it.
    int steps() const;
    double step_time() const { return speed == 0 ? 0.32 : speed == 1 ? 0.24 : 0.17; }
    bool empty() const { return *this == Tune{.speed = speed}; }

    std::string code() const;  // Empty if there are no notes.
    // Finds a code anywhere in the text. Returns an empty tune if there is none, or if it's damaged.
    // rest: receives the text without the code.
    static Tune from(const std::string& text, std::string* rest = nullptr);
};

}  // namespace catui
