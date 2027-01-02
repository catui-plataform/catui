#ifndef __ANDROID__
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "api/api.hpp"
#include "core/old_folders.hpp"
#include "core/screen_rate.hpp"
#include "gfx/cursor.hpp"
#include "gfx/present.hpp"
#include "ui/app.hpp"

namespace catui {

// script: used by the tests. Plays buttons and delays in the real window, saves a screenshot and
// exits.
using First = std::unique_ptr<Screen> (*)(App&);
// True while an external program is shown by its own window, because CATui has nothing to add to it.
static bool game_alone(App& app) {
    Screen& s = app.screen();
    if (!s.goes_alone()) return false;
    const Frame* game = s.game();
    const FrameGenLook made = s.frame_gen(app);
    return s.show_alone(game && game->seen() && !app.canvas.colorblind && app.canvas.fines().empty() && app.canvas.glasses().empty() && s.game_filter(app).id.empty() &&
                        !(made.on && !made.dll.empty()) && app.canvas.open_in(s.game_place()));
}
// Lets the system show the game under the window (Session::show_below), if only the interface goes over it.
static void game_below(App& app, const Layout& l) {
    Screen& s = app.screen();
    const Frame* game = s.game();
    const Rect r = l.to_window(s.game_place());
    const Session::Place at{r.x, r.y, r.w, r.h};
    const FrameGenLook made = s.frame_gen(app);  // On if we generate the frames, from the pictures of the game.
    const bool ours = app.canvas.colorblind || !s.game_filter(app).id.empty() || (made.on && !made.dll.empty());
    s.show_below(game && game->seen() && !ours && at.w > 0 && at.h > 0 ? &at : nullptr);
}
// The interface over a game shown by the system: when it has to be given to the graphics card again. The
// performance stats change all the time, so they go to the system too.
class Over {
public:
    Rect patch;  // the part of the canvas that isn't in it, because the system shows it

