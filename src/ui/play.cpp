// Runs a game, regardless of the type of session. It starts behind the loading card, silent and
// hidden, until there is something to see. The menu button opens the dock, which pauses the game
// and adds its quick menu (`game_menu`). The game can also stay paused while other screens are open
// (`App::leave_game`).
#include <chrono>
#include <cmath>
#include <thread>

#include "gfx/present.hpp"
#include "library/saves.hpp"
#include "ui/tiles.hpp"

namespace catui {
namespace {

// Pixel art background for games shown in a panel, based on dark.jpeg and white.jpeg from the Godot
// version. Uses a small palette with ordered dithering and a halftone pattern.
Color between(Color a, Color b, float t) {
    auto channel = [&](int shift) { return uint32_t(std::lround(float((a >> shift) & 255) * (1 - t) + float((b >> shift) & 255) * t)) << shift; };
    return channel(0) | channel(8) | channel(16) | 0xff000000u;
}

// Checks if the frame is more than a black screen, using a grid of samples.
bool shows_something(const Frame& f) {
    if (!f.pixels || f.width < 1 || f.height < 1) return false;
    int lit = 0, seen = 0;
    const int sx = std::max(1, f.width / 32), sy = std::max(1, f.height / 24);
    for (int y = sy / 2; y < f.height; y += sy)
        for (int x = sx / 2; x < f.width; x += sx, ++seen) {
            const uint32_t p = f.pixels[size_t(y) * size_t(f.stride) + size_t(x)];
            lit += std::max({p & 255, p >> 8 & 255, p >> 16 & 255}) > 40;
        }
    return lit * 100 >= seen;  // 1% is enough for a logo or a line of text.
}

// Discards the audio while the game is hidden.
struct Silence final : AudioSink {
    void play(const int16_t*, size_t) override {}
};

Image game_background(int w, int h, bool dark) {
    static const Color night[] = {rgb(0x0f1013), rgb(0x141519), rgb(0x191b20), rgb(0x1f2127), rgb(0x26282f), rgb(0x2e3139), rgb(0x373a43), rgb(0x41444e)};
    static const Color day[] = {rgb(0xffffff), rgb(0xeefcfd), rgb(0xd5f8f9), rgb(0xb4f2f4), rgb(0x8eecef), rgb(0x67e5ea), rgb(0x45dde4), rgb(0x2fd2db)};
    static const Color lilac[] = {rgb(0xf4f1fd), rgb(0xe3dcf9), rgb(0xcfc4f3), rgb(0xbcaeed), rgb(0xab9de8), rgb(0x9c8fe3), rgb(0x8e82de), rgb(0x8277d8)};
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    constexpr int steps = 6;
    auto lit = [&](float x, float y) {
        const float fx = x / float(w), fy = y / float(h);
        auto spot = [&](float cx, float cy, float sx, float sy) { return std::exp(-(sx * (fx - cx) * (fx - cx) + sy * (fy - cy) * (fy - cy))); };
        if (dark) return std::clamp(0.62f * spot(0.05f, 1.05f, 2.2f, 3) + 0.35f * spot(0.95f, 0.05f, 4, 6) + 0.22f * fy, 0.f, 1.f);
        return std::clamp(0.25f + 0.55f * fy + 0.45f * fx * (1 - spot(0.38f, -0.05f, 3, 4)) - 0.5f * spot(0.38f, -0.05f, 3, 4), 0.f, 1.f);
    };
    Image out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float fx = float(x) / float(w), fy = float(y) / float(h), dither = (float(bayer[y & 3][x & 3]) + 0.5f) / 16;
            const float t = lit(float(x), float(y)) * (steps - 1);
            int step = int(t) + (t - std::floor(t) > dither ? 1 : 0);
            const int bend = int(0.45f * float(h) * (fx - 0.3f) * (fx - 0.3f)), cx = x / 6, cy = (y + bend) / 6;
            const float middle = lit(float(cx * 6 + 1), float(cy * 6 + 1 - bend));
            const int size = middle > 0.5f + 0.06f * float((cx + 2 * cy) % 4) ? 2 : 1;
            if (middle > 0.12f && x % 6 < size && (y + bend) % 6 < size) step += 2;
            step = std::clamp(step, 0, 7);
            if (dark) {
                out.at(x, y) = night[step];
                continue;
            }
            // Blend the lilac in three steps, so dithering only mixes similar colors.
            const float lilac_amount = std::min(1.f, 1.25f * std::exp(-(10 * fx * fx + 8 * (fy - 1) * (fy - 1))));
            const int mix = std::min(3, int(lilac_amount * 3 + dither));
            out.at(x, y) = mix == 0 ? day[step] : mix == 3 ? lilac[step] : between(day[step], lilac[step], float(mix) / 3);
        }
    return out;
}

class Play final : public Screen {
public:
    const char* name() const override { return "play"; }
    Play(App& app, const Game& game, std::unique_ptr<Session> session, LoadCard card, const std::string& back_to, double loaded)
        : game_(game), closings_(app.closings), log_(app.play_log), achievements_(app.achievements), session_(std::move(session)), back_to_(back_to), card_(std::move(card)), loaded_(loaded) {
        processes_ = session_->processes();
        // Otherwise the program plays its own audio.
        if (session_->sample_rate() > 0) app.mixer.game_start(session_->sample_rate());
        hide_mouse_ = own_program() && app.settings.hides_mouse(game_);
        if (app.net && !session_->can_save_state()) app.end_net(), app.alert(tr("esse core não sincroniza com a party", "this core cannot be played by a party"));
        if ((along_ = app.net != nullptr)) app.net->opened(*session_);
        tell_core(app);
        achievements_.open(game_, *session_, app.achievement_rules(&game_));
        watch_ = {[this](const std::vector<uint8_t>* memory) { achievements_.frame(memory); }, [this] { achievements_.restore({}); }};
    }
    ~Play() override { count(), achievements_.close(session_.get()), closings_.add(std::move(session_)); }
    bool pointer() const override { return waiting_ || (!(hide_mouse_ && !paused_) && session_->pointer()); }
    bool busy() const override { return waiting_; }

