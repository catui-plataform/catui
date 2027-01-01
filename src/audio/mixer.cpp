#include "audio/mixer.hpp"

#include <SDL3/SDL_audio.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <utility>

#include "audio/chip.hpp"
#include "core/platform.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

namespace catui {

static const SDL_AudioSpec kClip{SDL_AUDIO_S16, 2, 48000};
// Format of the built-in sounds. Custom ones may use a different sample rate.
static const SDL_AudioSpec kSong{SDL_AUDIO_S16, 2, 32000};
constexpr float kMusicLevel = 0.55f;
constexpr float kFadeIn = 1.2f, kFadeOut = 0.6f;
// Limit in seconds for interface sounds, in case someone uses a whole song.
constexpr int kLongestClip = 12;
// The music fades out under a game clip, stays silent for a moment and then slowly comes back from
// where it stopped.
constexpr float kDuckOut = 0.5f, kDuckIn = 2.2f, kBreath = 0.9f;
// The fade out only applies when a clip is stopped early.
constexpr float kBiteLevel = 0.9f, kBiteOut = 0.08f;
constexpr float kTuneOut = 0.25f;
constexpr float kTuneLevel = 0.45f;  // about as loud as the built-in music

// Decodes a WAV, MP3 or Ogg Vorbis file in small chunks.
struct Mixer::Sound {
    std::vector<uint8_t> file;  // The decoders read from this buffer, so it must not move.
    std::unique_ptr<stb_vorbis, Close> ogg;  // Only one of these is used.
    std::unique_ptr<drmp3> mp3;
    std::vector<int16_t> pcm;  // WAV files are small, so they are converted up front.
    size_t at = 0;
    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};
    ~Sound() {
        if (mp3) drmp3_uninit(mp3.get());
    }
    bool open(const std::string& path) {
        std::string ext = fs::path(path).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == ".wav") {
            SDL_AudioSpec from;
            uint8_t *raw, *converted;
            uint32_t size;
            int length;
            if (!SDL_LoadWAV(path.c_str(), &from, &raw, &size)) return false;
            spec = {SDL_AUDIO_S16, from.channels, from.freq};
            const bool ok = SDL_ConvertAudioSamples(&from, raw, int(size), &spec, &converted, &length);
            SDL_free(raw);
            if (!ok) return false;
            pcm.assign(reinterpret_cast<int16_t*>(converted), reinterpret_cast<int16_t*>(converted) + length / 2);
            SDL_free(converted);
            return true;
        }
        std::optional<std::vector<uint8_t>> data = read_file(path);
        if (!data || data->empty()) return false;
        file = std::move(*data);
        if (ext == ".ogg") {
            int error = 0;
            ogg.reset(stb_vorbis_open_memory(file.data(), int(file.size()), &error, nullptr));
            if (!ogg) return false;
            const stb_vorbis_info info = stb_vorbis_get_info(ogg.get());
            spec = {SDL_AUDIO_S16, info.channels, int(info.sample_rate)};
            return true;
        }
        auto decoder = std::make_unique<drmp3>();
        if (!drmp3_init_memory(decoder.get(), file.data(), file.size(), nullptr)) return false;
        mp3 = std::move(decoder);
        spec = {SDL_AUDIO_S16, int(mp3->channels), int(mp3->sampleRate)};
        return true;
    }
    bool plays() const { return spec.channels >= 1 && spec.channels <= 8 && spec.freq > 0; }
    int read(int16_t* out, int frames) {  // Returns the number of frames read, 0 at the end.
        if (mp3) return int(drmp3_read_pcm_frames_s16(mp3.get(), drmp3_uint64(frames), out));
        if (ogg) return stb_vorbis_get_samples_short_interleaved(ogg.get(), spec.channels, out, frames * spec.channels);
        const size_t n = std::min(pcm.size() - at, size_t(frames) * size_t(spec.channels));
        std::copy_n(pcm.begin() + ptrdiff_t(at), n, out), at += n;
        return int(n) / spec.channels;
    }
    int stereo(int16_t* out, int frames) {  // Mono is duplicated, extra channels are dropped.
        const int channels = spec.channels;
        if (channels == 2) return read(out, frames);
        int16_t raw[2048];
        const int got = read(raw, std::min(frames, int(std::size(raw)) / channels));
        for (int i = 0; i < got; ++i) out[2 * i] = raw[i * channels], out[2 * i + 1] = raw[i * channels + (channels > 1)];
        return got;
    }
    void rewind() {
        if (mp3) drmp3_seek_to_pcm_frame(mp3.get(), 0);
        else if (ogg) stb_vorbis_seek_start(ogg.get());
        at = 0;
    }
};

