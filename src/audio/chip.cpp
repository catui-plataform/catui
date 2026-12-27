#include "audio/chip.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace catui {

static constexpr double kTurn = 2 * std::numbers::pi;
static constexpr int kChunk = 32;  // Samples between changes of pitch and volume.
static constexpr float kFeedback = 0.3f;
struct Shape {
    int lowest;  // MIDI note of the lowest one.
    float level, sustain, decay, release;  // decay and release in seconds.
    float echo;
};
static constexpr Shape kShapes[Tune::Drums] = {{72, 0.2f, 0.5f, 0.14f, 0.03f, 0.22f}, {36, 0.34f, 0.3f, 0.32f, 0.06f, 0.12f}, {36, 0.36f, 0.85f, 0.2f, 0.03f, 0}};

// Smooths the jumps of a pulse wave (PolyBLEP), which would sound harsh on high notes.
static float edge(double phase, double step) {
    if (phase < step) return float(-(1 - phase / step) * (1 - phase / step));
    if (phase > 1 - step) return float((1 - (1 - phase) / step) * (1 - (1 - phase) / step));
    return 0;
}
static float pulse(double phase, double step, double duty) {
    double fall = phase - duty;
    fall -= std::floor(fall);
    return (phase < duty ? 1.f : -1.f) + edge(phase, step) - edge(fall, step) - float(2 * duty - 1);
}
static float triangle(double phase) {  // In 16 levels, like the consoles.
    return std::round(float(phase < 0.5 ? 4 * phase - 1 : 3 - 4 * phase) * 7.5f + 0.5f) / 7.5f - 1 / 15.f;
}

Chip::Chip() : echo_(size_t(kRate) * 60 / 100) {}

void Chip::restart() {
    step_ = left_ = 0, next_ = 0;
    for (Voice& v : voices_) v.on = false, v.level = 0;
    for (Drum& d : drums_) d.on = false;
    std::fill(echo_.begin(), echo_.end(), 0.f);
}

void Chip::strike(int track, int note, double seconds, int shift) {
    if (track == Tune::Drums) return void(drums_[size_t(note - 1)] = {0, 0, true});
    Voice& v = voices_[size_t(track)];
    v.freq = 440 * std::pow(2, (kShapes[track].lowest + Tune::semitones(note) + shift - 69) / 12.0);
    v.age = 0, v.length = int(seconds * kRate), v.on = true;
}

void Chip::step_on() {
    if (next_ >= tune_.steps()) next_ = 0;
    const int s = next_;
    for (int track = 0; track < Tune::kTracks; ++track) {
        const auto& notes = tune_.notes[size_t(track)];
        // A note followed by an empty step lasts for both, so the song isn't choppy.
        const bool longer = s + 1 < tune_.steps() && !notes[size_t(s + 1)];
        if (const int note = notes[size_t(s)]) strike(track, note, (longer ? 2 : 1) * tune_.step_time() - 0.012, tune_.shift());
    }
    step_ = s, next_ = s + 1, left_ += tune_.step_time() * kRate;
}

void Chip::read(float* out, int frames, bool running) {
    for (int done = 0; done < frames;) {
        if (running && left_ < 1) step_on();
        int n = std::min(kChunk, frames - done);
        if (running) n = std::min(n, int(left_)), left_ -= n, step_ += n / (tune_.step_time() * kRate);
        float echo[kChunk] = {};
        float* to = out + 2 * done;
        for (int i = 0; i < Tune::Drums; ++i)
            if (voices_[size_t(i)].on) play(voices_[size_t(i)], i, to, echo, n);
        for (int i = 0; i < Tune::kDrums; ++i)
            if (drums_[size_t(i)].on) play(drums_[size_t(i)], i, to, n);
        const size_t late = std::min(echo_.size() - 1, size_t(1.5 * tune_.step_time() * kRate));
        for (int i = 0; i < n; ++i) {
            const float back = echo_[(echo_at_ + echo_.size() - late) % echo_.size()];
            to[2 * i] += back * 0.8f, to[2 * i + 1] += back;
            echo_[echo_at_] = echo[i] + back * kFeedback;
            echo_at_ = (echo_at_ + 1) % echo_.size();
        }
        done += n;
    }
}