    const Game* open_game() const override { return &game_; }

    // Save slots for the quick menu. Loading focuses the most recent one, saving an empty one or
    // the oldest.
    std::vector<Menu::Item> slots(App& app, bool saving, int& first) {
        App* a = &app;
        std::vector<Menu::Item> out;
        const fs::path state = game_.launch().state;
        int64_t newest = 0, oldest = INT64_MAX;
        first = 0;
        for (int slot = 1; slot <= kSlots; ++slot) {
            const fs::path file = state_slot(state, slot);
            const int64_t at = written(file);
            Menu::Item item;
            item.text = "slot " + std::to_string(slot), item.empty = at == 0, item.about = at ? when_text(at) : tr("vazio", "empty");
            if (at)
                if (Image picture = load_image(state_picture(file).string()); !picture.empty()) item.picture = std::make_shared<const Image>(std::move(picture));
            if (saving ? at < oldest : at > newest) first = slot - 1;
            newest = std::max(newest, at), oldest = std::min(oldest, at);
            item.danger = saving && at;
            if (saving) item.run = [this, a, file, slot] {
                const bool kept = session_->save_state(file);
                if (kept) {  // Never the ones of the state that was there.
                    std::error_code ec;
                    const std::vector<uint8_t> earning = achievements_.state();
                    if (earning.empty()) fs::remove(state_achievements(file), ec);
                    else write_file(state_achievements(file), earning.data(), earning.size());
                }
                if (kept) save_png(state_picture(file).string(), copy(session_->grab())), a->art.changed(state_picture(file));
                a->mixer.sfx(kept ? "flash" : "back"), a->alert(kept ? tr("salvo no slot ", "saved in slot ") + std::to_string(slot) : tr("não deu pra salvar", "could not save"));
                a->back_to_game();
            };
            else if (at) item.run = [this, a, file] {
                if (achievements_.hardcore()) return no_states(*a);
                if (!session_->load_state(file)) return a->alert(tr("não deu pra carregar", "could not load it"));
                achievements_.restore(read_file(state_achievements(file)).value_or(std::vector<uint8_t>{}));
                if (a->net) a->net->again();
                a->back_to_game();
            };
            out.push_back(std::move(item));
        }
        return out;
    }