struct Mixer::Bite {
    Sound sound;
    float fade = 1;
    bool stopping = false;
};

struct Mixer::Band {
    Chip song, solo;  // solo plays the notes of Mixer::note, even while the song is stopped.
    Tune next;
    bool on = false, again = false;  // again: start `next` once the current one has faded out.
    float gain = 0;
    int solo_left = 0;
};

void Mixer::Close::operator()(stb_vorbis* v) const { stb_vorbis_close(v); }

Mixer::Mixer() = default;

Mixer::~Mixer() {
    loader_.stop();
    // Destroy it first, so its callback stops running.
    if (tune_stream_) SDL_DestroyAudioStream(tune_stream_);
    if (bite_stream_) SDL_DestroyAudioStream(bite_stream_);
    if (music_) SDL_DestroyAudioStream(music_);
    for (SDL_AudioStream* v : voices_) SDL_DestroyAudioStream(v);
    if (game_) SDL_DestroyAudioStream(game_);
    if (device_) SDL_CloseAudioDevice(device_);
}

bool Mixer::open() {
    device_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (!device_) return log("no sound: %s", SDL_GetError()), false;
    for (int i = 0; i < 6; ++i)
        if (SDL_AudioStream* v = SDL_CreateAudioStream(&kClip, nullptr)) {
            SDL_BindAudioStream(device_, v);
            voices_.push_back(v);
        }
    if ((music_ = SDL_CreateAudioStream(&kSong, nullptr))) {
        SDL_SetAudioStreamGain(music_, kMusicLevel);
        SDL_SetAudioStreamGetCallback(music_, feed, this);
        SDL_BindAudioStream(device_, music_);
    }
    if ((bite_stream_ = SDL_CreateAudioStream(&kClip, nullptr))) {
        SDL_SetAudioStreamGain(bite_stream_, kBiteLevel);
        SDL_SetAudioStreamGetCallback(bite_stream_, feed_bite, this);
        SDL_BindAudioStream(device_, bite_stream_);
    }
    band_ = std::make_unique<Band>();
    if ((tune_stream_ = SDL_CreateAudioStream(&kClip, nullptr))) {
        SDL_SetAudioStreamGain(tune_stream_, kMusicLevel);
        SDL_SetAudioStreamGetCallback(tune_stream_, feed_tune, this);
        SDL_BindAudioStream(device_, tune_stream_);
    }
    return true;
}

void Mixer::sources(std::map<std::string, fs::path> files) {
    sources_ = std::move(files);
    clips_.clear();
    if (!asked_.empty() && stamp(asked_) != playing_) again_ = true;
}

fs::path Mixer::file_of(const std::string& name, const char* ours) const {
    const auto it = sources_.find(name);
    return it != sources_.end() ? it->second : asset_path(ours);
}

std::string Mixer::stamp(const std::string& music) const {
    std::error_code ec;
    const fs::path file = file_of(music, ("music/" + music + ".ogg").c_str());
    return file.string() + "@" + std::to_string(int64_t(fs::last_write_time(file, ec).time_since_epoch().count()));
}

bool Mixer::can_play(const std::string& file) {
    Sound s;
    int16_t some[256];
    return s.open(file) && s.plays() && s.stereo(some, 64) > 0;
}