    // Draws it, and returns true if it isn't the one on the screen.
    bool due(App& app, int w, int h, uint64_t now) {
        if (now - drawn_ < kDraw) return false;
        drawn_ = now, app.draw(w, h);
        const Layout l = canvas_layout(w, h, app.lines());
        Canvas& canvas = app.canvas;
        Session* const session = app.screen().session();
        Rect stats = app.screen().stats_place();
        if (stats.w > 0) stats = intersect(stats.grown(kShadow), {0, 0, canvas.w(), canvas.h()});
        Rect given;
        if (session) {
            const bool any = stats.w > 0 && stats.h > 0;
            const Rect to = l.to_window(stats);
            const Color* const from = any ? &canvas.image().px[size_t(stats.y) * size_t(canvas.w()) + size_t(stats.x)] : nullptr;
            if (any && patch == stats && now - given_ < kStats) given = stats;  // too soon
            else if (session->show_patch(from, canvas.w(), stats.w, stats.h, {to.x, to.y, to.w, to.h}) && any) given = stats, given_ = now;
            canvas.erase(given);
        }
        const Image& image = canvas.image();
        const bool moved = patch != given;
        patch = given;
        if (!moved && image.w == shown_w_ && image.px == shown_) return false;
        shown_ = image.px, shown_w_ = image.w;
        return true;
    }

private:
    static constexpr uint64_t kDraw = 45'000'000, kStats = 95'000'000;
    static constexpr int kShadow = 4;  // of its panel
    std::vector<Color> shown_;
    int shown_w_ = 0;
    uint64_t drawn_ = 0, given_ = 0;
};
static std::string opening;
static int run(First first, std::vector<std::string> script = {}, const std::string& picture = "", const char* id = "catui") {
    SDL_SetAppMetadata("CATui", kVersion, id);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
#ifndef _WIN32
    SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");  // Needed on X11 to import Seamless frames.
#else
    // PC games have focus while CATui shows them, even in fullscreen.
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
#endif
    // SDL overrides the manifest and allows portrait without this
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    // Input handles the fingers, since SDL ignores all but the first one.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    // Treat TV remotes as keyboards, handle the back button ourselves, and don't show the system's
    // on-screen keyboard.
    SDL_SetHint(SDL_HINT_TV_REMOTE_AS_JOYSTICK, "0"), SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1"), SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return log("SDL: %s", SDL_GetError()), 1;
    int code = 0;
    {
        App app(true);
        app.scripted = !script.empty();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
#ifdef __ANDROID__
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);  // see session/underlay
        app.settings.fullscreen = true;
        int screens = 0;
        SDL_free(SDL_GetTouchDevices(&screens));
        app.input.finger = app.input.touch_screen = screens > 0;  // until something else is used
#else
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
        SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (app.settings.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
        SDL_HideCursor();
        SDL_Window* window = SDL_CreateWindow("CATui", 1280, 720, flags);
        if (!window) return log("window: %s", SDL_GetError()), 1;
        SDL_SetWindowMinimumSize(window, 640, 360);
        if (SDL_Surface* icon = SDL_LoadPNG(asset_path("icon/catui-64.png").string().c_str())) {
            SDL_SetWindowIcon(window, icon);
            SDL_DestroySurface(icon);
        }
        {
            Presenter presenter;
            Cursor cursor;
            if (presenter.init(window)) {
                app.gpu = presenter.renderer();
                app.show(first(app));
                bool fullscreen = app.settings.fullscreen;
                uint64_t before = SDL_GetTicksNS();
                double script_at = 0;
                size_t script_next = 0;
                int drawn = 0;
                bool alone = false;  // See game_alone.
                bool fast = false;  // See Screen::fast_screen.
                Over over;
                uint64_t looked = 0;
                // Time spent on update, drawing, upload and swap, since the last delay of the
                // script.
                double spent[4] = {}, longest = 0, since = 0;
                // Android suspends the app right after this event, before the main loop runs, and
                // may kill it later.
                static bool away;
                away = false;
                const SDL_EventFilter rest = [](void* app, SDL_Event* e) {
                    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) static_cast<App*>(app)->rest(), away = true;
                    if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) away = false;
                    return true;
                };
                SDL_AddEventWatch(rest, &app);
                while (!app.quit) {
                    for (SDL_Event e; SDL_PollEvent(&e);) {
                        if (e.type == SDL_EVENT_QUIT) app.quit = true;
                        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) {
                            app.settings.fullscreen = !app.settings.fullscreen;
                            app.settings.save();
                        }
                        // The window manager can also change this (docs/architecture.md, Full
                        // screen). Save it if the player did it. If it was caused by another
                        // window, restore it when we get focus back.
                        const bool entered = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN, focused = SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS;
                        if ((entered || (e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN && focused)) && app.settings.fullscreen != entered) {
                            app.settings.fullscreen = fullscreen = entered;
                            app.settings.save();
                        }
                        if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) app.library.look_soon();
                        if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED && fullscreen && !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN))
                            SDL_SetWindowFullscreen(window, true);
                        app.input.event(e);
                    }
                    // SDL goes around once more before it stops, and that would start the game again.
                    if (away) {
                        SDL_Delay(5), before = SDL_GetTicksNS();
                        over = {};  // the window will be another one, with nothing on it
                        continue;
                    }
                    if (fullscreen != app.settings.fullscreen) SDL_SetWindowFullscreen(window, fullscreen = app.settings.fullscreen);
                    if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)); mode && mode->refresh_rate > 1)
                        app.refresh = mode->refresh_rate;
                    if (const float rate = screen_rate(fast); rate > 1) app.refresh = rate;
                    uint64_t now = SDL_GetTicksNS();
                    double dt = std::min(double(now - before) / 1e9, 0.1);
                    before = now;
                    while (script_next < script.size() && app.time >= script_at) {
                        const std::string& word = script[script_next++];
                        if (Act a = act_from_name(word); a != Act::None) app.input.push(a);
                        else if (word.rfind("open:", 0) == 0) {
                            if (const Game* game = find_game(app.library, word.substr(5))) app.show(make_loading(app, *game));
                            else log("no game like %s", word.substr(5).c_str());
                        } else if (word.rfind("enter:", 0) == 0) app.enter_party(party_code(word.substr(6)));
                        else if (word.rfind("party:", 0) == 0) app.fake_party(word.substr(6));
                        else if (word.rfind("hold:", 0) == 0) app.input.hold_outside(word.substr(5));
                        else if (word.rfind("finger:", 0) == 0) {  // Held at a place of the canvas (finger:320x180), or lifted if there is none.
                            int x = 0, y = 0, w = 1, h = 1;
                            SDL_GetWindowSizeInPixels(window, &w, &h);
                            const float scale = canvas_layout(w, h, app.lines()).scale;
                            if (std::sscanf(word.c_str(), "finger:%dx%d", &x, &y) == 2)
                                app.input.touch(1, (float(x) + 0.5f) * scale, (float(y) + 0.5f) * scale, app.input.fingers.empty() ? Input::Touch::Down : Input::Touch::Move);
                            else app.input.touch(1, app.input.mouse.x, app.input.mouse.y, Input::Touch::Up);
                        }
                        else script_at = app.time + std::atof(word.c_str()), since = app.time, drawn = 0, longest = 0, std::fill(std::begin(spent), std::end(spent), 0.0);
                    }
                    const uint64_t t0 = SDL_GetTicksNS();
                    app.tick(dt);
                    fast = app.screen().fast_screen(app);
                    const uint64_t t1 = SDL_GetTicksNS();
                    if (const bool want = app.typing(); want != app.input.typing)
                        app.input.typing = want, want ? SDL_StartTextInput(window) : SDL_StopTextInput(window);
                    int w, h;
                    // OpenGL counts from the bottom, so the line left out is the one at the top.
                    const int hidden = share_monitor(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr), fullscreen);
                    SDL_GetWindowSizeInPixels(window, &w, &h), h -= hidden;
                    // While the game is alone the canvas isn't shown, it only tells if there is something
                    // to show. Working less often leaves the processor to the game. Short presses of the
                    // keys read by the session still last longer than a turn.
                    constexpr uint64_t kTurn = 33'000'000, kLook = 100'000'000;
                    const bool look = !alone || app.dock.is_open() || now - looked >= kLook;
                    // Over a game shown by the system there is only the interface. Every frame of ours stops
                    // the game on the graphics card for a moment, so it is only given what changed.
                    constexpr uint64_t kStep = 1'000'000'000 / 60;
                    const bool below = app.screen().game() && app.screen().game()->below && !app.dock.is_seen();
                    if (below && !over.due(app, w, h, now)) {
                        if (const uint64_t spent_ns = SDL_GetTicksNS() - now; spent_ns < kStep) SDL_DelayNS(kStep - spent_ns);
                        continue;
                    }
                    if (!below) over = {};
                    if (look && !below) looked = now, app.draw(w, h), alone = picture.empty() && game_alone(app);
                    if (alone) {
                        if (const uint64_t spent_ns = SDL_GetTicksNS() - now; spent_ns < kTurn) SDL_DelayNS(kTurn - spent_ns);
                        continue;
                    }
                    const uint64_t t2 = SDL_GetTicksNS();
                    const Layout layout = canvas_layout(w, h, app.lines());
                    game_below(app, layout);
                    // One per frame, so a screen full of new images doesn't send all of them at once.
                    if (!app.on("play"))
                        if (const auto image = app.art.take_fresh()) presenter.prepare(image);
                    cursor.set(window, app.screen().pointer() && app.input.pointer, app.pointer(), layout.whole(), app.theme().text, app.theme().back, app.time);
                    presenter.draw(app.canvas, layout, app.screen().game(), app.screen().game_place(), w, h, app.screen().game_filter(app), app.screen().frame_gen(app), app.refresh, over.patch);
                    app.frame_gen = presenter.frame_gen();
                    if (const Frame* game = app.screen().game(); game && game->gpu && app.party_grid.wants())
                        if (Image small = presenter.peek(*game); !small.empty()) app.party_grid.show(std::move(small), game->shape());
                    const uint64_t t3 = SDL_GetTicksNS();
                    ++drawn, longest = std::max(longest, double(t3 - now) / 1e6);
                    if (!picture.empty() && script_next == script.size() && app.time >= script_at) {
                        save_png(picture, presenter.read_back(w, h));
                        log("%d frames in %.1f s, %.1f a second: %.1f ms thinking, %.1f drawing, %.1f to the graphics card, %.1f waiting for it; the longest %.1f", drawn, app.time - since, drawn / (app.time - since), spent[0] / drawn, spent[1] / drawn, spent[2] / drawn, spent[3] / drawn, longest);
                        if (app.net) log("party: P%d, frame %lld, late %d, again %d, last mark %llu", app.net->player() + 1, (long long)app.net->frame(), app.net->behind(), app.net->resyncs(), (unsigned long long)app.net->marked());
                        app.quit = true;
                    }
                    presenter.swap(!below);
                    for (auto [i, ns] : {std::pair{0, t1 - t0}, {1, t2 - t1}, {2, t3 - t2}, {3, SDL_GetTicksNS() - t3}}) spent[i] += double(ns) / 1e6;
                    // Hidden windows don't wait for vsync, so limit the frame rate.
                    uint64_t took = SDL_GetTicksNS() - now, least = below ? kStep : uint64_t(0.7e9 / app.refresh);
                    if (took < least) SDL_DelayNS(least - took);
                }
                SDL_RemoveEventWatch(rest, &app);
                app.close_games();  // A core may be using a context shared with the presenter's.
            } else {
                code = 1;
                // Usually a missing or outdated driver. Without a message the app would just close.
                if (picture.empty())
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CATui", tr("O CATui precisa de OpenGL 3.3. Instale ou atualize o driver da placa de vídeo.", "CATui needs OpenGL 3.3. Install or update your graphics driver."), window);
            }
        }
        app.library.pause(), app.app_art.pause();
        finish_writes();
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return code;
}