    static void no_states(App& app) { app.mixer.sfx("back"), app.alert(tr("no hardcore não dá pra carregar", "states cannot be loaded in hardcore")); }

    void game_menu(App& app, std::vector<Menu::Item>& items) override {
        App* a = &app;
        // In netplay only the host controls the game.
        const bool guest = along_ && app.net && !app.net->hosts();
        if (session_->can_save_state() && !guest) {
            for (const bool saving : {false, true}) {
                Menu::Item item;
                item.text = saving ? tr("salvar", "save") : tr("carregar", "load"), item.icon = saving ? mask::save : mask::import;
                if (!saving && achievements_.hardcore()) item.run = [a] { no_states(*a); };
                else item.inside = [this, a, saving](int& first) { return slots(*a, saving, first); };
                items.push_back(std::move(item));
            }
        }
        if (!guest) items.push_back({tr("reiniciar", "restart"), [this, a] {
            session_->reset(), achievements_.reset();
            if (a->net) a->net->again();
            a->back_to_game();
        }, nullptr, mask::undo});
        items.push_back({tr("ajustes", "settings"), [a] { a->dock.open_game_settings(*a); }, nullptr, mask::sliders});
        items.push_back({guest ? tr("sair", "leave") : tr("fechar", "close"), [this, a] {
            a->dock.close();
            if (a->on("play")) return leave(*a);
            // This also destroys the screen if the game is paused behind another one.
            a->drop_kept_game();
        }, nullptr, mask::leave});
    }

    void rest(App&) override { count(), session_->flush(), session_->pause(true); }  // step() resumes it
    Json place() const override { return Json(Json::Object{{"screen", back_to_}, {"game", game_.path.string()}}); }
    const GameOptions* game_options() const override { return session_->options(); }
    GameShape shape() const override { return session_->shape(); }
    bool goes_alone() const override { return session_->goes_alone(); }
    bool show_alone(bool on) override { return session_->show_alone(on && !waiting_ && !paused_ && !leaving_ && (!grid_.w || session_->shows_itself())); }
    Rect stats_place() const override { return stats_at_; }
    Session* session() override { return session_.get(); }
    void show_below(const Session::Place* at) override { session_->show_below(waiting_ || paused_ || leaving_ || shown_ < kIn || grid_.w ? nullptr : at); }
    void set_game_option(App& app, const std::string& key, const std::string& value) override {
        const GameOptions* all = session_->options();
        if (!all) return;
        // Core options have to match for everyone and can't change during netplay.
        if (along_) return app.alert(tr("não dá pra mudar no jogo da party", "it cannot be changed in the game of a party"));
        if (!achievements_.refuses(key, value).empty()) return app.mixer.sfx("back"), app.alert(tr("não pode no hardcore", "not allowed in hardcore"));
        session_->set_option(key, value);
        for (const GameOption& o : all->all)  // Only store the options that differ from the core's.
            if (o.key == key) app.settings.choose_option(game_, game_.core_id, o, o.value);
        // Each preview would be a frame of advance with some cores.
        if (paused_ && !achievements_.hardcore()) frame_ = session_->preview(), still_ = copy(session_->grab());
    }

    void act(App& app, Act a) override {
        if (waiting_ && a == Act::Back && !leaving_) {
            leaving_ = true, app.end_net();
            app.mixer.sfx("back"), app.mixer.game_stop();
            return app.show(make_back(app, back_to_, game_.path));
        }
        // Home button, since Start belongs to the game. Also Back on TV remotes, which may have no
        // other button.
        if (waiting_ || leaving_ || (a != Act::Menu && !(a == Act::Back && app.input.remote()))) return;
        app.dock.open(app);
    }

    void update(App& app, double dt) override {
        play(app, dt);
        if (!waiting_ && !leaving_) share(app);
    }
    // The others in the grid see our game (PartyGrid).
    void share(App& app) {
        grid_ = app.party_grid.shown() && frame_.shape() > 0 ? app.party_grid.place(frame_.shape()) : Rect{};
        if (grid_.w) app.party_grid.glow(frame_);
        if (!app.party_grid.wants()) return;
        // With a window the ones on the graphics card are read by the presenter, which doesn't wait.
        if (frame_.pixels) app.party_grid.show(frame_);
        else if (frame_.gpu && !app.visible) app.party_grid.show(session_->grab());
    }

