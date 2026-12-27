// Synthesizer for the songs of the profile pages (core/tune), in the style of 8-bit consoles.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "core/tune.hpp"

namespace catui {

class Chip {
public:
    static constexpr int kRate = 48000;
    Chip();
    // Changes the tune without starting over.
    void load(const Tune& tune) { tune_ = tune; }
    void restart();
    // Adds stereo samples to out. Without `running` it only plays what was already struck.
    void read(float* out, int frames, bool running);
    // Plays a single note, or a drum on the drum track. shift: Tune::shift().
    void strike(int track, int note, double seconds, int shift);
    double step() const { return step_; }  // Current position, with a fraction.

private:
    struct Voice {
        double freq = 0, phase = 0, second = 0;  // second: phase of the other string of the guitar
        int age = 0, length = 0;
        float low = 0;  // low-pass filter of the guitar
        float level = 0;  // Current envelope, so a new note never clicks.
        bool on = false;
    };
    struct Drum {
        int age = 0;
        double phase = 0;
        bool on = false;
    };
    void step_on();
    void play(Voice& v, int track, float* out, float* echo, int frames);
    void play(Drum& d, int which, float* out, int frames);
    float noise();
    Tune tune_;
    double step_ = 0, left_ = 0;  // left_: samples until the next step.
    int next_ = 0;
    std::array<Voice, Tune::Drums> voices_;
    std::array<Drum, Tune::kDrums> drums_;
    uint32_t noise_ = 0x4a57;
    float hiss_ = 0;
    std::vector<float> echo_;
    size_t echo_at_ = 0;
};

}  // namespace catui
