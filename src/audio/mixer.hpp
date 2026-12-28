#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "core/tune.hpp"
#include "core/worker.hpp"
#include "session/session.hpp"

struct SDL_AudioStream;
struct stb_vorbis;

namespace catui {

class Mixer final : public AudioSink {
public:
    Mixer();
    ~Mixer();
    bool open();  // If there is no audio device, everything else still works silently.
    void set_volume(float v);
    // Volume of the music, interface sounds and game sound clips (bite), from 0 to 1.
    void set_levels(float music, float interface, float games);
    // Replaces built-in sounds and music with the player's own files (library/mods), by name. Call
    // it again when any of them changes.
    void sources(std::map<std::string, fs::path> files);
    // Checks if the file is a WAV, MP3 or Ogg Vorbis we can read.
    static bool can_play(const std::string& file);
    // Plays assets/sfx/<name>.wav. A pitch above 1 is faster and higher.
    void sfx(const std::string& name, float pitch = 1);
    void stop_sfx();
    // Last requested sound, even if it wasn't audible. Used by the API.
    const std::string& last_sfx() const { return last_; }
    unsigned sfx_count() const { return sfx_count_; }  // Increases with every sfx().
    // Loops assets/music/<name>.ogg, fading from the previous one. Pass an empty string to stop.
    // Does nothing if it's already playing, so it can be called every frame.
    void music(const std::string& name);
    // Plays a game sound clip once, with the music lowered. Replaces the current one. Pass an empty
    // string to fade it out.
    void bite(const std::string& file);
    // Loops a tune with the music lowered, or fades it out with nullptr. Can be called every frame:
    // changes are heard without starting over, unless `of` (whose tune it is) changes.
    void tune(const Tune* tune, const std::string& of = "");
    // Current step of the tune with a fraction, or -1 without an audio device.
    float tune_at() const { return tune_stream_ ? tune_at_.load() : -1; }
    // Plays a single note or drum, see Chip::strike.
    void note(int track, int note, int shift = 0);

    void game_start(double sample_rate);
    void game_stop();
    void game_pause(bool paused);
    void play(const int16_t* stereo, size_t frames) override;

private:
    struct Clip {
        std::vector<uint8_t> data;
    };
    uint32_t device_ = 0;
    float volume_ = 1, interface_ = 1;
    std::map<std::string, Clip> clips_;
    std::vector<SDL_AudioStream*> voices_;
    size_t next_voice_ = 0;
    std::string last_;
    unsigned sfx_count_ = 0;
    SDL_AudioStream* game_ = nullptr;
    double game_rate_ = 48000;

    std::map<std::string, fs::path> sources_;
    fs::path file_of(const std::string& name, const char* ours) const;
    std::string stamp(const std::string& music) const;

    // Music is streamed from the audio thread (feed). The compressed file is kept in memory and
    // decoded as needed. State shared by both threads is protected by the stream lock.
    struct Close {
        void operator()(stb_vorbis* v) const;
    };
    struct Sound;
    static void feed(void* me, SDL_AudioStream* stream, int wanted, int total);
    SDL_AudioStream* music_ = nullptr;
    std::string asked_;  // Main thread only.
    std::string playing_;
    bool again_ = false;
    std::unique_ptr<Sound> song_, next_song_;  // next_song_ starts once song_ has faded out.
    int song_rate_ = 32000;
    bool switching_ = false;
    float gain_ = 0;
    float duck_ = 1;
    int breath_ = 0;  // Samples of silence left before the music comes back.

    // Game sound clip, decoded in feed_bite on the audio thread.
    struct Bite;
    static void feed_bite(void* me, SDL_AudioStream* stream, int wanted, int total);
    SDL_AudioStream* bite_stream_ = nullptr;
    std::unique_ptr<Bite> bite_;
    std::atomic<bool> biting_ = false;
    std::atomic<unsigned> bites_ = 0;
    Worker loader_;

    // Tune of a profile page, synthesized in feed_tune on the audio thread.
    struct Band;
    static void feed_tune(void* me, SDL_AudioStream* stream, int wanted, int total);
    SDL_AudioStream* tune_stream_ = nullptr;
    std::unique_ptr<Band> band_;
    Tune tune_;  // Main thread only, like tune_of_.
    std::string tune_of_;
    std::atomic<bool> tuning_ = false;
    std::atomic<float> tune_at_ = 0;
};

}  // namespace catui