void Mixer::music(const std::string& name) {
    if (!music_ || (name == asked_ && !again_)) return;
    asked_ = name, again_ = false, playing_.clear();
    std::unique_ptr<Sound> next;
    if (!name.empty()) {
        playing_ = stamp(name);
        const std::string file = file_of(name, ("music/" + name + ".ogg").c_str()).string();
        next = std::make_unique<Sound>();
        if (!next->open(file) || !next->plays()) log("cannot play the music %s", file.c_str()), next.reset();
    }
    SDL_LockAudioStream(music_);
    std::swap(next_song_, next);
    switching_ = true;
    SDL_UnlockAudioStream(music_);
}

void Mixer::feed(void* me, SDL_AudioStream* stream, int wanted, int) {
    Mixer& m = *static_cast<Mixer*>(me);
    int16_t out[2048];
    for (int left = wanted / 4; left > 0;) {
        if (m.song_ && m.song_->spec.freq != m.song_rate_) {
            m.song_rate_ = m.song_->spec.freq;
            const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, m.song_rate_};
            SDL_SetAudioStreamFormat(stream, &spec, nullptr);
        }
        const float each = 1 / float(m.song_rate_);
        const bool under = m.biting_ || m.tuning_;
        const int n = std::min(left, int(std::size(out) / 2));
        int got = 0;  // Songs loop seamlessly, so start over when the end is reached.
        const bool away = m.duck_ <= 0 && (under || m.breath_ > 0);
        for (bool again = true; !away && got < n && m.song_ && m.gain_ + (m.switching_ ? 0.f : 1.f) > 0;) {
            const int k = m.song_->stereo(out + 2 * got, n - got);
            if (k > 0) got += k, again = true;
            else if (std::exchange(again, false)) m.song_->rewind();
            else break;  // Can't be decoded even from the start.
        }
        std::fill(out + 2 * got, out + 2 * n, int16_t(0));
        for (int i = 0; i < n; ++i) {
            if (m.switching_) {
                m.gain_ = std::max(0.f, m.gain_ - each / kFadeOut);
                if (m.gain_ == 0) m.song_ = std::move(m.next_song_), m.switching_ = false;
            } else if (m.song_) m.gain_ = std::min(1.f, m.gain_ + each / kFadeIn);
            if (under) m.duck_ = std::max(0.f, m.duck_ - each / kDuckOut), m.breath_ = int(kBreath * float(m.song_rate_));
            else if (m.breath_ > 0) --m.breath_;
            else m.duck_ = std::min(1.f, m.duck_ + each / kDuckIn);
            const float d = m.duck_ * m.duck_ * (3 - 2 * m.duck_);
            const float g = m.gain_ * m.gain_ * d;
            out[2 * i] = int16_t(float(out[2 * i]) * g), out[2 * i + 1] = int16_t(float(out[2 * i + 1]) * g);
        }
        SDL_PutAudioStreamData(stream, out, n * 4);
        left -= n;
    }
}

void Mixer::set_levels(float music, float interface, float games) {
    // Perceived loudness is closer to the square of the gain.
    auto square = [](float v) { v = std::clamp(v, 0.f, 1.f); return v * v; };
    if (music_) SDL_SetAudioStreamGain(music_, kMusicLevel * square(music));
    if (tune_stream_) SDL_SetAudioStreamGain(tune_stream_, kMusicLevel * square(music));
    if (bite_stream_) SDL_SetAudioStreamGain(bite_stream_, kBiteLevel * square(games));
    interface_ = square(interface);
    for (SDL_AudioStream* v : voices_) SDL_SetAudioStreamGain(v, interface_);
}