// catui shot out.png [WxH] right ok 2.5 ...: runs a script (api.hpp) without a window and saves a
// screenshot.
static int shot(int argc, char** argv) {
    // Don't create a file called "--help".
    if (argc < 1 || argv[0][0] == '-') return log("catui shot out.png [words...]"), 2;
    Host host;
    if (Reply r = host.script({argv + 1, argv + argc}); !r.ok) return log("%s", r.text.c_str()), 2;
    return save_png(argv[0], host.look()) ? 0 : 1;
}

// catui call command [json] [-o out.png]: runs one command and prints its reply.
static int call(int argc, char** argv) {
    if (argc < 1) return 2;
    Json args = Json::object();
    std::string picture;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "-o") == 0 && i + 1 < argc) picture = argv[++i];
        else try {
                args = Json::parse(argv[i]);
            } catch (const std::exception& e) {
                return log("%s: %s", argv[i], e.what()), 2;
            }
    Host host;
    Reply r = host.call(argv[0], args);
    std::printf("%s\n", r.text.c_str());
    if (!picture.empty()) save_png(picture, r.picture.empty() ? host.look() : r.picture);
    return r.ok ? 0 : 1;
}

static int help() {
    std::fprintf(stderr, "catui                                    open CATui\n"
                         "catui --home                             open it without the boot\n"
                         "catui other                              another window, for another profile at the same time\n"
                         "catui open \"name\"                        open it in a game: a path, or a part of its name\n"
                         "\nCATui Runtime: games through the architecture of CATui, from the terminal or another front end\n"
                         "catui shot out.png [1920x1080] [home] [right ok 2.5 ...]    a picture without a window\n"
                         "catui window out.png [right ok 2.5 ...]                     the same in a real window, with OpenGL\n"
                         "catui call command ['{json}'] [-o out.png]                  one command without a window\n"
                         "catui mcp                                                   the commands as MCP tools, on stdin and stdout\n"
                         "catui cover core game out.png                               the cover of a game\n\ncommands:\n");
    for (const Command& c : commands()) {
        std::string params;
        for (const Param& p : c.params) params += std::string(" ") + (p.required ? "" : "[") + p.name + (p.required ? "" : "]");
        std::fprintf(stderr, "  %-8s%-22s %s\n", c.name, params.c_str(), c.about);
    }
    return kHelpExit;
}

}  // namespace catui

