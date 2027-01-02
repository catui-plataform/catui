// Runs libretro cores inside the app, those that draw by themselves and those that need OpenGL
// (core_gl). Vulkan isn't supported.
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_loadso.h>
#include <SDL3/SDL_timer.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "core/pack.hpp"
#include "core/platform.hpp"
#include "core/worker.hpp"
#include "libretro.h"
#include "rc_libretro.h"
#include "session/catui_libretro.h"
#include "session/core_gl.hpp"
#include "session/underlay.hpp"
#include "session/session.hpp"

namespace catui {
namespace {

// Converts all three versions of the core options API to GameOptions. Uses the translated strings
// if the core has them, like RetroArch.
const char* first_of(std::initializer_list<const char*> texts) {
    for (const char* t : texts)
        if (t && *t) return t;
    return "";
}
template <class Definition>
const Definition* same_key(const Definition* list, const char* key) {
    for (const Definition* d = list; d && d->key; ++d)
        if (std::strcmp(d->key, key) == 0) return d;
    return nullptr;
}
template <class Definition>
void read_values(const Definition& d, const Definition* local, GameOption& o) {
    for (int i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX && d.values[i].value; ++i) {
        const char* translated = nullptr;
        for (int k = 0; local && k < RETRO_NUM_CORE_OPTION_VALUES_MAX && local->values[k].value; ++k)
            if (std::strcmp(local->values[k].value, d.values[i].value) == 0) translated = local->values[k].label;
        // Translate common values like on and off. Anything else is shown as the core names it.
        std::string name = first_of({translated, d.values[i].label, d.values[i].value}), word;
        for (char ch : name) word += char(std::tolower(uint8_t(ch)));
        if (word == "enabled" || word == "true" || word == "on") name = tr("ligado", "on");
        else if (word == "disabled" || word == "false" || word == "off") name = tr("desligado", "off");
        o.values.push_back({d.values[i].value, name});
    }
    const char* fallback = first_of({d.default_value});
    o.fallback = o.values.empty() ? "" : o.values.front().first;
    for (const auto& v : o.values)
        if (v.first == fallback) o.fallback = fallback;
}
GameOptions read_v2(const retro_core_options_v2& us, const retro_core_options_v2* local) {
    GameOptions out;
    for (const retro_core_option_v2_category* c = us.categories; c && c->key; ++c) {
        const retro_core_option_v2_category* l = nullptr;
        for (const retro_core_option_v2_category* k = local ? local->categories : nullptr; k && k->key; ++k)
            if (std::strcmp(k->key, c->key) == 0) l = k;
        out.groups.push_back({c->key, first_of({l ? l->desc : nullptr, c->desc, c->key})});
    }
    for (const retro_core_option_v2_definition* d = us.definitions; d && d->key; ++d) {
        const retro_core_option_v2_definition* l = local ? same_key(local->definitions, d->key) : nullptr;
        GameOption o;
        o.key = d->key, o.group = first_of({d->category_key});
        // The shorter name is enough, since the group is shown too.
        o.label = first_of({l ? l->desc_categorized : nullptr, d->desc_categorized, l ? l->desc : nullptr, d->desc, d->key});
        o.info = first_of({l ? l->info_categorized : nullptr, d->info_categorized, l ? l->info : nullptr, d->info});
        read_values(*d, l, o);
        out.all.push_back(std::move(o));
    }
    return out;
}
GameOptions read_v1(const retro_core_option_definition* us, const retro_core_option_definition* local) {
    GameOptions out;
    for (const retro_core_option_definition* d = us; d && d->key; ++d) {
        const retro_core_option_definition* l = same_key(local, d->key);
        GameOption o;
        o.key = d->key;
        o.label = first_of({l ? l->desc : nullptr, d->desc, d->key});
        o.info = first_of({l ? l->info : nullptr, d->info});
        read_values(*d, l, o);
        out.all.push_back(std::move(o));
    }
    return out;
}

// Format: "Name; first|second|third". The first value is the default.
GameOptions read_v0(const retro_variable* list) {
    GameOptions out;
    for (const retro_variable* v = list; v && v->key; ++v) {
        const std::string text = v->value ? v->value : "";
        const size_t from = text.find("; ");
        if (from == std::string::npos) continue;
        GameOption o;
        o.key = v->key, o.label = text.substr(0, from);
        for (size_t at = from + 2; at <= text.size();) {
            const size_t bar = std::min(text.find('|', at), text.size());
            if (bar > at) o.values.push_back({text.substr(at, bar - at), text.substr(at, bar - at)});
            at = bar + 1;
        }
        if (o.values.empty()) continue;
        o.fallback = o.values.front().first;
        out.all.push_back(std::move(o));
    }
    return out;
}

}  // namespace

static std::string lowered(std::string s) {
    for (char& ch : s) ch = char(std::tolower(uint8_t(ch)));
    return s;
}
bool says_yes(const std::string& value) {
    const std::string v = lowered(value);
    return v == "enabled" || v == "true" || v == "on" || v == "yes";
}
static bool says_no(const std::string& value) {
    const std::string v = lowered(value);
    return v == "disabled" || v == "false" || v == "off" || v == "no";
}
bool is_switch(const GameOption& o) {
    return o.values.size() == 2 && ((says_yes(o.values[0].first) && says_no(o.values[1].first)) || (says_no(o.values[0].first) && says_yes(o.values[1].first)));
}
std::vector<std::pair<std::string, std::vector<const GameOption*>>> by_group(const GameOptions& options) {
    std::vector<std::pair<std::string, std::vector<const GameOption*>>> out{{"", {}}};
    for (const auto& g : options.groups) out.push_back({g.second, {}});
    out.push_back({"?", {}});
    for (const GameOption& o : options.all) {
        size_t at = o.group.empty() ? 0 : out.size() - 1;
        for (size_t i = 0; i < options.groups.size(); ++i)
            if (!o.group.empty() && options.groups[i].first == o.group) at = i + 1;
        out[at].second.push_back(&o);
    }
    std::erase_if(out, [](const auto& g) { return g.second.empty(); });
    return out;
}

GameOptions declared_options(const std::filesystem::path& core) {
    static GameOptions* into = nullptr;
    GameOptions out;
    SDL_SharedObject* library = SDL_LoadObject(core.string().c_str());
    if (!library) return out;
    auto set_environment = reinterpret_cast<void (*)(retro_environment_t)>(SDL_LoadFunction(library, "retro_set_environment"));
    auto init = reinterpret_cast<void (*)()>(SDL_LoadFunction(library, "retro_init"));
    auto deinit = reinterpret_cast<void (*)()>(SDL_LoadFunction(library, "retro_deinit"));
    into = &out;
    if (set_environment && init && deinit) {
        // No game is loaded, so only handle the option calls.
        set_environment([](unsigned cmd, void* data) {
            switch (cmd) {
                case RETRO_ENVIRONMENT_GET_LANGUAGE: return *static_cast<unsigned*>(data) = portuguese() ? RETRO_LANGUAGE_PORTUGUESE_BRAZIL : RETRO_LANGUAGE_ENGLISH, true;
                case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: return *static_cast<unsigned*>(data) = 2, true;
                case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: {  // Eden lists the GPU drivers found there.
                    static const std::string system = (data_dir() / "system").string();
                    return *static_cast<const char**>(data) = system.c_str(), true;
                }
                case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: return *into = read_v2(*static_cast<const retro_core_options_v2*>(data), nullptr), true;
                case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: {
                    const auto* both = static_cast<const retro_core_options_v2_intl*>(data);
                    return both->us ? (*into = read_v2(*both->us, both->local), true) : false;
                }
                case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: return *into = read_v1(static_cast<const retro_core_option_definition*>(data), nullptr), true;
                case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL: {
                    const auto* both = static_cast<const retro_core_options_intl*>(data);
                    return *into = read_v1(both->us, both->local), true;
                }
                case RETRO_ENVIRONMENT_SET_VARIABLES: return *into = read_v0(static_cast<const retro_variable*>(data)), true;
                default: return false;
            }
        });
        if (out.all.empty()) init(), deinit();  // Some cores only declare them in retro_init.
    }
    into = nullptr;
    for (GameOption& o : out.all) o.value = o.fallback;
    SDL_UnloadObject(library);
    return out;
}

namespace {

class Libretro;
// Number of open sessions, including those still closing in another thread.
std::atomic<int> g_open{0};
// Libretro callbacks have no user data, so only one session can run at a time.
Libretro* g_active = nullptr;
// See Session::on_frame. Apart from the session, since the core can still be running while that one goes away.
std::mutex g_frame_lock;
std::function<void()> g_frame;
std::atomic<Shaders> g_shaders;

struct Api {
    void (*init)();
    void (*deinit)();
    unsigned (*api_version)();
    void (*get_system_info)(retro_system_info*);
    void (*get_system_av_info)(retro_system_av_info*);
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*set_controller_port_device)(unsigned, unsigned);
    void (*reset)();
    void (*run)();
    size_t (*serialize_size)();
    bool (*serialize)(void*, size_t);
    bool (*unserialize)(const void*, size_t);
    bool (*load_game)(const retro_game_info*);
    void (*unload_game)();
    void* (*get_memory_data)(unsigned);
    size_t (*get_memory_size)(unsigned);
};

void core_log(retro_log_level level, const char* fmt, ...) {
    if (level < RETRO_LOG_WARN) return;
    va_list args;
    va_start(args, fmt);
#ifdef __ANDROID__
    __android_log_vprint(ANDROID_LOG_WARN, "catui core", fmt, args);
#else
    std::fputs("[core] ", stderr);
    std::vfprintf(stderr, fmt, args);
#endif
    va_end(args);
}

std::string id_of(const fs::path& core) {
    std::string id = core.stem().string();
    if (const size_t at = id.rfind("_libretro"); at != std::string::npos) id.resize(at);
    return id;
}

// Cores whose save states are not reliable enough for save slots. Based on savestate_features in
// libretro-super's .info files, for everything below "serialized". Cores that are not listed are
// trusted.
bool weak_states(const fs::path& core) {
    static constexpr const char* kWeak[] = {"citra", "dolphin", "pcsx2", "swanstation",
                                            "cemu", "rpcs3", "shadps4", "eden"};
    return std::any_of(std::begin(kWeak), std::end(kWeak), [id = id_of(core)](const char* weak) { return id == weak; });
}

// Cores with coroutines use fibers on Windows, which only work in the thread that created them.
[[maybe_unused]] bool uses_fibers(const fs::path& core) {
    const auto data = read_file(core);
    constexpr std::string_view name = "SwitchToFiber";
    return data && std::search(data->begin(), data->end(), name.begin(), name.end()) != data->end();
}

class Libretro final : public Session {
public:
    Libretro() { ++g_open; }
    ~Libretro() override {
        // If there is no context, it's better to leave them loaded.
        if (loaded_ && gl_.asked() && !gl_.ready() && !shutdown_ && !start_gl()) library_ = nullptr;
        else {
            const CoreGl::Inside inside(gl_);
            while (loaded_ && gl_.ready() && !shutdown_ && SDL_GetTicks() - gl_from_ < kLeast) api_.run(), SDL_Delay(1);
            if (loaded_) {
                flush();
                gl_.stop();
                api_.unload_game();
            }
            if (ready_) api_.deinit();
        }
        if (library_) SDL_UnloadObject(library_);
        if (g_active == this) g_active = nullptr, g_shaders = Shaders{};
        --g_open;
    }