void Mixer::bite(const std::string& file) {
    if (!bite_stream_) return;
    const unsigned turn = ++bites_;
    if (file.empty()) {
        SDL_LockAudioStream(bite_stream_);
        if (bite_) bite_->stopping = true;
        SDL_UnlockAudioStream(bite_stream_);
        return;
    }
    loader_.add([this, file, turn] {
        if (turn != bites_) return;
        auto next = std::make_unique<Bite>();
        if (!next->sound.open(file) || !next->sound.plays()) log("cannot play %s", file.c_str()), next.reset();
        SDL_LockAudioStream(bite_stream_);
        if (turn == bites_ && next) {
            SDL_ClearAudioStream(bite_stream_);
            SDL_SetAudioStreamFormat(bite_stream_, &next->sound.spec, nullptr);
            std::swap(bite_, next), biting_ = true;
        } else if (turn == bites_ && bite_) bite_->stopping = true;
        SDL_UnlockAudioStream(bite_stream_);
    });
}

void Mixer::feed_bite(void* me, SDL_AudioStream* stream, int wanted, int) {
    Mixer& m = *static_cast<Mixer*>(me);
    Bite* b = m.bite_.get();
    if (!b) return;
    const int channels = std::max(1, b->sound.spec.channels), frame = channels * 2;
    const float out_step = 1 / (kBiteOut * float(std::max(1, b->sound.spec.freq)));
    int16_t out[4096];
    bool ended = false;
    for (int left = wanted / frame; left > 0 && !ended;) {
        const int got = b->sound.read(out, std::min(left, int(std::size(out)) / channels));
        if (got <= 0) {
            ended = true;
            break;
        }
        if (b->stopping)
            for (int i = 0; i < got; ++i, b->fade = std::max(0.f, b->fade - out_step))
                for (int k = 0; k < channels; ++k) out[i * channels + k] = int16_t(float(out[i * channels + k]) * b->fade);
        SDL_PutAudioStreamData(stream, out, got * frame);
        left -= got, ended = b->fade <= 0;
    }
    if (ended) m.bite_.reset(), m.biting_ = false;
}

void Mixer::tune(const Tune* tune, const std::string& of) {
    if (!tune_stream_ || (tune ? tuning_ && of == tune_of_ && *tune == tune_ : !tuning_)) return;
    const bool again = !tuning_ || of != tune_of_;
    SDL_LockAudioStream(tune_stream_);
    if (tune) band_->next = *tune, band_->again |= again;
    if (tune && !band_->again) band_->song.load(*tune);
    band_->on = tune;
    SDL_UnlockAudioStream(tune_stream_);
    if (tune) tune_ = *tune, tune_of_ = of;
    if (tune && again) tune_at_ = 0;
    tuning_ = tune != nullptr;
}

void Mixer::note(int track, int note, int shift) {
    if (!tune_stream_) return;
    SDL_LockAudioStream(tune_stream_);
    band_->solo.strike(track, note, 0.22, shift), band_->solo_left = Chip::kRate * 2;
    SDL_UnlockAudioStream(tune_stream_);
}

void Mixer::feed_tune(void* me, SDL_AudioStream* stream, int wanted, int) {
    Mixer& m = *static_cast<Mixer*>(me);
    Band& b = *m.band_;
    constexpr int kFrames = 512;
    for (int left = wanted / 4; left > 0 && (b.on || b.gain > 0 || b.solo_left > 0);) {
        const int n = std::min(left, kFrames);
        if (b.on && b.again && b.gain <= 0) b.song.load(b.next), b.song.restart(), b.again = false, b.gain = 1;
        float song[2 * kFrames] = {}, solo[2 * kFrames] = {};
        if (b.gain > 0) b.song.read(song, n, true);
        if (b.solo_left > 0) b.solo.read(solo, n, false), b.solo_left -= n;
        const bool out = !b.on || b.again;
        int16_t to[2 * kFrames];
        for (int i = 0; i < n; ++i) {
            b.gain = std::clamp(b.gain + (out ? -1.f : 1.f) / (kTuneOut * float(kClip.freq)), 0.f, b.gain > 0 ? 1.f : 0.f);
            // Limit it smoothly, all tracks together can go over the maximum.
            for (int k = 2 * i; k < 2 * i + 2; ++k) to[k] = int16_t(32000 * std::tanh(kTuneLevel * (song[k] * b.gain + solo[k])));
        }
        if (!out) m.tune_at_ = float(b.song.step());
        SDL_PutAudioStreamData(stream, to, n * 4);
        left -= n;
    }
}