void Chip::play(Voice& v, int track, float* out, float* echo, int frames) {
    const Shape& shape = kShapes[track];
    const float age = float(v.age) / kRate, over = float(v.age - v.length) / kRate;
    float to = (shape.sustain + (1 - shape.sustain) * std::exp(-age / shape.decay)) * std::min(1.f, (age + float(frames) / kRate) / 0.004f);
    if (over > 0) to *= std::max(0.f, 1 - over / shape.release);
    double freq = v.freq;
    if (track == Tune::Melody && age > 0.28f) freq *= 1 + 0.006 * std::min(1.f, (age - 0.28f) / 0.2f) * std::sin(kTurn * 5.6 * age);
    const double step = freq / kRate, other = step * 1.004;
    const float open = 1 - std::exp(-float(kTurn) * (1100 + 3200 * std::exp(-age / 0.09f)) / kRate);  // bright when plucked, then darker
    auto guitar = [&] {
        const float strings = 0.6f * pulse(v.phase, step, 0.5) + 0.4f * pulse(v.second, other, 0.3);
        v.second += other, v.second -= std::floor(v.second);
        return v.low += open * (strings - v.low);
    };
    for (int i = 0; i < frames; ++i) {
        const float level = v.level + (to - v.level) * float(i + 1) / float(frames);
        const float s = level * (track == Tune::Bass ? triangle(v.phase) : track == Tune::Guitar ? guitar() : pulse(v.phase, step, 0.25));
        out[2 * i] += s * shape.level, out[2 * i + 1] += s * shape.level, echo[i] += s * shape.level * shape.echo;
        v.phase += step, v.phase -= std::floor(v.phase);
    }
    v.level = to, v.age += frames;
    v.on = over < shape.release;
}

float Chip::noise() {
    noise_ = noise_ >> 1 ^ (noise_ & 1 ? 0xb400u : 0u);  // 16-bit LFSR, like the consoles
    return noise_ & 1 ? 1.f : -1.f;
}

void Chip::play(Drum& d, int which, float* out, int frames) {
    enum { Kick, Snare, Clap, Hat };
    static constexpr float kLast[] = {0.24f, 0.17f, 0.2f, 0.06f}, kSide[] = {0, 0, -0.2f, 0.25f};
    for (int i = 0; i < frames; ++i, ++d.age) {
        const float t = float(d.age) / kRate;
        float s = 0;
        if (which == Kick) {
            // starts high enough to be heard on small speakers
            d.phase += (85 + 420 * std::exp(-t / 0.032f)) / kRate;
            s = 0.52f * triangle(d.phase - std::floor(d.phase)) * std::exp(-t / 0.1f) + 0.12f * noise() * std::exp(-t / 0.006f);
        } else if (which == Snare) {
            d.phase += (175 + 90 * std::exp(-t / 0.02f)) / kRate;
            s = 0.19f * noise() * std::exp(-t / 0.05f) + 0.28f * triangle(d.phase - std::floor(d.phase)) * std::exp(-t / 0.04f);
        } else if (which == Clap) {  // Three quick hits and a tail.
            const float hit = t < 0.03f ? std::fmod(t, 0.01f) / 0.004f : (t - 0.03f) / 0.045f;
            s = 0.24f * (noise() + noise()) / 2 * std::exp(-hit);
        } else {
            const float n = noise(), high = n - hiss_;
            hiss_ += 0.6f * high;
            s = 0.14f * high * std::exp(-t / 0.014f);
        }
        const float in = std::min(1.f, t / 0.001f), end = std::clamp((kLast[which] - t) / 0.02f, 0.f, 1.f);
        s *= in * end;
        out[2 * i] += s * (1 - kSide[which]), out[2 * i + 1] += s * (1 + kSide[which]);
    }
    d.on = float(d.age) / kRate < kLast[which];
}

}  // namespace catui