    void play(App& app, double dt) {
        // External programs and cores with their own threads can't be sped up, and netplay has its own pace.
        const bool fast = session_->fps() > 0 && !session_->own_threads() && !along_;
        touch_.update(app, game_, app.on("play") && !waiting_ && !leaving_ && !app.dock.is_open() && !app.player_page.is_open(), fast, frame_.shape());
        // Not every change: drawing over the game costs it time.
        if (app.time - told_ >= 0.25) told_ = app.time, building_ = shaders_building().count, tell_core(app);
        if (waiting_) return wait(app, dt);
        shown_ += dt;
        if (shown_ < kOut) card_.update(dt, 1);
        if (leaving_) return;
        if (along_) return go_along(app, dt);
        // A game shown by its own window is covered first, so the dock opens over its picture.
        if (const bool open = app.dock.is_open(); open != paused_ && !(open && session_->alone() && session_->running()) && (!open || achievements_.can_pause())) pause(app, open);
        if (paused_) return void(hide_mouse_ = own_program() && app.settings.hides_mouse(game_));
        if (!session_->running()) return leave(app);
        // The dock can be open for a moment before hardcore lets it pause.
        step(app, dt, app.mixer, app.dock.is_open() ? Players{} : app.input.players(app.settings.mapping(app.library.runner(game_))));
    }

    // Netplay games keep running while the dock or another screen is open, without input.
    void go_along(App& app, double dt) {
        Netplay* net = app.net.get();
        const bool here = app.on("play") && !app.dock.is_open() && !app.player_page.is_open();
        // Don't pass the button that closed the dock to the game.
        if (here && !here_) wait_release_ = true;
        here_ = here;
        // Wait for the new leader to take over.
        gone_ = net && net->end() == Netplay::End::Gone ? gone_ + dt : 0;
        const char* why = !net || net->end() == Netplay::End::Closed ? tr("o jogo da party acabou", "the game of the party is over") : net->end() == Netplay::End::Core ? tr("o core daqui é outra versão", "the core here is another version") :
                          gone_ > 8 ? tr("quem começou o jogo saiu", "who began the game left") : nullptr;
        if (why || !session_->running()) {
            if (why) app.alert(why);
            if (app.on("play")) return leave(app);
            return app.drop_kept_game();
        }
        if (net->player() != player_) player_ = net->player(), app.alert(tr("você é o P", "you are P") + std::to_string(player_ + 1));
        Players pads{};
        if (here)
            for (const PadState& p : app.input.players(app.settings.mapping(app.library.runner(game_)))) {
                pads[0].buttons |= p.buttons;
                for (size_t i = 0; i < p.sticks.size(); ++i)
                    if (std::abs(int(p.sticks[i])) > std::abs(int(pads[0].sticks[i]))) pads[0].sticks[i] = p.sticks[i];
                for (size_t i = 0; i < p.triggers.size(); ++i) pads[0].triggers[i] = std::max(pads[0].triggers[i], p.triggers[i]);
            }
        Silence silence;
        step(app, dt, app.on("play") ? static_cast<AudioSink&>(app.mixer) : silence, pads);
    }