void Mixer::set_volume(float v) {
    volume_ = std::clamp(v, 0.f, 1.f);
    // Perceived loudness is closer to the square of the gain.
    if (device_) SDL_SetAudioDeviceGain(device_, volume_ * volume_);
}

void Mixer::sfx(const std::string& name, float pitch) {
    if (name.empty()) return;
    last_ = name, ++sfx_count_;
    if (voices_.empty()) return;
    auto [it, fresh] = clips_.try_emplace(name);
    if (fresh) {
        const std::string file = file_of(name, ("sfx/" + name + ".wav").c_str()).string();
        Sound s;
        if (s.open(file) && s.plays()) {
            std::vector<int16_t> all, part(4096);
            const size_t most = size_t(s.spec.freq) * 2 * size_t(kLongestClip);
            for (int got; all.size() < most && (got = s.stereo(part.data(), int(part.size()) / 2)) > 0;) all.insert(all.end(), part.begin(), part.begin() + got * 2);
            if (all.size() >= most)
                for (size_t i = 0, n = size_t(s.spec.freq) * 2; i < n; ++i) all[all.size() - 1 - i] = int16_t(float(all[all.size() - 1 - i]) * float(i) / float(n));
            const SDL_AudioSpec from{SDL_AUDIO_S16, 2, s.spec.freq};
            uint8_t* converted;
            int length;
            if (SDL_ConvertAudioSamples(&from, reinterpret_cast<const uint8_t*>(all.data()), int(all.size() * 2), &kClip, &converted, &length)) {
                it->second.data.assign(converted, converted + length);
                SDL_free(converted);
            }
        } else log("missing sound %s", file.c_str());
    }
    SDL_AudioStream* v = voices_[next_voice_++ % voices_.size()];
    SDL_ClearAudioStream(v);
    SDL_SetAudioStreamFrequencyRatio(v, pitch);
    SDL_PutAudioStreamData(v, it->second.data.data(), int(it->second.data.size()));
    SDL_FlushAudioStream(v);
}

void Mixer::stop_sfx() {
    for (SDL_AudioStream* v : voices_) SDL_ClearAudioStream(v);
}

void Mixer::game_start(double rate) {
    game_stop();
    if (!device_) return;
    game_rate_ = rate;
    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, int(rate + 0.5)};
    game_ = SDL_CreateAudioStream(&spec, nullptr);
    if (game_) SDL_BindAudioStream(device_, game_);
}

void Mixer::game_stop() {
    if (game_) SDL_DestroyAudioStream(game_);
    game_ = nullptr;
}

void Mixer::game_pause(bool paused) {
    if (!game_) return;
    if (paused) SDL_UnbindAudioStream(game_);
    else if (!SDL_GetAudioStreamDevice(game_)) SDL_BindAudioStream(device_, game_);
}

void Mixer::play(const int16_t* stereo, size_t frames) {
    if (!game_) return;
    // The game and audio clocks never match exactly. Keep about 50 ms queued by playing up to 0.5%
    // faster or slower, which can't be heard, instead of dropping or repeating samples.
    const double target = game_rate_ * 0.05;
    double queued = SDL_GetAudioStreamQueued(game_) / 4.0;
    // Too far behind, probably because the window was suspended. Skip ahead.
    if (queued > target * 4) return;
    SDL_SetAudioStreamFrequencyRatio(game_, float(1 + std::clamp((queued - target) / target, -1.0, 1.0) * 0.005));
    if (queued == 0) {  // Buffer underrun or first call, so rebuild the margin.
        std::vector<int16_t> silence(size_t(target) * 2);
        SDL_PutAudioStreamData(game_, silence.data(), int(silence.size() * 2));
    }
    SDL_PutAudioStreamData(game_, stereo, int(frames * 4));
}

}  // namespace catui
