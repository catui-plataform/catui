// Loading screen, based on game_load.gd. The image of the game turns into its logo, which fills up
// as it loads. The game is opened in another thread, to keep the animation running. `Play` then
// takes over the loading card until the game shows its first frame.
#include <SDL3/SDL_init.h>

#include <cmath>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

#include "core/launcher.hpp"
#include "core/platform.hpp"
#include "library/proton.hpp"
#include "library/emulators.hpp"
#include "library/saves.hpp"
#include "ui/save_choice.hpp"
#include "ui/tiles.hpp"

namespace catui {
namespace {

constexpr double kHand = 0.45;  // Minimum time before switching to Play, to let the image fade out.

// Shared with the thread. If the user cancels, the thread closes the session itself.
struct Job {
    std::mutex lock;
    bool done = false;
    // Also checked by external programs while waiting for their first frame.
    std::atomic<bool> abandoned = false;
    std::atomic<bool> closing = false;  // Waiting for the last game.
    std::atomic<bool> steam = false, through = false;  // Waiting for Steam to open, and then for it to open the game.
    std::unique_ptr<Session> session;
    std::string error;
};

class Loading final : public Screen {
public:
    const char* name() const override { return "loading"; }
    bool busy() const override { return true; }
    bool asks() const override { return choice_.is_open(); }
    Loading(App& app, const Game& game, Handoff from)
        : game_(game), from_(std::move(from)), card_(app, game, !from_.icon.empty()), back_to_(app.on("library") ? "library" : app.on("achievements") ? "achievements" : app.on("files") ? "files" : "home"), job_(std::make_shared<Job>()) {
        app.drop_kept_game(), app.closings.hurry(), app.processors.begin();
        const Emulator* files = game.emulator.empty() ? core_files(game.core_id) : nullptr;
        const Emulator* own = game.emulator.empty() ? files : emulator(game.emulator_id);
        if (own && own->app) {
            opens_in_ = own->name;
            open_ = [activity = game.emulator.string(), how = own->app->how, path = game.path] { return launcher::play(activity, how, path); };
            return;
        }
        const auto chosen = app.settings.options(game, game.emulator.empty() ? game.core_id : game.emulator_id);
        Launch launch = game.launch(game.emulator.empty() ? std::map<std::string, std::string>{} : chosen);
        app.achievements.lend(game, app.achievement_rules(&game));
        launch.refresh = app.refresh;
        if (const FrameGenLook look = app.settings.lossless(game); look.on && look.limit > 0 && !app.lossless_dll.empty()) launch.refresh = look.limit;
        if (game.emulator.empty()) launch.options = chosen;
        if (app.net) {  // Netplay uses the host's options and save, so don't touch the player's own.
            launch.options = app.net->start().options;
            if (!app.net->hosts()) launch.save.clear();
        }
        start_ = [job = job_, launch, own, files, left = app.closings.left(), lossless = app.lossless_dll, steam = app.steam.start_of(launch.game, app.settings.steam_opens)]() mutable {
            std::string error;
            std::unique_ptr<Session> session;
            auto emulator = std::make_shared<Hold>();
            while ((job->closing = *left > 0) && !job->abandoned) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            bool free = !job->closing && (!own || emulator->take(hold_of(*own)));
            // The previous instance may still be closing.
            for (int i = 0; !free && own && i < 40 && !job->abandoned; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100)), free = emulator->take(hold_of(*own));
            if (!free) error = tr("esse emulador está aberto em outra janela", "that emulator is open in another window");
            else {
                if (own) settle_saves(*own);
                if (files) prepare_core(*files, lossless);
                prepare_prefix(launch), keep_shared_save(launch);
                start_steam(launch, steam, job->abandoned, job->steam);
                job->through = launch.through;
                session = launch.seamless() ? open_seamless(launch, error, job->abandoned) : open_libretro(launch, error);
                if (session) session->holds = emulator;
            }
            std::lock_guard hold(job->lock);
            job->done = true;
            if (job->abandoned) {
                // Cores may have to be closed in the main thread (session/libretro). Programs can take
                // a while, so they are closed here.
                if (session && !launch.seamless()) SDL_RunOnMainThread([](void* s) { delete static_cast<Session*>(s); }, session.release(), false);
                return;
            }
            job->session = std::move(session), job->error = std::move(error);
        };
        begin(app);
    }
    // Another app of the device. See make_opening.
    Loading(App& app, const Game& as, const std::string& name, const fs::path& picture, std::function<bool()> open, Handoff from)
        : game_(as), from_(std::move(from)), card_(app, as, false, picture), back_to_(app.on("apps") ? "apps" : "home"), open_(std::move(open)), app_name_(name), job_(std::make_shared<Job>()) {
        app.drop_kept_game();
    }
    ~Loading() override {
        std::lock_guard hold(job_->lock);
        job_->abandoned = true;
    }

    Json place() const override { return Json(Json::Object{{"screen", back_to_}, {"game", game_.path.string()}}); }
    // The other app covered this screen, so the player finds the one they came from when they return.
    void rest(App& app) override {
        if (opened_at_ >= 0) back(app);
    }

    void act(App& app, Act a) override {
        if (choice_.is_open()) {
            const SaveChoice::Went went = choice_.act(app, a);
            if (went == SaveChoice::Went::Back) back(app);
            else if (went != SaveChoice::Went::Stay) app.cloud_saves.choose(app, went == SaveChoice::Went::Cloud);
            return;
        }
        if (a == Act::Back) {
            app.mixer.sfx("back");
            back(app);
        }
    }