    bool can_wait() const override { return true; }
    // The others may need their context, or the thread they run in, until the end.
    bool detach() override {
        if (!own_threads_ || !loaded_ || shutdown_ || !gl_.ready() || SDL_GetTicks() - gl_from_ < kLeast) return false;
        const CoreGl::Inside inside(gl_);
        flush(), gl_.stop();
        return true;
    }
    void unload() override {
        api_.unload_game(), api_.deinit();
        loaded_ = ready_ = false;
        SDL_UnloadObject(std::exchange(library_, nullptr));
    }

    bool open(const Launch& launch, std::string& error) {
        if (g_active) return error = tr("já existe um jogo aberto", "a game is already open"), false;
        launch_ = launch, own_threads_ = id_of(launch.core) == "eden" || id_of(launch.core) == "armsx2";
        library_ = SDL_LoadObject(launch.core.string().c_str());
        if (!library_) return error = std::string(tr("o core não abriu: ", "the core did not open: ")) + SDL_GetError(), false;
        bool complete = true;
#define CORE_FN(name) \
    complete &= (api_.name = reinterpret_cast<decltype(api_.name)>(SDL_LoadFunction(library_, "retro_" #name))) != nullptr
        CORE_FN(init); CORE_FN(deinit); CORE_FN(api_version); CORE_FN(get_system_info); CORE_FN(get_system_av_info);
        CORE_FN(set_environment); CORE_FN(set_video_refresh); CORE_FN(set_audio_sample); CORE_FN(set_audio_sample_batch);
        CORE_FN(set_input_poll); CORE_FN(set_input_state); CORE_FN(set_controller_port_device); CORE_FN(reset); CORE_FN(run);
        CORE_FN(serialize_size); CORE_FN(serialize); CORE_FN(unserialize); CORE_FN(load_game); CORE_FN(unload_game);
        CORE_FN(get_memory_data); CORE_FN(get_memory_size);
#undef CORE_FN
        if (!complete || api_.api_version() != RETRO_API_VERSION) return error = tr("este arquivo não é um core Libretro", "this file is not a Libretro core"), false;

        g_active = this;
#ifdef _WIN32
        // The loading screen stops for a moment, but the game runs in the main thread.
        if (uses_fibers(launch.core)) {
            struct Start {
                Libretro* self;
                std::string* error;
                bool ok = false;
            } start{this, &error};
            SDL_RunOnMainThread([](void* data) { auto& s = *static_cast<Start*>(data); s.ok = s.self->load(*s.error); }, &start, true);
            return start.ok;
        }
#endif
        return load(error);
    }
    // After a failed open. The library stays loaded until the destructor.
    void give_up() {
        if (std::exchange(ready_, false)) api_.deinit();
    }

    // Starts the core and the game. Everything after this has to run in the same thread for some
    // cores.
    bool load(std::string& error) {
        const Launch& launch = launch_;
        system_dir_ = (data_dir() / "system").string();
        save_dir_ = (launch.save.empty() ? fs::temp_directory_path() / "catui" : launch.save.parent_path()).string();
        std::error_code ec;
        fs::create_directories(system_dir_, ec);
        fs::create_directories(save_dir_, ec);
        api_.set_environment([](unsigned cmd, void* data) { return g_active && g_active->environment(cmd, data); });
        api_.init();
        ready_ = true;
        api_.set_video_refresh([](const void* d, unsigned w, unsigned h, size_t pitch) { g_active->video(d, int(w), int(h), pitch); });
        api_.set_audio_sample([](int16_t l, int16_t r) { g_active->sound_.insert(g_active->sound_.end(), {l, r}); });
        api_.set_audio_sample_batch([](const int16_t* d, size_t frames) {
            g_active->sound_.insert(g_active->sound_.end(), d, d + frames * 2);
            return frames;
        });
        api_.set_input_poll([] {});
        api_.set_input_state([](unsigned port, unsigned device, unsigned index, unsigned id) { return g_active->input(port, device, index, id); });

        retro_system_info info{};
        api_.get_system_info(&info);
        kind_ = std::string(info.library_name ? info.library_name : "") + "/" + (info.library_version ? info.library_version : "");
        game_path_ = launch.game.string();
        retro_game_info game{};
        game.path = game_path_.c_str();
        if (!info.need_fullpath) {
            auto data = read_file(launch.game);
            if (!data) return error = tr("o arquivo do jogo não abriu", "the game file did not open"), false;
            rom_ = std::move(*data);
            game.data = rom_.data();
            game.size = rom_.size();
        }
        if (!api_.load_game(&game))
            return error = !said_.empty() ? said_.c_str() : refused_gpu_ ? tr("este core só roda com vulkan, ainda não dá", "this core only runs with vulkan: not yet")
                                        : tr("o core recusou este jogo", "the core refused this game"), false;
        loaded_ = true;
        api_.get_system_av_info(&av_);
        for (unsigned port = 0; port < kPlayers; ++port) api_.set_controller_port_device(port, RETRO_DEVICE_JOYPAD);
        if (void* memory = launch.save.empty() ? nullptr : api_.get_memory_data(RETRO_MEMORY_SAVE_RAM)) {
            if (auto saved = read_file(launch.save)) std::memcpy(memory, saved->data(), std::min(saved->size(), api_.get_memory_size(RETRO_MEMORY_SAVE_RAM)));
            saved_ = battery();
        }
        // Real-time clock of the cartridge, saved next to the battery memory.
        if (void* clock = launch.save.empty() ? nullptr : api_.get_memory_data(RETRO_MEMORY_RTC)) {
            if (auto kept = read_file(clock_file())) std::memcpy(clock, kept->data(), std::min(kept->size(), api_.get_memory_size(RETRO_MEMORY_RTC)));
            clock_ = memory(RETRO_MEMORY_RTC);
        }
        return true;
    }

    double fps() const override { return av_.timing.fps > 1 ? av_.timing.fps : 60; }
    double sample_rate() const override { return av_.timing.sample_rate > 1 ? av_.timing.sample_rate : 48000; }
    bool running() const override { return !shutdown_; }
    bool own_threads() const override { return own_threads_; }
    GameShape shape() const override { return own_threads_ ? GameShape::Screen : GameShape::Console; }
    void show_below(const Place* at) override {
        wants_below_ = at && underlay_.surface();
        if (wants_below_ && width_ > 0) underlay_.place(width_, height_, at->x, at->y, at->w, at->h);
    }
    bool show_patch(const uint32_t* from, int stride, int w, int h, const Place& to) override { return below_ && underlay_.patch(from, stride, w, h, to); }
    void take_pictures(std::vector<float>& since) override { since.clear(), since.swap(times_); }
    std::function<std::vector<int>()> processes() const override {
        return [] { return std::vector<int>{process_id()}; };
    }

    void step(const Players& pads, AudioSink& audio) override {
        pads_ = pads;
        // The left stick also acts as the d-pad on consoles without one.
        for (PadState& pad : pads_) {
            if (sticks_) break;
            pad.set(Pad::Left, pad.held(Pad::Left) || pad.sticks[0] < -16000), pad.set(Pad::Right, pad.held(Pad::Right) || pad.sticks[0] > 16000);
            pad.set(Pad::Up, pad.held(Pad::Up) || pad.sticks[1] < -16000), pad.set(Pad::Down, pad.held(Pad::Down) || pad.sticks[1] > 16000);
        }
        sound_.clear();
        // The context has to be created on the main thread, which is the one that calls this.
        if (gl_.asked() && !gl_.ready() && !shutdown_ && !start_gl()) shutdown_ = true;
        if (shutdown_) return;
        const CoreGl::Inside inside(gl_);
        pause(false);
        api_.run();
        if (own_audio_.callback) own_audio_.callback();
        if (!sound_.empty()) audio.play(sound_.data(), sound_.size() / 2);
        // Save the battery memory every 10 seconds, in case we crash.
        if (++steps_ % 600 == 0) flush(false);
        if (moved_ && console_) {
            const std::lock_guard hold(g_frame_lock);  // The emulation may be reading it.
            share_memory(console_);
        }
    }

    // Cores that emulate in their own threads go on between frames, unless they are told to stop.
    void pause(bool on) override {
        if (on && !resting_) underlay_.renew();
        if (own_audio_.set_state && on != resting_) own_audio_.set_state(!(resting_ = on));
    }

    Frame frame() const override {
        float aspect = av_.geometry.aspect_ratio;
        Frame f;
        if (drawn_) f.gpu = gl_.image();
        f.below = below_;
        f.pixels = f.gpu ? nullptr : picture_.data(), f.width = width_, f.height = height_, f.stride = width_, f.aspect = aspect > 0 ? aspect : 0, f.serial = serial_;
        return f;
    }
    Frame grab() override {
        if (below_) {  // The core draws its last picture for us, now that it isn't shown by the system.
            wants_below_ = false;
            const CoreGl::Inside inside(gl_);
            api_.run();
        }
        Frame f = frame();
        if (!f.gpu) return f;
        const CoreGl::Inside inside(gl_);
        gl_.read(picture_);
        f.gpu = nullptr, f.pixels = picture_.data();
        return f;
    }

    const GameOptions* options() const override { return options_.all.empty() ? nullptr : &options_; }
    void set_option(const std::string& key, const std::string& value) override {
        GameOption* o = option(key);
        if (!o || o->value == value) return;
        o->value = value, options_changed_ = true;
        const CoreGl::Inside inside(gl_);
        // Visible options may depend on the value that was changed.
        if (update_display_) update_display_();
    }
    Frame preview() override {  // Runs one frame and restores the state, keeping only the image.
        if (gl_.asked()) {
            if (own_threads_ || !gl_.ready() || shutdown_) return grab();
            // Their states are too big to go back, so the game advances one frame.
            const CoreGl::Inside inside(gl_);
            const Players held = std::exchange(pads_, {});
            api_.run();
            sound_.clear(), pads_ = held;
            return frame();
        }
        std::vector<uint8_t> was(loaded_ ? api_.serialize_size() : 0);
        if (was.empty() || !api_.serialize(was.data(), was.size())) return frame();
        const Players held = pads_;
        pads_ = {};
        api_.run();
        sound_.clear(), pads_ = held;
        api_.unserialize(was.data(), was.size());
        return frame();
    }

    // Only offer save slots if they can be trusted (docs/architecture.md, Saves). Asked every time,
    // since some cores only support states once the game is running.
    bool can_save_state() const override {
        if (gl_.asked() && !gl_.ready()) return false;
        const CoreGl::Inside inside(gl_);
        return !(quirks_ & (RETRO_SERIALIZATION_QUIRK_INCOMPLETE | RETRO_SERIALIZATION_QUIRK_SINGLE_SESSION)) && !weak_states(launch_.core) && api_.serialize_size() > 0;
    }
    bool save_state(const fs::path& file) override {
        const CoreGl::Inside inside(gl_);
        std::vector<uint8_t> data(api_.serialize_size());
        if (data.empty() || !api_.serialize(data.data(), data.size())) return false;
        // Some cores ask for much more than they use. load_state puts the zeros back.
        const auto used = std::find_if(data.rbegin(), data.rend(), [](uint8_t b) { return b != 0; });
        return write_file(file, data.data(), size_t(data.rend() - used));
    }
    bool load_state(const fs::path& file) override {
        auto data = read_file(file);
        if (!data) return false;
        const CoreGl::Inside inside(gl_);
        data->resize(std::max(data->size(), api_.serialize_size()));
        return api_.unserialize(data->data(), data->size());
    }
    void reset() override {
        const CoreGl::Inside inside(gl_);
        api_.reset();
    }
    void desktop(const Desktop& d) override { mouse_ = d; }

    std::vector<uint8_t> snapshot(std::vector<uint8_t> reuse = {}) override {
        const CoreGl::Inside inside(gl_);
        // Asking for the size takes as long as the snapshot in some cores.
        if (reuse.empty() || quirks_ & RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE) reuse.resize(api_.serialize_size());
        if (reuse.empty() || !api_.serialize(reuse.data(), reuse.size())) reuse.clear();
        return reuse;
    }
    bool restore(const std::vector<uint8_t>& data) override {
        const CoreGl::Inside inside(gl_);
        return !data.empty() && api_.unserialize(data.data(), data.size());
    }
    bool can_rewind() const override { return !gl_.asked() && can_save_state(); }
    std::string kind() const override { return kind_; }
    uint64_t mark() override {
        if (const void* ram = api_.get_memory_data(RETRO_MEMORY_SYSTEM_RAM))
            if (const size_t size = api_.get_memory_size(RETRO_MEMORY_SYSTEM_RAM)) return fingerprint(ram, size);
        const std::vector<uint8_t> all = snapshot();
        return fingerprint(all.data(), all.size());
    }
    bool on_frame(std::function<void()> each) override {
        if (!tells_frames_) return false;
        const std::lock_guard hold(g_frame_lock);
        return g_frame = std::move(each), true;
    }
    bool share_memory(unsigned console) override {
        if (no_achievements_) return false;
        console_ = console, moved_ = false;
        const retro_memory_map map{maps_.data(), unsigned(maps_.size())};
        return rc_libretro_memory_init(&regions_, maps_.empty() ? nullptr : &map, [](uint32_t id, rc_libretro_core_memory_info_t* info) {
            info->data = static_cast<uint8_t*>(g_active->api_.get_memory_data(id)), info->size = info->data ? g_active->api_.get_memory_size(id) : 0;
        }, console);
    }
    std::string refuses_hardcore(unsigned console, const std::string& key, const std::string& value) const override {
        const std::string name = kind_.substr(0, kind_.find('/'));
        if (!rc_libretro_is_system_allowed(name.c_str(), console)) return "core";
        // Its settings that make a game easier aren't in the list of rcheevos.
        if (tells_frames_) return "core";
        for (const rc_disallowed_setting_t* all : {rc_libretro_get_disallowed_settings(name.c_str()), rc_libretro_get_disallowed_settings_for_system(name.c_str(), console)})
            for (const GameOption& o : options_.all)
                if (all && (key.empty() || o.key == key) && !rc_libretro_is_setting_allowed(all, o.key.c_str(), (key.empty() ? o.value : value).c_str())) return o.label;
        return "";
    }
    uint32_t peek(uint32_t address, uint8_t* to, uint32_t size) const override { return rc_libretro_memory_read(&regions_, address, to, size); }

    void keep_memory(std::vector<uint8_t>& to) const override {
        to.resize(regions_.total_size);
        uint8_t* at = to.data();
        for (unsigned i = 0; i < regions_.count; at += regions_.size[i++])
            if (regions_.data[i]) std::memcpy(at, regions_.data[i], regions_.size[i]);
            else std::memset(at, 0, regions_.size[i]);
    }

    // For more than two players on a console with two ports, plug the multitap the core offers into
    // the second port.
    void seats(int players) override {
        if (multitap_) api_.set_controller_port_device(1, players > 2 ? multitap_ : unsigned(RETRO_DEVICE_JOYPAD));
    }

    void flush(bool wait = true) override {
        if (launch_.save.empty()) return;
        if (wait) writer_.wait();
        if (unwritten_.exchange(false)) saved_.clear(), clock_.clear();
        if (std::vector<uint8_t> clock = memory(RETRO_MEMORY_RTC); !clock.empty() && clock != clock_) write(clock_file(), clock_ = std::move(clock));
        if (std::vector<uint8_t> now = battery(); !now.empty() && now != saved_) write(launch_.save, saved_ = std::move(now));
        if (wait) writer_.wait();
    }

private:
    bool start_gl() { return gl_from_ = SDL_GetTicks(), gl_.start(int(av_.geometry.max_width), int(av_.geometry.max_height)); }
    std::vector<uint8_t> memory(unsigned which) const {
        auto* at = static_cast<const uint8_t*>(api_.get_memory_data(which));
        return at ? std::vector<uint8_t>(at, at + api_.get_memory_size(which)) : std::vector<uint8_t>();
    }
    std::vector<uint8_t> battery() const { return memory(RETRO_MEMORY_SAVE_RAM); }
    void write(const fs::path& file, const std::vector<uint8_t>& data) {
        writer_.add([this, file, data] {
            if (!write_file(file, data.data(), data.size())) unwritten_ = true, log("could not write %s", file.string().c_str());
        });
    }
    fs::path clock_file() const { return fs::path(launch_.save).replace_extension(".rtc"); }

    bool environment(unsigned cmd, void* data) {
        switch (cmd) {
            case RETRO_ENVIRONMENT_GET_CAN_DUPE: *static_cast<bool*>(data) = true; return true;
            case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
            case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *static_cast<const char**>(data) = system_dir_.c_str(); return true;
            case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char**>(data) = save_dir_.c_str(); return true;
            case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback*>(data)->log = core_log; return true;
            case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: format_ = *static_cast<const retro_pixel_format*>(data); return true;
            case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: av_ = *static_cast<const retro_system_av_info*>(data), gl_.resize(int(av_.geometry.max_width), int(av_.geometry.max_height)); return true;
            case RETRO_ENVIRONMENT_SET_GEOMETRY: av_.geometry = *static_cast<const retro_game_geometry*>(data); return true;
            // Same call as above, using the number from the original libretro.h that some cores
            // were built with.
            case 44:
            // Variable state sizes are fine, anything else is not.
            case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS: {
                auto* quirks = static_cast<uint64_t*>(data);
                quirks_ = *quirks;
                if (quirks_ & RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE) *quirks |= RETRO_SERIALIZATION_QUIRK_FRONT_VARIABLE_SIZE;
                return true;
            }
            case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO: {
                const auto* ports = static_cast<const retro_controller_info*>(data);
                for (int port = 0; port < 2 && ports[port].types; ++port)
                    for (unsigned i = 0; port == 1 && i < ports[port].num_types; ++i)
                        if (ports[port].types[i].desc && lowered(ports[port].types[i].desc).find("multitap") != std::string::npos) multitap_ = ports[port].types[i].id;
                return true;
            }
            case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
                const auto* map = static_cast<const retro_memory_map*>(data);
                maps_.assign(map->descriptors, map->descriptors + map->num_descriptors), moved_ = true;
                return true;
            }
            case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: no_achievements_ = !*static_cast<const bool*>(data); return true;
            case RETRO_ENVIRONMENT_SET_AUDIO_CALLBACK: own_audio_ = data ? *static_cast<const retro_audio_callback*>(data) : retro_audio_callback{}; return true;
            case CATUI_ENVIRONMENT_FRAMES:
                static_cast<catui_frames*>(data)->frame = [] {
                    const std::lock_guard hold(g_frame_lock);
                    if (g_frame) g_frame();
                };
                return tells_frames_ = true;
            case CATUI_ENVIRONMENT_SHADERS: {
                const auto* now = static_cast<const catui_shaders*>(data);
                return g_shaders = Shaders{now->count, now->total}, true;
            }
            case CATUI_ENVIRONMENT_UNDERLAY: {
                auto* under = static_cast<catui_underlay*>(data);
                underlay_.core_asks();
                under->surface = wants_below_ ? underlay_.surface() : nullptr;
                // The hole is only opened once there is something behind it.
                if (under->count) below_ = wants_below_, serial_ += under->count;
                for (unsigned i = 0; i < under->count; ++i) times_.push_back(under->times[i] / 1000);
                if (times_.size() > 240) times_.clear();  // nobody is reading them
                return under->surface != nullptr;
            }
            case RETRO_ENVIRONMENT_SHUTDOWN: shutdown_ = true; return true;
            case RETRO_ENVIRONMENT_SET_HW_RENDER: return refused_gpu_ = !gl_.ask(*static_cast<retro_hw_render_callback*>(data)), !refused_gpu_;
            case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: *static_cast<unsigned*>(data) = CoreGl::preferred(); return true;
            case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT: return true;
            case RETRO_ENVIRONMENT_SET_MESSAGE: said_ = static_cast<const retro_message*>(data)->msg, log("core: %s", said_.c_str()); return true;
            case RETRO_ENVIRONMENT_GET_LANGUAGE:
                *static_cast<unsigned*>(data) = portuguese() ? RETRO_LANGUAGE_PORTUGUESE_BRAZIL : RETRO_LANGUAGE_ENGLISH;
                return true;
            case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *static_cast<unsigned*>(data) = 2; return true;
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: return define(read_v2(*static_cast<const retro_core_options_v2*>(data), nullptr)), true;
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: {
                const auto* both = static_cast<const retro_core_options_v2_intl*>(data);
                if (!both->us) return false;
                return define(read_v2(*both->us, both->local)), true;
            }
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: return define(read_v1(static_cast<const retro_core_option_definition*>(data), nullptr)), true;
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL: {
                const auto* both = static_cast<const retro_core_options_intl*>(data);
                return define(read_v1(both->us, both->local)), true;
            }
            case RETRO_ENVIRONMENT_SET_VARIABLES: return define(read_v0(static_cast<const retro_variable*>(data))), true;
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
                if (const auto* d = static_cast<const retro_core_option_display*>(data); d && d->key)
                    if (GameOption* o = option(d->key)) o->shown = d->visible;
                return true;
            case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
                update_display_ = data ? static_cast<const retro_core_options_update_display_callback*>(data)->callback : nullptr;
                return true;
            case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(data) = options_changed_, options_changed_ = false; return true;
            case RETRO_ENVIRONMENT_GET_VARIABLE: {
                auto* v = static_cast<retro_variable*>(data);
                const GameOption* o = v->key ? option(v->key) : nullptr;
                v->value = o ? o->value.c_str() : nullptr;
                return v->value != nullptr;
            }
            default: return false;
        }
    }

    void video(const void* data, int w, int h, size_t pitch) {
        if (!data) return;  // same picture as before
        ++serial_;
        width_ = w;
        height_ = h;
        below_ = false;
        drawn_ = data == RETRO_HW_FRAME_BUFFER_VALID;
        if (drawn_) {
            gl_.take(w, h);
            if (!gl_.image()) gl_.read(picture_);
            return;
        }
        picture_.resize(size_t(w) * h);
        for (int y = 0; y < h; ++y) {
            const uint8_t* line = static_cast<const uint8_t*>(data) + size_t(y) * pitch;
            uint32_t* out = &picture_[size_t(y) * w];
            if (format_ == RETRO_PIXEL_FORMAT_XRGB8888) {
                auto* in = reinterpret_cast<const uint32_t*>(line);
                for (int x = 0; x < w; ++x) out[x] = 0xff000000u | (in[x] & 0xff) << 16 | (in[x] & 0xff00) | (in[x] >> 16 & 0xff);
            } else {
                auto* in = reinterpret_cast<const uint16_t*>(line);
                bool rgb565 = format_ == RETRO_PIXEL_FORMAT_RGB565;
                for (int x = 0; x < w; ++x) {
                    uint32_t v = in[x], b = v & 31, g = rgb565 ? v >> 5 & 63 : (v >> 5 & 31) << 1, r = rgb565 ? v >> 11 & 31 : v >> 10 & 31;
                    out[x] = 0xff000000u | (b << 3 | b >> 2) << 16 | (g << 2 | g >> 4) << 8 | (r << 3 | r >> 2);
                }
            }
        }
    }

    GameOption* option(const std::string& key) {
        for (GameOption& o : options_.all)
            if (o.key == key) return &o;
        return nullptr;
    }
    // Applies the player's choices to the declared options, if the core still supports those
    // values.
    void define(GameOptions declared) {
        for (GameOption& o : declared.all) {
            o.value = o.fallback;
            if (auto chosen = launch_.options.find(o.key); chosen != launch_.options.end())
                for (const auto& v : o.values)
                    if (v.first == chosen->second) o.value = v.first;
        }
        options_ = std::move(declared);
    }

    int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) {
        // Touch screens (DS, 3DS), used with the mouse.
        if (device == RETRO_DEVICE_POINTER && port == 0 && index == 0) {
            const bool there = mouse_.x >= 0 && mouse_.y >= 0;
            if (id == RETRO_DEVICE_ID_POINTER_X) return int16_t(there ? mouse_.x * 65534 - 32767 : 0);
            if (id == RETRO_DEVICE_ID_POINTER_Y) return int16_t(there ? mouse_.y * 65534 - 32767 : 0);
            return id == RETRO_DEVICE_ID_POINTER_PRESSED || id == RETRO_DEVICE_ID_POINTER_COUNT ? there && (mouse_.buttons & 1) : 0;
        }
        // Citra takes the position from the pointer but the press from the mouse.
        if (device == RETRO_DEVICE_MOUSE) return port == 0 && id == RETRO_DEVICE_ID_MOUSE_LEFT && mouse_.x >= 0 && mouse_.y >= 0 && (mouse_.buttons & 1);
        if (port >= kPlayers) return 0;
        const PadState& pad = pads_[port];
        if (device == RETRO_DEVICE_JOYPAD) return id == RETRO_DEVICE_ID_JOYPAD_MASK ? int16_t(pad.buttons) : int16_t(id < 16 ? pad.buttons >> id & 1 : 0);
        if (device == RETRO_DEVICE_ANALOG && index < 2 && id < 2) return sticks_ |= index == RETRO_DEVICE_INDEX_ANALOG_LEFT, pad.sticks[index * 2 + id];
        if (device == RETRO_DEVICE_ANALOG && index == RETRO_DEVICE_INDEX_ANALOG_BUTTON && id < 16) {
            const int trigger = id == RETRO_DEVICE_ID_JOYPAD_L2 ? pad.triggers[0] : id == RETRO_DEVICE_ID_JOYPAD_R2 ? pad.triggers[1] : 0;
            return int16_t(trigger ? trigger : pad.buttons >> id & 1 ? 0x7fff : 0);
        }
        return 0;
    }

    // Some cores crash when they are unloaded without ever getting their context (Mupen64Plus, Dolphin)
    // or while they are still starting in a thread (PPSSPP), so let them live for a moment first, in ms.
    static constexpr uint64_t kLeast = 1000;
    Launch launch_;
    CoreGl gl_;
    uint64_t gl_from_ = 0;  // When it got its context.
    bool drawn_ = false;  // The last frame was drawn with OpenGL.
    bool sticks_ = false;  // The core reads the left stick.
    Desktop mouse_;
    SDL_SharedObject* library_ = nullptr;
    Api api_{};
    bool ready_ = false, loaded_ = false, shutdown_ = false, refused_gpu_ = false, own_threads_ = false;
    std::string system_dir_, save_dir_, game_path_, kind_;
    Underlay underlay_;
    bool wants_below_ = false, below_ = false;
    std::vector<float> times_;  // in seconds, between the pictures shown below
    std::string said_;  // Last message of the core, it may be why a game was refused.
    unsigned multitap_ = 0;
    // moved_: the core gave other maps since regions_ was made.
    std::vector<retro_memory_descriptor> maps_;
    rc_libretro_memory_regions_t regions_{};
    unsigned console_ = 0;
    bool moved_ = false, no_achievements_ = false, tells_frames_ = false;
    std::vector<uint8_t> rom_, saved_, clock_;
    std::atomic<bool> unwritten_ = false;
    Worker writer_;
    GameOptions options_;
    bool options_changed_ = false;
    retro_core_options_update_display_callback_t update_display_ = nullptr;
    retro_audio_callback own_audio_{};
    bool resting_ = true;  // Last state given to own_audio_.
    retro_system_av_info av_{};
    retro_pixel_format format_ = RETRO_PIXEL_FORMAT_0RGB1555;
    std::vector<uint32_t> picture_;
    int width_ = 0, height_ = 0;
    // quirks_: serialization quirks reported by the core.
    uint64_t serial_ = 0, steps_ = 0, quirks_ = 0;
    std::vector<int16_t> sound_;
    Players pads_{};
};

}  // namespace

Shaders shaders_building() { return g_shaders; }

std::unique_ptr<Session> open_libretro(const Launch& launch, std::string& error) {
    // Wait for the previous session to finish closing.
    for (int i = 0; g_open && i < 400; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    auto session = std::make_unique<Libretro>();
    bool opened = false;
    auto open = [&] {
        opened = session->open(launch, error);
        if (!opened) session->give_up();
    };
#ifdef __ANDROID__
    // the thread locals of a core are destroyed by its own code when the thread ends, so unload it after that
    std::thread(open).join();
#else
    open();
#endif
    if (!opened) return nullptr;
    return session;
}

}  // namespace catui