    // Runs the game hidden and muted until it shows something, then pauses it until the loading
    // card finishes (minimum_visible_seconds in the Godot version). Gives up waiting after
    // kWaitMost.
    void wait(App& app, double dt) {
        loaded_ += dt;
        if (leaving_) return;
        if (!session_->running()) {
            leaving_ = true, app.end_net();
            app.mixer.sfx("back"), app.mixer.game_stop(), app.alert(tr("o jogo fechou antes de aparecer", "the game closed before it appeared"));
            return app.show(make_back(app, back_to_, game_.path));
        }
        Netplay* net = along_ ? app.net.get() : nullptr;
        if (along_ && (!net || net->end() != Netplay::End::None || (!net->hosts() && loaded_ > 40 && !net->begun()))) {
            leaving_ = true, app.alert(net && net->end() == Netplay::End::Core ? tr("o core daqui é outra versão", "the core here is another version") : tr("o jogo da party acabou", "the game of the party is over")), app.end_net();
            app.mixer.sfx("back"), app.mixer.game_stop();
            return app.show(make_back(app, back_to_, game_.path));
        }
        if (net && !net->hosts()) {
            Silence silence;
            const int64_t was = net->frame();
            step(app, dt, silence, {});
            seen_ = seen_ || (net->begun() && net->frame() != was);
        } else if (net) net->play(*session_, dt, 0, {}, still_silent_);
        if (!seen_ && !(net && !net->hosts())) {
            Silence silence;
            step(app, dt, silence, {});
            waited_ += dt;
            if (frame_.pixels) seen_ = shows_something(frame_);
            else if (frame_.serial && waited_ >= next_look_) {
                // GPU frame. Reading it back is slow, so only do it a few times per second.
                next_look_ = waited_ + 0.25;
                seen_ = shows_something(session_->grab());
            }
            seen_ = seen_ || session_->shows_itself();
            if (seen_ || waited_ >= kWaitMost) seen_ = true, session_->pause(true), frame_ = session_->frame();
            else if (session_->fps() <= 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));  // Without a window, app time runs faster than the program.
        }
        const bool others = net && net->waits();
        if (going_ < 0 && seen_ && !others && loaded_ >= kShown - kFill) going_ = loaded_;
        const bool going = going_ >= 0;
        const Friend* who = others && seen_ ? app.party.find(net->waited()) : nullptr;
        status_ = going ? tr("pronto", "ready") : who ? tr("esperando ", "waiting for ") + who->name : net && !net->hosts() ? std::string(tr("entrando no jogo da party", "joining the game of the party")) : building_ ? building() : std::string(tr("preparando os primeiros quadros", "preparing the first frames"));
        card_.update(dt, going ? 1.f : 0.04f + 0.8f * (1 - float(std::exp(-loaded_ / 1.5))), going ? 16.f : 10.f);
        if (going && loaded_ >= going_ + kFill && net && net->hosts() && !net->begun()) net->begin(*session_);
        if (going && loaded_ >= going_ + kFill) waiting_ = false, session_->pause(false);
    }

    void count() {
        if (played_ > 0) log_.add(game_.path, std::exchange(played_, 0));
    }