    void update(App& app, double dt) override {
        time_ += dt;
        if (time_ > kCover) from_.under = {};
        if (open_) return hand_over(app, dt);
        choice_.update(app, dt);
        if (start_ && !gone_) begin(app);
        if (!ready_) {
            std::unique_lock hold(job_->lock);
            if (job_->done) ready_ = true, session_ = std::move(job_->session), error_ = std::move(job_->error);
        }
        if (ready_ && !session_) {
            log("%s: %s", game_.path.string().c_str(), error_.c_str());
            app.mixer.sfx("back");
            app.alert(error_);
            return back(app);
        }
        // Fake progress that slows down over time, so it never reaches the end before the game
        // appears.
        status_ = start_ ? app.cloud_saves.bringing() ? tr("baixando o save...", "downloading the save...") : tr("conferindo o save...", "checking the save...") : job_->closing && time_ > 0.5 ? tr("fechando o jogo anterior...", "closing the last game...") : job_->steam ? tr("abrindo a steam...", "opening steam...") : job_->through && !ready_ ? tr("a steam está abrindo o jogo...", "steam is opening the game...") : time_ < 0.5 ? tr("iniciando o jogo", "starting the game") : tr("carregando...", "loading...");
        if (const Shaders s = shaders_building(); !ready_ && s.total) status_ = tr("montando shaders ", "building shaders ") + std::to_string(s.count) + "/" + std::to_string(s.total);
        card_.update(dt, 0.04f + 0.8f * (1 - float(std::exp(-time_ / 1.5))), 10.f);
        if (ready_ && time_ >= kHand) {
            if (!gone_) gone_ = true, app.show(make_play(app, game_, std::move(session_), card_, back_to_, time_));
        } else if (!ready_ && time_ >= kHand) {
            // Without a window, app time runs faster than the thread.
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    void draw(App& app, Canvas& c) override {
        const Theme& t = app.theme();
        const Canvas::Kept& under = from_.under;
        if (time_ < kCover && under.image.w == c.w() && under.image.h == c.h()) c.restore(under), c.dim(t.back, std::sin(1.5707963f * float(time_ / kCover)));
        else c.clear(t.back);
        card_.draw(app, c, status_, 0);
        // Timing from MENU_ICON_FADE_* in the Godot version.
        const float k = std::clamp(float(time_ - 0.08) / 0.28f, 0.f, 1.f), going = k * k * k;
        if (!from_.icon.empty() && going < 1) {
            const Rect& r = from_.at;
            const int w = int(std::lround(float(r.w) * (1 + 0.06f * going))), h = int(std::lround(float(r.h) * (1 + 0.06f * going)));
            const Rect at{r.cx() - w / 2, r.cy() - h / 2, w, h};
            const int radius = int(std::lround(float(from_.radius) * (1 + 0.06f * going)));
            if (from_.fine) c.fine(from_.fine, from_.icon, at, radius, 1, 0, 0, 1 - going, from_.crop);
            else c.picture(from_.icon, at, radius, 1, 0, 0, 1 - going);
        }
        choice_.draw(app, c);
    }

private:
    // Once its save is the last one, see CloudSaves::before.
    void begin(App& app) {
        const CloudSaves::Gate gate = app.cloud_saves.before(app, game_);
        if (gate == CloudSaves::Gate::Go) return std::thread(std::exchange(start_, {})).detach();
        if (gate == CloudSaves::Gate::Ask && !choice_.is_open()) choice_.open(app, *app.cloud_saves.asked());
    }
    // Runs in another app, which takes a moment to cover this screen (see rest).
    void hand_over(App& app, double dt) {
        status_ = opens_in_.empty() ? tr("abrindo...", "opening...") : tr("abrindo no ", "opening in ") + opens_in_;
        card_.update(dt, 0.04f + 0.96f * (1 - float(std::exp(-time_ / 0.7))), 10.f);
        if (gone_ || time_ < kOpening) return;
        if (opened_at_ >= 0) {
            if (time_ - opened_at_ > kNothingCame) app.play_log.back(false), back(app);
            return;
        }
        opened_at_ = time_;
        if (open_()) return opens_in_.empty() ? void() : app.play_log.left(game_.path);
        const std::string& name = opens_in_.empty() ? app_name_ : opens_in_;
        log("%s: %s did not open", game_.path.string().c_str(), name.c_str());
        app.mixer.sfx("back"), app.alert(name + tr(" não abriu", " did not open"));
        back(app);
    }

    void back(App& app) {
        if (gone_) return;
        gone_ = true, app.end_net();
        app.show(make_back(app, back_to_, game_.path));
    }

    static constexpr double kOpening = 0.7, kNothingCame = 10;
    static constexpr double kCover = 0.36;  // backdrop_reveal_seconds in the Godot version.
    Game game_;
    Handoff from_;
    LoadCard card_;
    std::string back_to_;
    std::function<void()> start_;  // Opens the game. Empty once it began.
    SaveChoice choice_;
    std::function<bool()> open_;  // Set if it runs in another app.
    std::string opens_in_, app_name_;  // Name of the emulator, or of the app itself.
    double opened_at_ = -1;
    std::shared_ptr<Job> job_;
    std::unique_ptr<Session> session_;
    std::string error_, status_;
    double time_ = 0;
    bool ready_ = false, gone_ = false;
};

}  // namespace

std::unique_ptr<Screen> make_back(App& app, const std::string& from, const fs::path& game) {
    return make_place(app, app.place_with(from, game));
}

std::unique_ptr<Screen> make_loading(App& app, const Game& game, Handoff from) { return std::make_unique<Loading>(app, game, std::move(from)); }

std::unique_ptr<Screen> make_opening(App& app, const Game& as, const std::string& name, const fs::path& picture, std::function<bool()> open, Handoff from) {
    return std::make_unique<Loading>(app, as, name, picture, std::move(open), std::move(from));
}

}  // namespace catui
