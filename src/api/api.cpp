#include "api/api.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include <SDL3/SDL_timer.h>

#include "gfx/cursor.hpp"
#include "gfx/present.hpp"

namespace catui {

const Game* find_game(const Library& library, const std::string& query) {
    if (query.empty()) return nullptr;
    const std::string q = lower(query);
    for (const Game& g : library.games())
        if (g.path == fs::path(query) || lower(g.name) == q) return &g;
    for (const Game& g : library.games())
        if (lower(g.name).find(q) != std::string::npos) return &g;
    return nullptr;
}

static Reply fail(std::string text) { return {false, std::move(text), {}}; }

static std::string state(Host& host) {
    App& app = host.app;
    const Layout l = canvas_layout(host.w, host.h, app.lines());
    char text[320];
    std::snprintf(text, sizeof text, "screen %s // time %.2f s // window %dx%d // canvas %dx%d // mouse %d,%d // %s // %s // %zu games // sound %s", app.screen().name(), app.time,
                  host.w, host.h, l.w, l.h, host.mouse_x, host.mouse_y, app.settings.dark ? "dark" : "light", app.settings.portuguese ? "pt" : "en",
                  app.library.games().size(), app.mixer.last_sfx().empty() ? "-" : app.mixer.last_sfx().c_str());
    return text;
}
static Reply done(Host& host) { return {true, state(host), {}}; }

static int number(const Json& args, const char* key) { return int(std::lround(args[key].as_number())); }

const std::vector<Command>& commands() {
    static const std::vector<Command> all = {
        {"state", "Where the app is: screen, time, window, mouse, theme, language, games, the last sound of the interface.", {}, [](Host& h, const Json&) { return done(h); }},
        {"look", "A picture of the window, as the player would see it (the mouse cursor too).", {},
         [](Host& h, const Json&) { return Reply{true, state(h), h.look()}; }},
        {"press", "Buttons, one after the other: up down left right ok back menu edit prev next view mail (the notifications) debug.",
         {{"buttons", "string", "the buttons, apart by spaces: \"right right ok\""}},
         [](Host& h, const Json& a) {
             std::string list = a["buttons"].str_or(""), one;
             for (size_t i = 0; i <= list.size(); ++i)
                 if (i == list.size() || list[i] == ' ') {
                     if (one.empty()) continue;
                     Act act = act_from_name(one);
                     if (act == Act::None) return fail("not a button: " + one);
                     // Draw first, since clickable areas are registered while drawing.
                     h.app.draw(h.w, h.h);
                     h.app.input.push(act), h.app.tick(1 / 60.0), one.clear();
                 } else one += list[i];
             return done(h);
         }},
        {"wait", "Lets time pass, at 60 frames a second.", {{"seconds", "number", "how long"}},
         [](Host& h, const Json& a) { return h.play(std::clamp(a["seconds"].as_number(), 0.0, 600.0)), done(h); }},
        {"mouse", "Moves the mouse, in pixels of the canvas (state and look say its size), holding the left button or not.",
         {{"x", "integer", ""}, {"y", "integer", ""}, {"down", "boolean", "the left button held", false}},
         [](Host& h, const Json& a) { return h.put_mouse(number(a, "x"), number(a, "y"), a["down"].as_bool()), done(h); }},
        {"click", "Presses and lets go the left button at a place of the canvas.", {{"x", "integer", ""}, {"y", "integer", ""}},
         [](Host& h, const Json& a) {
             h.put_mouse(number(a, "x"), number(a, "y"), false), h.put_mouse(number(a, "x"), number(a, "y"), true);
             return h.put_mouse(number(a, "x"), number(a, "y"), false), done(h);
         }},
        {"rclick", "Presses and lets go the right button at a place of the canvas: back.", {{"x", "integer", ""}, {"y", "integer", ""}},
         [](Host& h, const Json& a) { return h.put_mouse(number(a, "x"), number(a, "y"), false), h.put_mouse(number(a, "x"), number(a, "y"), false, 4), done(h); }},
        {"wheel", "Turns the wheel of the mouse at a place of the canvas.", {{"x", "integer", ""}, {"y", "integer", ""}, {"steps", "integer", "up; less than 0: down"}},
         [](Host& h, const Json& a) { return h.put_mouse(number(a, "x"), number(a, "y"), false), h.put_mouse(number(a, "x"), number(a, "y"), false, 0, number(a, "steps")), done(h); }},
        {"drag", "Drags with the left button from one place of the canvas to another.",
         {{"x0", "integer", ""}, {"y0", "integer", ""}, {"x1", "integer", ""}, {"y1", "integer", ""}},
         [](Host& h, const Json& a) {
             h.put_mouse(number(a, "x0"), number(a, "y0"), false), h.put_mouse(number(a, "x0"), number(a, "y0"), true);
             // Hold it for a few frames, like a person would.
             for (int i = 0; i < 15; ++i) h.put_mouse(number(a, "x1"), number(a, "y1"), true);
             h.put_mouse(number(a, "x1"), number(a, "y1"), false);
             return done(h);
         }},
        {"touch", "Touches a place of the canvas with a finger. It can be held there, and then moved to another place.",
         {{"x0", "integer", ""}, {"y0", "integer", ""}, {"x1", "integer", "where it's lifted", false}, {"y1", "integer", "", false}, {"hold", "number", "seconds before it moves", false}},
         [](Host& h, const Json& a) {
             const int x0 = number(a, "x0"), y0 = number(a, "y0"), x1 = a.has("x1") ? number(a, "x1") : x0, y1 = a.has("y1") ? number(a, "y1") : y0;
             auto put = [&](int x, int y, bool down) { h.put_mouse(x, y, down, 0, 0, true); };
             for (int i = 0, n = 1 + int(a["hold"].as_number(0) * 60); i < n; ++i) put(x0, y0, true);
             constexpr int kFrames = 20;
             for (int i = 1; i <= kFrames && (x1 != x0 || y1 != y0); ++i) put(x0 + (x1 - x0) * i / kFrames, y0 + (y1 - y0) * i / kFrames, true);
             return put(x1, y1, false), done(h);
         }},
        {"fingers", "Fingers held on the canvas from now on, for the buttons on the screen of a game. Empty lifts them.",
         {{"places", "string", "x,y of each, with + between them: \"70,120+700,140\""}},
         [](Host& h, const Json& a) {
             std::vector<std::pair<int, int>> at;
             std::stringstream all(a["places"].str_or(""));
             for (std::string one; std::getline(all, one, '+');) {
                 int x = 0, y = 0;
                 if (std::sscanf(one.c_str(), "%d,%d", &x, &y) != 2) return fail("not a place: " + one);
                 at.push_back({x, y});
             }
             return h.put_fingers(at), done(h);
         }},
        {"size", "The size of the window in pixels: the canvas follows it, as in the real window.",
         {{"width", "integer", ""}, {"height", "integer", ""}},
         [](Host& h, const Json& a) {
             h.w = std::clamp(number(a, "width"), 64, 8192), h.h = std::clamp(number(a, "height"), 64, 8192);
             return done(h);
         }},
        {"theme", "dark or light, or the colour of the panels: graphite, blue, purple, green, teal, brown, orange, pink, violet, amethyst, lavender or cherry.", {{"name", "string", "dark, light or a tint"}},
         [](Host& h, const Json& a) {
             const std::string name = a["name"].str_or("dark");
             // "light home": enter the profile first, so the home uses the theme.
             if (h.app.on("boot") && !h.app.settings.inside) h.app.settings.wear(true);
             if (name == "dark" || name == "light") h.app.settings.dark = name == "dark";
             else h.app.settings.tint = tint_of(name).id;
             return h.app.settings.look.version++, h.app.wear_look(), done(h);
         }},
        {"xp", "Gives experience to who plays (less than 0 takes it): the ring of their bubble fills, and their level goes up.", {{"amount", "integer", "how much"}},
         [](Host& h, const Json& a) {
             if (!h.app.profiles.active()) return fail("nobody plays");
             return h.app.profiles.gain(number(a, "amount")), done(h);
         }},
        {"pad", "What the player holds, for the buttons shown: keyboard, xbox, playstation or nintendo.", {{"name", "string", "keyboard, xbox, playstation or nintendo"}},
         [](Host& h, const Json& a) {
             const std::string name = a["name"].str_or("keyboard");
             if (name != "keyboard" && name != "xbox" && name != "playstation" && name != "nintendo") return fail("not a pad: " + name);
             h.app.input.pretend(name != "keyboard", name == "playstation" ? PadKind::PlayStation : name == "nintendo" ? PadKind::Nintendo : PadKind::Xbox);
             return done(h);
         }},
        {"hold", "Buttons of the game held from now on, as on a pad: a b x y up down left right l r l2 r2 l3 r3 start select. Empty lets go.",
         {{"buttons", "string", "apart by spaces or commas: \"a start\""}},
         [](Host& h, const Json& a) {
             const std::string wrong = h.app.input.hold_outside(a["buttons"].str_or(""));
             return wrong.empty() ? done(h) : fail("not a button of a pad: " + wrong);
         }},
        {"plug", "Plugs in a controller that is not there: xbox, playstation or nintendo. It is seen in the order of the players and in the test of the controller.",
         {{"name", "string", "xbox, playstation or nintendo"}},
         [](Host& h, const Json& a) {
             const std::string name = a["name"].str_or("");
             if (name != "xbox" && name != "playstation" && name != "nintendo") return fail("not a pad: " + name);
             h.app.input.plug(name == "playstation" ? PadKind::PlayStation : name == "nintendo" ? PadKind::Nintendo : PadKind::Xbox);
             return h.app.tick(1 / 60.0), done(h);
         }},
        {"buttons", "Buttons held on the controllers plugged in by plug, by where they are on an Xbox pad: a b x y lb rb lt rt back start guide ls rs up down left right, and the right stick: rs-up rs-down. Empty lets go.",
         {{"buttons", "string", "apart by spaces or commas: \"a lt\""}},
         [](Host& h, const Json& a) {
             // In SDL_GamepadButton order.
             static const char* const names[] = {"a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb", "up", "down", "left", "right"};
             std::vector<int> held;
             std::string list = a["buttons"].str_or("") + " ", one;
             for (char c : list)
                 if (c == ' ' || c == ',') {
                     if (one.empty()) continue;
                     const auto at = std::find_if(std::begin(names), std::end(names), [&](const char* n) { return one == n; });
                     if (one == "lt" || one == "rt") held.push_back(one == "lt" ? kLeftTrigger : kRightTrigger);
                     else if (one == "rs-up" || one == "rs-down") held.push_back(one == "rs-up" ? kRightStickUp : kRightStickDown);
                     else if (at == std::end(names)) return fail("not a button of a pad: " + one);
                     else held.push_back(int(at - std::begin(names)));
                     one.clear();
                 } else one += c;
             h.app.input.hold_pretend(held);
             return h.app.tick(1 / 60.0), done(h);
         }},
        {"language", "pt or en.", {{"name", "string", "pt or en"}},
         [](Host& h, const Json& a) {
             h.app.settings.portuguese = a["name"].str_or("en") == "pt";
             return set_portuguese(h.app.settings.portuguese), done(h);
         }},
        {"home", "Skips the boot: the home, a second after it opened.", {},
         [](Host& h, const Json&) { return h.app.show(make_home(h.app)), h.play(1), done(h); }},
        {"rest", "What happens as the system suspends CATui (Android): everything is saved, and where the player is, for CATUI_RESUMES=1 to open there.", {},
         [](Host& h, const Json&) { return h.app.rest(), done(h); }},
        {"profiles", "Skips the boot: the start, where a profile is chosen, a second after it opened.", {},
         [](Host& h, const Json&) { return h.app.show(make_profiles(h.app)), h.play(1), done(h); }},
        {"welcome", "The first steps, as when CATui opens for the first time (the cat runs in and says hello: back skips it), a second after they opened. Nothing is kept until the last step.", {},
         [](Host& h, const Json&) { return h.app.show(make_welcome(h.app, true)), h.play(1), done(h); }},
        {"drop", "Lets go a file on the window, as dragged from another program (a picture for the avatar of a profile).", {{"file", "string", "its path"}},
         [](Host& h, const Json& a) { return h.app.input.dropped = a["file"].str_or(""), h.play(1 / 60.0), done(h); }},
        {"type", "Types text, as on a keyboard, where the screen takes text (the name of a profile).", {{"text", "string", "what is typed"}},
         [](Host& h, const Json& a) { return h.app.input.typed += a["text"].str_or(""), h.app.input.finger = false, h.play(1 / 60.0), done(h); }},
        {"notify", "A notification, as if it came by itself: it pops up in its corner and waits in the page of who plays (press mail).",
         {{"title", "string", "its first line"}, {"text", "string", "the line under it", false},
          {"kind", "string", "message, invite, update, download, alert, achievement or mastery (a game complete)", false}},
         [](Host& h, const Json& a) {
             return h.app.notices.push(h.app, notice_kind(a["kind"].str_or("message")), a["title"].str_or(""), a["text"].str_or("")), h.play(1 / 60.0), done(h);
         }},
        {"party", "Friends made up, to see the party: join, leave, fill, clear, invite (a notification: ok on it, they join), message, say (in the chat), play (one opens a game), busy. Friends made up: people (on or off), host (one calls who plays to their party), change (who leads it, the game), plays:n:game (friend n of them, from 0, opens it), says:n:text and ping:n:ms (member n of the party), ask, whisper, away. And the one of the network: open, enter (with its code), out, who (its code and who is in it), mode:grid or mode:local (how it plays, only who leads it), chat (what was said in it), tell (says the text in it, or to a friend), and by the name `to`: add (a friend), accept, call (to the party); friends (all of them).",
         {{"what", "string", "one of those"}, {"code", "string", "of the party to enter", false}, {"text", "string", "what tell says", false}, {"to", "string", "the name of who tell is for, alone; none: all", false}},
         [](Host& h, const Json& a) {
             const std::string what = a["what"].str_or(""), code = party_code(what.rfind("enter:", 0) == 0 ? what.substr(6) : a["code"].str_or(""));
             if (what.rfind("enter", 0) == 0 && code.empty()) return fail("not a code");
             if (what == "open" || !code.empty()) return h.app.enter_party(code), h.play(1 / 60.0), done(h);
             if (what == "spoil") return h.app.net ? h.app.net->spoil() : void(), h.play(1 / 60.0), done(h);
             if (what == "play") return h.app.leads() ? h.app.play_party() : h.app.join_run(), h.play(1 / 60.0), done(h);
             if (what.rfind("mode:", 0) == 0) {
                 PartySetup set = h.app.party.setup;
                 const std::string mode = what.substr(5);
                 if (mode != "local" && mode != "grid") return fail("not a mode: " + mode);
                 return set.mode = mode == "grid" ? PartySetup::Grid : PartySetup::Coop, h.app.set_party(set), h.play(1 / 60.0), done(h);
             }
             if (what.rfind("game:", 0) == 0) {
                 const Game* g = find_game(h.app.library, what.substr(5));
                 if (!g || !g->system) return fail("no game like " + what.substr(5));
                 PartySetup set = h.app.party.setup;
                 set.game = g->name, set.system = g->system->id, h.app.set_party(set);
                 return h.play(1 / 60.0), done(h);
             }
             if (what.rfind("plays:", 0) == 0 && what.size() > 8) return h.app.pretend.play(h.app, what[6] - '0', what.substr(8)), h.play(1 / 60.0), done(h);
             if (int n = 0, ms = 0; std::sscanf(what.c_str(), "ping:%d:%d", &n, &ms) == 2) {
                 if (n < 0 || n >= int(h.app.party.friends().size())) return fail("not in the party: " + what);
                 return h.app.pretend.set_ping(h.app.party.friends()[size_t(n)].id, ms), h.play(1 / 60.0), done(h);
             }
             if (what.rfind("says:", 0) == 0 && what.size() > 7) {
                 const size_t n = size_t(what[5] - '0');
                 if (n >= h.app.party.friends().size()) return fail("not in the party: " + what);
                 return h.app.heard(Friend(h.app.party.friends()[n]), what.substr(7), false), h.play(1 / 60.0), done(h);
             }
             if (what == "out") return h.app.leave_party(), h.play(1 / 60.0), done(h);
             const std::string to = a["to"].str_or(""), text = a["text"].str_or("");
             auto of = [&](const std::vector<Friend>& all) {
                 const auto it = std::find_if(all.begin(), all.end(), [&](const Friend& f) { return f.name == to; });
                 return it == all.end() ? std::optional<Friend>{} : *it;
             };
             if (what == "add") return h.app.friends.befriend(to), h.play(1 / 60.0), done(h);
             if (what == "friends") {
                 std::string list = "me: " + h.app.friends.name() + "\n";
                 for (const Friend& f : h.app.friends.friends()) list += f.name + (f.here ? " // here" : " // away") + (f.playing.empty() ? "" : " // " + f.playing) + "\n";
                 for (const Friend& f : h.app.friends.asks()) list += f.name + " // asks\n";
                 return Reply{true, list, {}};
             }
             if (what == "accept" || what == "call") {
                 const std::optional<Friend> who = of(what == "call" ? h.app.friends.friends() : h.app.friends.asks());
                 if (!who) return fail("not there: " + to);
                 what == "call" ? h.app.invite(*who) : h.app.friends.accept(who->address);
                 return h.play(1 / 60.0), done(h);
             }
             if (what == "tell") {
                 std::optional<Friend> who = of(h.app.friends.friends());
                 if (!who) who = of(h.app.party.friends());
                 if (!to.empty() && !who) return fail("not there: " + to);
                 return h.app.say(text, who ? &*who : nullptr), h.play(1 / 60.0), done(h);
             }
             if (what == "chat") {
                 std::string text;
                 for (const Said& s : h.app.party.chat()) text += (s.with.empty() ? "" : "[dm] ") + std::string(s.news ? "* " + s.who.name + " " : (s.mine ? "me" : s.who.name) + ": ") + s.text + "\n";
                 return Reply{true, text.empty() ? "nothing said" : text, {}};
             }
             if (what == "who") {
                 std::string text = "party " + (h.app.party_code().empty() ? "-" : h.app.party_code());
                 for (const Friend& f : h.app.party.friends()) text += " // " + f.name + (f.playing.empty() ? "" : " (" + f.playing + ")");
                 if (h.app.in_party()) text += std::string(" // ") + (h.app.party.setup.mode == PartySetup::Coop ? "local" : h.app.party.setup.mode == PartySetup::Grid ? "grid" : "online") + ": " + (h.app.party.setup.game.empty() ? "-" : h.app.party.setup.game) + (h.app.leads() ? " // leads" : "") + h.app.party_grid.about(h.app);
                 if (h.app.net) text += " // plays P" + std::to_string(h.app.net->player() + 1) + (h.app.net->hosts() ? " host" : " guest") + " frame " + std::to_string(h.app.net->frame()) + (std::any_of(h.app.party.friends().begin(), h.app.party.friends().end(), [&](const Friend& f) { return h.app.way_to(f.id).has_value(); }) ? " direct" : " served") + (h.app.net->leads() ? " ahead" : "") + " late " + std::to_string(h.app.net->behind()) + " again " + std::to_string(h.app.net->resyncs()) + " mark " + std::to_string(h.app.net->marked());
                 for (const Friend& f : h.app.party.friends())
                     if (const auto ms = h.app.ping_of(f)) text += " ping P" + std::to_string(f.seat + 1) + ":" + std::to_string(*ms);
                 else if (h.app.party_run()) text += " // runs " + h.app.party_run()->game;
                 return Reply{true, text + "\n", {}};
             }
             return h.app.fake_party(a["what"].str_or("")) ? (h.play(1 / 60.0), done(h)) : fail("not of the party: " + what);
         }},
        {"status", "How who plays wants to be found: free, busy (nothing comes up on the screen) or hidden.", {{"name", "string", "free, busy or hidden"}},
         [](Host& h, const Json& a) {
             const std::string name = a["name"].str_or("");
             if (name != "free" && name != "busy" && name != "hidden") return fail("not a status: " + name);
             return h.app.settings.status = name == "free" ? Status::Free : name == "busy" ? Status::Busy : Status::Hidden, done(h);
         }},
        {"device", "The battery, Wi-Fi and Bluetooth of a device that is not there, beside the clock. A battery of -1 takes them away.",
         {{"battery", "integer", "percent, or -1 without one"}, {"wifi", "integer", "1 to 3, 0 disconnected, -1 none", false}, {"bluetooth", "integer", "0 off, 1 on, 2 connected", false}, {"charging", "boolean", "", false}},
         [](Host& h, const Json& a) {
             const int bluetooth = number(a, "bluetooth");
             if (bluetooth < 0 || bluetooth > 2) return fail("not a state of the bluetooth: " + std::to_string(bluetooth));
             h.app.fake_device = {std::clamp(number(a, "battery"), -1, 100), a["charging"].as_bool(), a.has("wifi") ? std::clamp(number(a, "wifi"), -1, 3) : -1, DeviceStatus::Bluetooth(bluetooth)};
             return h.play(1 / 60.0), done(h);
         }},
        {"games", "The games found: name // system // path, what is missing before the path when it cannot be played yet. Those nothing installed runs are found too, after the library.",
         {{"find", "string", "only those with this in the name", false}},
         [](Host& h, const Json& a) {
             const std::string find = lower(a["find"].str_or(""));
             std::string text;
             for (const std::vector<Game>* list : std::initializer_list<const std::vector<Game>*>{&h.app.library.games(), &h.app.library.waiting()})
                 for (const Game& g : *list)
                     if (lower(g.name).find(find) != std::string::npos)
                         text += g.name + " // " + (g.system ? g.system->name : "?") + (g.missing().empty() ? "" : " // " + g.missing()) + " // " + g.path.string() + "\n";
             return Reply{true, text.empty() ? "no game" : text, {}};
         }},
        {"saves", "The saves found: game // system // name of each save. A game that is not in the library has no path at the end.", {},
         [](Host& h, const Json&) {
             std::string text;
             for (const GameSaves& g : find_saves(ready_saves(h.app.library))) {
                 text += g.name + " // " + (g.system ? g.system->id : "?");
                 for (const Save& s : g.saves) text += " // " + (s.name.empty() ? std::string("save") : s.name) + " " + std::to_string(s.bytes);
                 text += (g.game.empty() ? "" : " // " + g.game.string()) + "\n";
             }
             return Reply{true, text.empty() ? "no saves" : text, {}};
         }},
        {"open", "Plays a game: a path, or a part of its name.", {{"game", "string", "path or name"}},
         [](Host& h, const Json& a) {
             const Game* game = find_game(h.app.library, a["game"].str_or(""));
             if (!game) return fail("no game like " + a["game"].str_or(""));
             h.app.show(make_loading(h.app, *game));
             // The loading screen is gone and the game is visible.
             auto shown = [&] { return h.app.on("play") && !h.app.screen().busy(); };
             for (int i = 0; i < 60 * 90 && !shown(); ++i)
                 if (h.app.tick(1 / 60.0); (!h.app.on("loading") && !h.app.on("play")) || h.app.screen().asks()) break;
             if (h.app.screen().asks()) return done(h);
             if (!shown()) return fail("it did not start: " + game->name);
             return done(h);
         }},
        {"script", "Many commands in a few words, the language of `catui shot`: a button (right ok...), seconds (2.5), a size (1280x720), "
                   "home, dark, light, pt, en, xp:amount, party:join, status:busy, mouse:x,y  click:x,y  rclick:x,y  wheel:x,y,steps  drag:x0,y0:x1,y1  touch:x,y or touch:x,y,seconds held, then :x1,y1 to move it  hold:a,start (buttons of the game)  plug:xbox  buttons:a,lt (on it)  open:name  sleep:seconds (of the clock: a game of its own runs beside)  type:text. A picture at the end.",
         {{"words", "string", "apart by spaces: \"home right ok 2\""}},
         [](Host& h, const Json& a) {
             std::vector<std::string> words;
             std::string list = a["words"].str_or(""), one;
             for (size_t i = 0; i <= list.size(); ++i)
                 if (i == list.size() || list[i] == ' ') {
                     if (!one.empty()) words.push_back(one), one.clear();
                 } else one += list[i];
             Reply r = h.script(words);
             if (r.ok) r.picture = h.look();
             return r;
         }},
    };
    return all;
}

Host::Host() {
    app.show(make_first(app));
    app.tick(0);
}

void Host::play(double seconds) {
    for (int i = 0, n = int(seconds * 60 + 0.5); i < n; ++i) app.tick(1 / 60.0);
}

void Host::put_mouse(int x, int y, bool down, int clicked, int wheel, bool touch) {
    app.draw(w, h);
    const float scale = canvas_layout(w, h, app.lines()).scale;
    mouse_x = x, mouse_y = y;
    if (touch) {
        const Input::Touch what = !down ? Input::Touch::Up : mouse_down ? Input::Touch::Move : Input::Touch::Down;
        app.input.clicked = 0, mouse_down = down;
        return app.input.touch(1, (float(x) + 0.5f) * scale, (float(y) + 0.5f) * scale, what), app.tick(1 / 60.0);
    }
    Mouse& m = app.input.mouse;
    m.x = (float(x) + 0.5f) * scale, m.y = (float(y) + 0.5f) * scale, m.wheel = float(wheel), m.down = down, m.touch = app.input.finger = false, app.input.pointer = true;
    if (down != mouse_down) app.input.taken = false;
    if (down && !mouse_down) m.from_x = m.x, m.from_y = m.y;
    app.input.clicked = uint8_t(clicked | (down && !mouse_down ? 1 : 0)), mouse_down = down;
    app.tick(1 / 60.0);
}

void Host::put_fingers(const std::vector<std::pair<int, int>>& at) {
    app.draw(w, h);
    const float scale = canvas_layout(w, h, app.lines()).scale;
    for (size_t i = 0, n = at.size() + app.input.fingers.size(); i < n; ++i) {
        const auto now = std::find_if(app.input.fingers.begin(), app.input.fingers.end(), [i](const Finger& f) { return f.id == 10 + i; });
        const bool was = now != app.input.fingers.end();
        if (i < at.size()) app.input.touch(10 + i, (float(at[i].first) + 0.5f) * scale, (float(at[i].second) + 0.5f) * scale, was ? Input::Touch::Move : Input::Touch::Down);
        else if (was) app.input.touch(now->id, now->x, now->y, Input::Touch::Up);
    }
    app.tick(1 / 60.0);
}

Image Host::look() {
    app.draw(w, h);
    const Layout layout = canvas_layout(w, h, app.lines());
    Image out = compose(app.canvas, layout, app.screen().game(), app.screen().game_place(), w, h);
    if (mouse_x >= 0 && app.screen().pointer() && app.input.pointer)
        put_cursor(out, app.pointer(), layout.to_window(mouse_x), layout.to_window(mouse_y), layout.whole(), app.theme().text, app.theme().back);
    return out;
}

Reply Host::call(const std::string& name, const Json& args) {
    for (const Command& c : commands())
        if (name == c.name) {
            for (const Param& p : c.params)
                if (p.required && !args.has(p.name)) return fail(name + ": " + p.name + " is missing");
            return c.run(*this, args);
        }
    return fail("no command " + name);
}

Reply Host::word(const std::string& word) {
    Json a = Json::object();
    int n[4];
    char* end;
    if (std::sscanf(word.c_str(), "%dx%d", &n[0], &n[1]) == 2) return a["width"] = n[0], a["height"] = n[1], call("size", a);
    if (std::sscanf(word.c_str(), "drag:%d,%d:%d,%d", &n[0], &n[1], &n[2], &n[3]) == 4)
        return a["x0"] = n[0], a["y0"] = n[1], a["x1"] = n[2], a["y1"] = n[3], call("drag", a);
    if (word.rfind("touch:", 0) == 0) {
        double hold = 0;
        if (std::sscanf(word.c_str(), "touch:%d,%d,%lf", &n[0], &n[1], &hold) < 2) return fail("touch:x,y");
        a["x0"] = n[0], a["y0"] = n[1], a["hold"] = hold;
        if (const size_t to = word.find(':', 6); to != std::string::npos && std::sscanf(word.c_str() + to, ":%d,%d", &n[2], &n[3]) == 2) a["x1"] = n[2], a["y1"] = n[3];
        return call("touch", a);
    }
    if (std::sscanf(word.c_str(), "click:%d,%d", &n[0], &n[1]) == 2) return a["x"] = n[0], a["y"] = n[1], call("click", a);
    if (std::sscanf(word.c_str(), "rclick:%d,%d", &n[0], &n[1]) == 2) return a["x"] = n[0], a["y"] = n[1], call("rclick", a);
    if (std::sscanf(word.c_str(), "wheel:%d,%d,%d", &n[0], &n[1], &n[2]) == 3) return a["x"] = n[0], a["y"] = n[1], a["steps"] = n[2], call("wheel", a);
    if (std::sscanf(word.c_str(), "mouse:%d,%d", &n[0], &n[1]) == 2) return a["x"] = n[0], a["y"] = n[1], call("mouse", a);
    if (word.rfind("open:", 0) == 0) return a["game"] = word.substr(5), call("open", a);
    if (word.rfind("sleep:", 0) == 0) {  // Real time instead of app time, for external programs.
        for (int i = 0, frames = int(std::atof(word.c_str() + 6) * 60); i < frames; ++i) app.tick(1 / 60.0), SDL_Delay(16);
        return done(*this);
    }
    if (word.rfind("fingers:", 0) == 0) return a["places"] = word.substr(8), call("fingers", a);
    if (word.rfind("hold:", 0) == 0) return a["buttons"] = word.substr(5), call("hold", a);
    if (word.rfind("type:", 0) == 0) return a["text"] = word.substr(5), call("type", a);
    if (word.rfind("plug:", 0) == 0) return a["name"] = word.substr(5), call("plug", a);
    if (word.rfind("buttons:", 0) == 0) return a["buttons"] = word.substr(8), call("buttons", a);
    if (word.rfind("notify:", 0) == 0) return a["kind"] = word.substr(7), a["title"] = word.substr(7), a["text"] = "catui", call("notify", a);
    if (word.rfind("xp:", 0) == 0) return a["amount"] = std::atoi(word.c_str() + 3), call("xp", a);
    if (word.rfind("party:", 0) == 0) return a["what"] = word.substr(6), call("party", a);
    if (word.rfind("status:", 0) == 0) return a["name"] = word.substr(7), call("status", a);
    if (word.rfind("device:", 0) == 0) {
        n[1] = -1, n[2] = n[3] = 0;
        if (std::sscanf(word.c_str(), "device:%d,%d,%d,%d", &n[0], &n[1], &n[2], &n[3]) < 1) return fail("device:battery,wifi,bluetooth,charging");
        return a["battery"] = n[0], a["wifi"] = n[1], a["bluetooth"] = n[2], a["charging"] = n[3] != 0, call("device", a);
    }
    if (word.rfind("drop:", 0) == 0) return a["file"] = word.substr(5), call("drop", a);
    if (word == "home") return call("home", a);
    if (word == "profiles" || word == "welcome" || word == "rest") return call(word, a);
    if (word == "dark" || word == "light" || tint_of(word).id == word) return a["name"] = word, call("theme", a);
    if (word == "pt" || word == "en") return a["name"] = word, call("language", a);
    if (word == "keyboard" || word == "xbox" || word == "playstation" || word == "nintendo") return a["name"] = word, call("pad", a);
    if (act_from_name(word) != Act::None) return a["buttons"] = word, call("press", a);
    double seconds = std::strtod(word.c_str(), &end);
    if (end != word.c_str() && *end == 0) return a["seconds"] = seconds, call("wait", a);
    return fail("not a word of the script: " + word);
}

Reply Host::script(const std::vector<std::string>& words) {
    Reply r = {true, state(*this), {}};
    for (const std::string& w : words)
        if (r = word(w); !r.ok) return r;
    return r;
}

}  // namespace catui