int main(int argc, char** argv) {
    using namespace catui;
    SDL_SetMainReady();
    std::string mode = argc > 1 ? argv[1] : "";
    // Processes started by CATui must use the same folders as it.
    const bool helper = mode == "seamless-host" || mode == "update-into" || mode == "core-options" || mode == "animate" || mode == "cover";
    if (!helper) move_old_folders();
    find_terminal(mode.empty() || mode == "--home" || mode == "open" || mode == "other");
    First boot = make_first, home = [](App& app) { return make_home(app); };
    if (mode == "seamless-host") return seamless_host(argc - 2, argv + 2);
    if (mode == "update-into" && argc == 4) return update_into(argv[2], std::atoi(argv[3]));
    if (mode == "shot") return shot(argc - 2, argv + 2);
    if (mode == "call") return call(argc - 2, argv + 2);
    if (mode == "mcp") return mcp_server();
    if (mode == "window" && argc > 2) return run(home, {argv + 3, argv + argc}, argv[2]);
    if (mode == "open" && argc == 3) {
        opening = argv[2];
        return run([](App& app) {
            const Game* game = find_game(app.library, opening);
            while (!game && app.library.scanning()) {
                SDL_Delay(10);
                if (app.library.update()) game = find_game(app.library, opening);
            }
            if (!game) log("no game like %s", opening.c_str());
            return game ? make_loading(app, *game) : make_home(app);
        });
    }
    if (mode == "core-options" && argc == 4) return print_core_options(argv[2], std::string(argv[3]) == "pt");
    if (mode == "animate" && argc == 5) return make_animation(argv[2], argv[3], argv[4]);
    if (mode == "cover" && argc == 5) return make_cover({argv[3], argv[2], {}, {}}, argv[4]) ? 0 : 1;
    // Second window, for another profile. Uses a different app id so launchers open it instead of
    // focusing the first one.
    if (mode == "other") return run(boot, {}, "", "catui-other");
    if (mode.empty() || mode == "--home") return run(mode == "--home" ? home : boot);
    return help();
}