    void step(App& app, double dt, AudioSink& audio, Players pads) {
        if (!waiting_ && (played_ += dt) >= kCount) count();
        if (wait_release_) {  // Don't pass the button that selected "resume" to the game.
            wait_release_ = std::any_of(pads.begin(), pads.end(), [](const PadState& p) { return p.buttons != 0; });
            pads = {};
        }
        // If the monitor runs at the speed of the console, run exactly one frame per refresh for
        // perfect pacing. We measure it first, since not every desktop reaches its refresh rate.
        // Otherwise follow the clock.
        double fps = session_->fps();
        pace_ += (dt - pace_) * 0.05;
        int steps;
        if (fps <= 0) steps = 1;
        else if (std::fabs(app.refresh - fps) < 0.35 && std::fabs(pace_ * app.refresh - 1) < 0.03) steps = dt > 1.6 / fps ? 2 : 1;
        else {
            // Hidden windows run less often, so netplay has to catch up in larger steps.
            const bool follows = along_ && app.net && !app.net->hosts();
            owed_ = std::min(owed_ + dt * fps * (follows ? app.net->speed() : 1), along_ ? 12.0 : 4.0);
            steps = int(owed_);
            owed_ -= steps;
        }
        const bool measured = app.settings.stats.on && !waiting_;
        const auto began = std::chrono::steady_clock::now();
        if (along_ && app.net && (!waiting_ || !app.net->hosts())) steps = app.net->play(*session_, dt, steps, pads[0], audio, achievements_.playing() ? &watch_ : nullptr);
        else
            for (int i = 0; i < steps * (touch_.hurries() ? kHurry : 1); ++i) session_->step(pads, i < steps ? audio : still_silent_), achievements_.frame();
        frame_ = session_->frame();
        // Time the frame was due, not when it was rendered.
        if (fps > 0) frame_.at = std::chrono::duration<double>(began.time_since_epoch()).count() - owed_ / fps;
        if (measured) measure(app, dt, steps, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
        else since_ = -1;
        session_->desktop(waiting_ ? Desktop{} : desktop(app));
    }

    // Records frame times for the performance stats. External programs report their own. For cores,
    // `took` is the time in ms to run `steps` frames.
    void measure(const App& app, double dt, int steps, float took) {
        const double fps = session_->fps();
        // What reaches the screen, with the frames in between. The fps of a core with its own threads is only
        // how often we call it.
        if (app.frame_gen.kind == FrameGenState::Working && (fps <= 0 || session_->own_threads() || app.frame_gen.fps > fps * 1.05)) {
            if (app.frame_gen.since > 0) stats_.frames.add(app.frame_gen.since);
            return void(since_ = -1);
        }
        if (fps <= 0) {
            session_->take_pictures(pictures_);
            for (float t : pictures_) stats_.frames.add(t);
            return;
        }
        if (since_ >= 0) since_ += dt;  // Negative while there is no previous frame.
        if (session_->own_threads()) {
            session_->take_pictures(pictures_);
            for (float t : pictures_) stats_.frames.add(t);
            if (frame_.below) return void((since_ = -1, measured_ = frame_.serial));
            if (frame_.serial == measured_) return;
            if (since_ > 0) stats_.frames.add(float(since_));
            return void((since_ = 0, measured_ = frame_.serial));
        }
        if (!steps) return;
        work_ = known(work_) ? work_ + (took / float(steps) - work_) * 0.05f : took / float(steps);
        // Games with their own pace are aligned to the monitor's refresh (like 60 fps on 144 Hz).
        // Carry over that rounding, so it isn't shown as an irregular frame time.
        if (since_ > 0) {
            drift_ += since_ - 1 / fps;
            const bool late = dt > 1.5 / app.refresh || std::fabs(drift_) > 1.05 / app.refresh;
            stats_.frames.add(float(std::max(0.0005, 1 / fps + (late ? drift_ : 0))));
            if (late) drift_ = 0;
        }
        since_ = 0;
    }

    void draw(App& app, Canvas& c) override {
        if (waiting_) return c.clear(app.theme().back), card_.draw(app, c, status_, 0);
        const GameView view = view_of(app);
        dark_ = app.settings.dark;
        under(app, c, view);
        shown_at_ = at_;
        if (paused_ || app.dock.is_seen()) c.fill_round(at_, 0, radius(app, view));
        else if (shown_ < kIn && frame_.gpu) {
            // Reading back GPU frames is slow, so grow the visible area instead of scaling an
            // image.
            const float k = std::clamp(float(shown_ / kIn), 0.f, 1.f), grow = 0.86f + 0.14f * (1 - std::pow(1 - k, 3.f));
            const int w = int(std::lround(float(at_.w) * grow)), h = int(std::lround(float(at_.h) * grow));
            shown_at_ = {at_.cx() - w / 2, at_.cy() - h / 2, w, h};
            c.fill_round(shown_at_, 0, int(std::lround(float(radius(app, view)) * grow)));
        } else if (shown_ < kIn && frame_.pixels) {
            const float k = std::clamp(float(shown_ / kIn), 0.f, 1.f), grow = 0.86f + 0.14f * (1 - std::pow(1 - k, 3.f));
            const float alpha = 1 - std::pow(1 - std::clamp(float(shown_ - 0.04) / 0.26f, 0.f, 1.f), 3.f);
            const int w = int(std::lround(float(at_.w) * grow)), h = int(std::lround(float(at_.h) * grow));
            entering_ = copy(frame_);
            c.picture(entering_, {at_.cx() - w / 2, at_.cy() - h / 2, w, h}, int(std::lround(float(radius(app, view)) * grow)), 1, 0, 0, alpha);
        // Transparent, so the game is visible below the canvas.
        } else c.fill_round(at_, 0, radius(app, view));
        if (grid_.w) app.party_grid.draw(app, c);
        touch_.draw(c);
        if (shown_ < kOut) {
            const float under = 0.5f + 0.5f * std::cos(3.14159265f * std::clamp(float(shown_ - 0.065) / 0.295f, 0.f, 1.f));
            c.dim(app.theme().back, under);
            card_.draw(app, c, status_, float(shown_ / kOut));
        } else if (!app.dock.is_seen()) draw_over(app, c);
    }
    // Drawn separately, so the dock doesn't blur it.
    void draw_over(App& app, Canvas& c) override {
        if (!waiting_ && along_ && app.net && app.net->starved()) {
            const std::string wait = tr("esperando o host", "waiting for the host");
            const Rect box{c.w() / 2 - Canvas::text_width(wait) / 2 - 18, 14, Canvas::text_width(wait) + 36, 19};
            draw_panel(app, c, box, true), draw_loading(app, c, box.x + 11, box.cy(), 4), c.text(box.x + 23, box.cy() - 2, wait, app.theme().text);
        }
        if (!waiting_ && shown_ >= kOut && building_) {
            const std::string what = building();
            const StatsPlace& at = catui::stats_place(app.settings.stats.place);
            const int w = Canvas::text_width(what) + 16;
            const bool right = app.settings.stats.on && at.y > 0 && at.x <= 0;
            const Rect box{right ? c.w() - w - 6 : 6, c.h() - 23, w, 17};
            draw_panel(app, c, box, true), c.text(box.x + 8, box.cy() - 2, what, app.theme().text);
        }
        Rect& stats = stats_at_ = {};
        if (!waiting_ && shown_ >= kOut && app.settings.stats.on) stats = stats_.draw(app, c, app.reading(processes_), {frame_.width, frame_.height, app.visible ? work_ : 1.5f, shown_});
        if (!waiting_ && shown_ >= kOut) app.party_overlay.draw(app, c, stats);
    }
    bool in_body() const override { return touch_.in_body(); }
    const Frame* game() const override { return waiting_ ? nullptr : &frame_; }
    Rect game_place() const override { return shown_at_; }
    FrameGenLook frame_gen(const App& app) const override {
        FrameGenLook look = waiting_ || core_generates_ ? FrameGenLook{} : app.settings.lossless(game_);
        // The limit applies to the game, not to the generated frames.
        look.dll = app.lossless_dll, look.limit = 0;
        if (look.on && !look.dll.empty()) look.model = lossless_model(look.dll, look.model);
        return look;
    }
    bool fast_screen(const App& app) const override {
        return !waiting_ && !app.lossless_dll.empty() && app.settings.lossless(game_).on;
    }
    GameFilter game_filter(const App& app) const override { return waiting_ ? GameFilter{} : app.settings.filter(game_); }

private:
    // Gives the core its frame generation settings, or turns it off there if CATui does it.
    void tell_core(const App& app) {
        const GameOptions* const options = session_->options();
        if (!lossless_option(options, "_frame_gen")) return;
        FrameGenLook look = app.settings.lossless(game_);
        look.dll = app.lossless_dll;
        core_generates_ = core_generates(options, look);
        for (const auto& [key, value] : core_lossless(*options, look, app.refresh)) session_->set_option(key, value);
    }
    GameView view_of(const App& app) const { return app.settings.view(game_, session_->shape()); }
    std::string building() const { return tr("compilando shaders: ", "building shaders: ") + std::to_string(building_); }
    int radius(const App& app, const GameView& view) const { return grid_.w ? app.look.tile() : touch_.in_body() ? 2 : is_rounded(view.fit, view.size) ? app.look.game() : 0; }
    void under(App& app, Canvas& c, const GameView& view) {
        if (grid_.w) {
            at_ = grid_fit(grid_, frame_.shape());
            background(c);
            return app.party_grid.draw_under(app, c);
        }
        if (touch_.in_body() && touch_.plate().w == c.w() && touch_.plate().h == c.h()) {
            const Rect room = touch_.screen();
            at_ = place_game(frame_, Fit::Adjust, kFitSizes.most, room.w, room.h).moved(room.x, room.y);
            return c.restore(touch_.plate());
        }
        at_ = place_game(frame_, view.fit, view.size, c.w(), c.h());
        if (view.fit == Fit::Fill || own_program()) return c.clear(brand::black);
        background(c);
    }
    void background(Canvas& c) {
        if (back_.w != c.w() || back_.h != c.h() || back_dark_ != dark_) back_ = game_background(c.w(), c.h(), back_dark_ = dark_);
        c.restore(back_);
    }

    void pause(App& app, bool on) {
        paused_ = on;
        since_ = -1;  // Don't count the time while paused as a frame.
        wait_release_ = !on;  // Don't pass the button that closed the dock to the game.
        app.mixer.game_pause(on);
        if (on) session_->flush(false), still_ = copy(session_->grab()), frame_ = session_->frame();
        session_->pause(on);
    }
    Desktop desktop(App& app) const {
        Desktop d;
        if (!app.input.muted()) d.keys = app.input.keys;
        if (app.input.chat_key >= 0) d.keys[size_t(app.input.chat_key)] = false;
        for (const Binding& b : bindings())
            if (b.act == Act::Menu)
                for (int k : b.keys) d.keys[size_t(k)] = false;
        const Mouse m = app.mouse();
        if (!app.input.taken && at_.w > 0 && at_.h > 0 && m.x >= float(at_.x) && m.y >= float(at_.y) && m.x < float(at_.right()) && m.y < float(at_.bottom()))
            d.x = (m.x - float(at_.x)) / float(at_.w), d.y = (m.y - float(at_.y)) / float(at_.h);
        if (const float w = float(app.canvas.w()), h = float(app.canvas.h()); at_.w > 0 && w > 0 && h > 0)
            d.left = float(at_.x) / w, d.top = float(at_.y) / h, d.right = float(at_.right()) / w, d.bottom = float(at_.bottom()) / h;
        d.buttons = app.input.buttons;
        d.wheel = int(std::lround(m.wheel));
        return d;
    }
    void leave(App& app) {
        leaving_ = true, app.end_net();
        app.mixer.game_stop();
        const GameView view = view_of(app);
        Canvas around;
        around.resize(app.canvas.w(), app.canvas.h());
        under(app, around, view);
        app.close_game_juice(around.image(), paused_ ? still_ : copy(session_->grab()), at_, radius(app, view));
        app.show(make_back(app, back_to_, game_.path));
    }

    static constexpr double kOut = 0.36, kIn = 0.6;
    static constexpr int kHurry = 3;  // Times the normal speed.
    static constexpr double kCount = 60;
    static constexpr double kShown = 2.4;
    static constexpr double kFill = 0.32;
    // Some programs take this long to compile their shaders.
    static constexpr double kWaitMost = 60;
    Game game_;
    Closings& closings_;
    PlayLog& log_;
    Achievements& achievements_;
    Netplay::Watch watch_;
    double played_ = 0;  // Seconds not in the log yet.
    std::unique_ptr<Session> session_;
    std::string back_to_;
    LoadCard card_;
    StatsPanel stats_;
    TouchPad touch_;
    Sensors::Processes processes_;
    double since_ = -1, drift_ = 0;
    uint64_t measured_ = 0;  // Frame::serial of the last one in the stats.
    std::vector<float> pictures_;
    float work_ = kUnknown;  // Average time in ms to run a frame.
    std::string status_;
    Frame frame_;
    Image still_;
    Image back_;
    Image entering_;
    bool dark_ = true, back_dark_ = true;
    Rect at_;  // Position in canvas pixels.
    Rect shown_at_;  // Smaller than at_ during the opening animation.
    Rect grid_;  // Place of our game among those of the party, empty if it's alone.
    Rect stats_at_;  // Of the performance stats, empty if off.
    unsigned building_ = 0;  // Shaders, as last shown.
    double told_ = 0;
    bool core_generates_ = false;  // Not CATui.
    double shown_ = 0, owed_ = 0, pace_ = 0;
    // loaded_: time since the card opened. going_: when the logo started its final animation.
    double loaded_ = 0, waited_ = 0, going_ = -1, next_look_ = 0;
    bool waiting_ = true, seen_ = false;
    bool leaving_ = false, wait_release_ = true, paused_ = false;
    bool along_ = false, here_ = true;  // along_: netplay. here_: nothing is covering the game.
    int player_ = -1;
    double gone_ = 0;
    Silence still_silent_;
    bool hide_mouse_ = false;
};

}  // namespace

std::unique_ptr<Screen> make_play(App& app, const Game& game, std::unique_ptr<Session> session, LoadCard card, const std::string& back_to, double loaded) {
    return std::make_unique<Play>(app, game, std::move(session), std::move(card), back_to, loaded);
}

}  // namespace catui
