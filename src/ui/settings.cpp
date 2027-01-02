// Settings screen, with the layout of the Godot version. To add a setting, add an Option in
// parts(). Features that are not implemented yet are marked with `soon`.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <utility>

#include "core/haptics.hpp"
#include "core/launcher.hpp"
#include "library/art.hpp"
#include "library/media.hpp"
#include "ui/library_page.hpp"
#include "ui/entrance.hpp"
#include "ui/files.hpp"
#include "ui/look_picker.hpp"
#include "ui/pad_preview.hpp"
#include "ui/player_order.hpp"
#include "ui/button_map.hpp"
#include "ui/proton_shelf.hpp"
#include "ui/wallpaper.hpp"
#include "ui/widgets.hpp"
#include "ui/account_page.hpp"

namespace catui {
namespace {

using Mask = const char* const*;
const char* const kInterface[] = {"#########", "#.......#", "#########", "#..#....#", "#..#....#", "#..#....#", "#########"};
const auto& kMonitor = mask::monitor;
const auto& kPad = mask::pad;
const auto& kSpeaker = mask::speaker;
const auto& kChip = mask::chip;
const auto& kSave = mask::save;
const auto& kSliders = mask::sliders;
const auto& kInfo = mask::info;
const auto& kFolder = mask::folder;
const auto& kImport = mask::import;
const char* const kGauge[] = {"..#####..", ".#.....#.", "#.....#.#", "#....#..#", "#...#...#", ".........", "........."};
const auto& kStore = mask::store;
const char* const kAccess[] = {"...#.....", "#######..", "...#.....", "...#.....", "..#.#....", ".#...#...", "........."};
const auto& kPlug = mask::plug;
const char* const kDoor[] = {"####...", "#......", "#..#...", "#.#####", "#..#...", "#......", "####..."};
const auto& kPalette = mask::palette;
const auto& kLayers = mask::layers;
const auto& kPicture = mask::picture;
const char* const kKey[] = {".###.....", "#...#....", "#...#####", "#...#..##", ".###...#.", ".........", "........."};
const char* const kKeys[] = {"#########", "#.#.#.#.#", "#########", "#.#.#.#.#", "#########", "#.#####.#", "#########"};
const char* const kLeaf[] = {"......###", "....#####", "...######", "..######.", "..####...", ".#.......", "#........"};
const auto& kBell = mask::bell;
const char* const kVibration[] = {"..#####..", "#.#...#.#", "#.#...#.#", "#.#...#.#", "#.#...#.#", "#.#.#.#.#", "..#####.."};
const char* const kTouch[] = {"...##....", "...##....", "...####..", ".#.#####.", "########.", ".#######.", "..#####.."};
const char* const kScale[] = {"####.....", "#........", "#..####..", "#..#..#..", "...#..#.#", "...####.#", ".....####"};
const char* const kDock[] = {".........", ".........", "...###...", "...###...", "#########", "#.##.##.#", "#########"};
const char* const kBubble[] = {".#######.", "#.......#", "#.#.#.#.#", "#.......#", ".###.###.", "...#.....", "........."};
const char* const kFace[] = {"....#....", "...###...", ".#..#..#.", "###...###", ".#..#..#.", "...###...", "....#...."};
const auto& kPlay = mask::play;
const char* const kGlobe[] = {"..#####..", ".#..#..#.", "#########", "#...#...#", "#########", ".#..#..#.", "..#####.."};

// Refresh icon at 0 and 45 degrees. The other angles are 90 degree rotations of these, so the
// pixels stay sharp.
const char* const kAgain[2][7] = {{"..###.#", ".#...##", "#...###", "#......", "#.....#", ".#...#.", "..###.."},
                                  {"..###..", ".#...#.", "#.....#", "#...###", "#....#.", ".#.....", "..###.."}};
const char* const kDown[] = {"..###..", "..###..", "..###..", "#######", ".#####.", "..###..", "...#..."};
constexpr float kAgainPace = 12;  // Steps of 45 degrees per second.

struct Option {
    // Session: active profile, with a button to leave it. Card: header of a page. Field: text
    // input, read with `text` and saved with `answer`. Pad: controller preview and test
    // (PadPreview).
    enum Kind { Toggle, Choice, Slider, Action, Info, Submenu, Header, Session, Card, Field, Pad } kind;
    std::string pt, en, about_pt = "", about_en = "";
    std::function<float(App&)> value = nullptr;  // Toggle: 0 or 1. Slider: 0 to 1.
    std::function<void(App&, int)> change = nullptr;  // -1 and 1 for left and right, 0 for Ok.
    std::function<std::string(App&)> text = nullptr;
    std::function<std::vector<Option>(App&)> page = nullptr;
    Mask icon = nullptr;
    bool soon = false;  // Not implemented yet.
    bool absent = false;  // Not supported by this device, so it's not listed.
    bool idle = false;  // Can be changed, but has no effect until something else is turned on.
    bool visuals = false;
    OwnPage* own = nullptr;  // Submenu: page with its own layout instead of a list.
    bool half = false;  // Takes half of the row.
    Color ink = 0;
    std::string art;  // Emulator icon to use instead of `icon`: assets/cores/<art>.png.
    std::vector<std::string> chips;
    // Receives the chosen file for an Action that opens a file picker, or the text of a Field.
    std::function<void(App&, const std::string&)> answer = nullptr;
    bool danger = false;  // Requires a second press to confirm.
    bool red = false;     // Looks like one of those, for a row that asks by itself.
    bool asks = false;  // Shows a confirmation popup (draw_asking).
    bool leaves = false;  // The current page no longer exists afterwards, so go back.
    bool showcase = false;  // Card: show box art in the background (iidb_page).
    // Card: download progress from 0 to 1, shown instead of the chips. Negative if there is none.
    float progress = -1;
    std::string doing;
    // Submenu: preview drawn next to its list, if there is enough room.
    std::function<void(App&, Canvas&, const Rect&)> beside = nullptr;
    // Submenu: small preview of the current value, instead of text.
    std::function<void(App&, Canvas&, const Rect&)> seen = nullptr;
    std::string shelf;  // Source of the box art of a showcase, "iidb", "launchbox" or "steam".
    std::string glyph;  // Button image to use instead of `icon`, like "xbox:a" (Prompts).
    // Handles a file dropped on this option, or on its page for a Submenu. Returns false if it
    // doesn't support the file.
    std::function<bool(App&, const std::string&)> takes = nullptr;
    // Row shortcuts: X (Act::Notices) plays the sound, Y (Act::Edit) restores the default.
    std::function<void(App&)> listen = nullptr, undo = nullptr;
    bool roomy = false;  // Choice: use a wide control, for long values.
    // Field: what to show while it's empty, and whether its text is hidden (a password) or fully shown. By
    // default only its first letters are, like those of a key.
    const char *hint_pt = nullptr, *hint_en = nullptr;
    enum class Shown : uint8_t { Start, Whole, Never } shown = Shown::Start;
    // Action: shows a refresh button that spins while this returns true, or at least once.
    std::function<bool(App&)> again = nullptr;
    // Action: shown instead of the arrow, which looks like it opens another page.
    struct Button {
        Mask icon = nullptr;  // 7 x 7
        const char *pt = "", *en = "";
    } button = {};
    bool chosen() const { return kind != Header && kind != Card && kind != Pad; }
};
Option header(const char* pt, const char* en) { return {Option::Header, pt, en}; }
Option soon(Option o) { return o.soon = true, o; }
Option only_if(bool supported, Option o) { return o.absent = !supported, o; }
// Volume slider in steps of 10%.
Option level(const char* pt, const char* en, const char* about_pt, const char* about_en, float Settings::*field) {
    return {Option::Slider, pt, en, about_pt, about_en, [field](App& app) { return app.settings.*field; },
            [field](App& app, int way) {
                app.settings.*field = std::clamp(std::round(app.settings.*field * 10 + float(way ? way : 1)) / 10, 0.f, 1.f);
                app.mixer.set_volume(app.settings.volume);
                app.mixer.set_levels(app.settings.music_volume, app.settings.interface_volume, app.settings.games_volume);
                app.settings.save();
            },
            [field](App& app) { return std::to_string(int(std::lround(app.settings.*field * 100))); }};
}
Option visuals(Option o) { return o.visuals = true, o; }
Option beside(Option o, std::function<void(App&, Canvas&, const Rect&)> draw) { return o.beside = std::move(draw), o; }
Option asks(Option o) { return o.asks = true, o; }
Option red(Option o) { return o.red = true, o; }
Option seen(Option o, std::function<void(App&, Canvas&, const Rect&)> draw) { return o.seen = std::move(draw), o; }
Option takes(Option o, std::function<bool(App&, const std::string&)> file) { return o.takes = std::move(file), o; }
Option own(Option o, OwnPage& page) { return o.own = &page, o; }
// Static, so these pages keep their state while the app is running.
[[maybe_unused]] OwnPage& proton_shelf() {
    static ProtonShelf page;
    return page;
}
OwnPage& library_page() {
    static LibraryPage page;
    return page;
}
OwnPage& wallpaper_page() {
    static WallpaperPage page;
    return page;
}
OwnPage& account_page(AccountPage::Of of) {
    static AccountPage guest{AccountPage::Of::Guest}, password{AccountPage::Of::Password}, discord{AccountPage::Of::Discord}, gone{AccountPage::Of::Delete};
    return of == AccountPage::Of::Guest ? guest : of == AccountPage::Of::Password ? password : of == AccountPage::Of::Discord ? discord : gone;
}
OwnPage& player_order_page() {
    static PlayerOrder page;
    return page;
}
Option half(Option o) { return o.half = true, o; }
Option branded(Option o, const char* art) { return o.art = art, o; }

struct Part {
    const char *pt, *en, *about_pt, *about_en;
    Mask icon;
    Color color;
    std::vector<Option> options;
    bool about = false;  // The about page.
    // Generated every time, for options that can change. Replaces `options`.
    std::function<std::vector<Option>(App&)> page = nullptr;
};
std::vector<Option> options_of(App& app, const Part& part) {
    std::vector<Option> out = part.page ? part.page(app) : part.options;
    std::erase_if(out, [](const Option& o) { return o.absent; });
    return out;
}

void save(App& app) { app.settings.save(); }

std::vector<Option> focus_bubble(App&) {
    static const char* const kStay[6][2] = {{"padrão", "default"}, {"1 s", "1 s"}, {"2 s", "2 s"}, {"3 s", "3 s"}, {"5 s", "5 s"}, {"sempre", "always"}};
    static const char* const kWait[3][2] = {{"rápido", "quick"}, {"normal", "normal"}, {"devagar", "slow"}};
    return {{Option::Toggle, "mostrar", "show it", "o nome do jogo ou do que está em foco", "the name of the game or of what is in focus",
             [](App& app) { return app.settings.bubble_on ? 1.f : 0.f; }, [](App& app, int) { app.settings.bubble_on = !app.settings.bubble_on, save(app); }},
            {Option::Slider, "opacidade", "opacity", "o quanto ela aparece", "how much of it is seen", [](App& app) { return (app.settings.bubble_opacity - 0.1f) / 0.9f; },
             [](App& app, int way) {
                 app.settings.bubble_opacity = std::clamp(std::round((app.settings.bubble_opacity + 0.1f * float(way ? way : 1)) * 10) / 10, 0.1f, 1.f), save(app);
             },
             [](App& app) { return std::to_string(int(std::lround(app.settings.bubble_opacity * 100))); }},
            {Option::Choice, "tempo na tela", "time shown", "quanto tempo ela fica", "how long it stays", nullptr,
             [](App& app, int way) { app.settings.bubble_stay = (app.settings.bubble_stay + (way < 0 ? 5 : 1)) % 6, save(app); },
             [](App& app) { return std::string(tr(kStay[app.settings.bubble_stay][0], kStay[app.settings.bubble_stay][1])); }},
            {Option::Choice, "atraso", "delay", "quanto ela espera o foco parar", "how long it waits for the focus to rest", nullptr,
             [](App& app, int way) { app.settings.bubble_wait = (app.settings.bubble_wait + (way < 0 ? 2 : 1)) % 3, save(app); },
             [](App& app) { return std::string(tr(kWait[app.settings.bubble_wait][0], kWait[app.settings.bubble_wait][1])); }}};
}

std::vector<Option> player_bubble(App&) {
    static const char* const kInGame[int(InGame::Count)][2] = {{"novidades", "news"}, {"sempre", "always"}, {"nunca", "never"}};
    return {{Option::Choice, "status", "status", "ocupado, nada aparece na tela", "busy, nothing comes up", nullptr,
             [](App& app, int way) { app.settings.status = Status((int(app.settings.status) + (way < 0 ? int(Status::Count) - 1 : 1)) % int(Status::Count)), save(app); },
             [](App& app) { return std::string(status_name(app.settings.status)); }},
            {Option::Choice, "nos jogos", "in games", "o que você vê dela enquanto joga", "what you see of it as you play", nullptr,
             [](App& app, int way) { app.settings.in_game = InGame((int(app.settings.in_game) + (way < 0 ? int(InGame::Count) - 1 : 1)) % int(InGame::Count)), save(app); },
             [](App& app) { return std::string(tr(kInGame[int(app.settings.in_game)][0], kInGame[int(app.settings.in_game)][1])); }}};
}

std::vector<Option> performance_stats(App& app) {
    std::vector<Option> page{
        {Option::Toggle, "mostrar", "show them", "por cima de qualquer jogo, enquanto ele roda", "over any game, while it runs",
         [](App& app) { return app.settings.stats.on ? 1.f : 0.f; }, [](App& app, int) { app.settings.stats.on = !app.settings.stats.on, save(app); }},
        {Option::Choice, "posição", "position", "o lugar da tela", "the place of the screen", nullptr,
         [](App& app, int way) { app.settings.stats.place = (app.settings.stats.place + (way < 0 ? Stats::kPlaces - 1 : 1)) % Stats::kPlaces, save(app); },
         [](App& app) { return stats_place_name(app.settings.stats.place); }},
        {Option::Choice, "formato", "shape", "um painel, ou uma barra fina", "a panel, or a thin bar", nullptr,
         [](App& app, int) { app.settings.stats.bar = !app.settings.stats.bar, save(app); },
         [](App& app) { return std::string(app.settings.stats.bar ? tr("barra", "bar") : tr("painel", "panel")); }},
        {Option::Choice, "detalhe", "detail", "um conjunto pronto; embaixo, um a um", "a ready set; below, one by one", nullptr,
         [](App& app, int way) {
             Stats& s = app.settings.stats;
             const int now = s.level(), n = Stats::kLevels;
             s.shown = Stats::level(now == n ? (way < 0 ? n - 1 : 0) : (now + (way < 0 ? n - 1 : 1)) % n), save(app);
         },
         [](App& app) { return stats_level_name(app.settings.stats.level()); }},
        {Option::Slider, "fundo", "background", "em 0, só as letras e uma sombra", "at 0, the letters and a shade alone", [](App& app) { return app.settings.stats.back; },
         [](App& app, int way) { app.settings.stats.back = std::clamp(std::round(app.settings.stats.back * 10 + float(way ? way : 1)) / 10, 0.f, 1.f), save(app); },
         [](App& app) { return std::to_string(int(std::lround(app.settings.stats.back * 100))); }}};
    const Reading now = app.reading();
    int part = -1;
    for (size_t i = 0; i < size_t(Stat::Count); ++i) {
        const StatName& n = name_of(Stat(i));
        if (n.part != part) part = n.part, page.push_back(header(stat_parts()[size_t(part)].pt, stat_parts()[size_t(part)].en));
        const bool told = answers(now, Stat(i));
        page.push_back({Option::Toggle, n.pt, n.en, told ? n.about_pt : "este computador não informa", told ? n.about_en : "this computer does not say",
                        [i](App& app) { return app.settings.stats.shown[i] ? 1.f : 0.f; }, [i](App& app, int) { app.settings.stats.shown.flip(i), save(app); }});
    }
    return page;
}
// Preview of the performance stats: their position on the screen, and the panel itself with
// simulated frame times.
void draw_stats_preview(App& app, Canvas& c, const Rect& r) {
    static StatsPanel panel;
    static uint64_t made = 0;
    const uint64_t due = uint64_t(app.time * 60);
    for (made = std::max(made, due > 240 ? due - 240 : 0); made < due; ++made)
        panel.frames.add((made % 97 == 0 ? 0.031f : 0.0166f) + 0.0012f * float(std::sin(double(made) * 1.7) * std::sin(double(made) * 0.23)));
    const Theme& t = app.theme();
    const Stats& s = app.settings.stats;
    const Rect screen{r.cx() - 48, r.y, 96, 54}, was = c.clip();
    const int top = screen.bottom() + 8, room = r.bottom() - top;
    static int tall = 0;  // Scroll slowly if it doesn't fit.
    const float turn = float(std::fmod(app.time / 8, 1.0)), way = turn < 0.5f ? turn * 2 : 2 - turn * 2;
    const int down = int(std::lround(float(std::max(0, tall - room)) * ease_out(std::clamp(way * 2 - 0.5f, 0.f, 1.f))));
    c.set_clip(intersect(was, {r.x - 6, top - 6, r.w + 12, room + 12}));
    const Rect size = panel.draw_at(app, c, app.reading(), {1920, 1080, 1.5f, app.time}, r.x, top - down, r.w);
    tall = size.h, c.set_clip(was);
    draw_panel(app, c, screen);
    c.fill_round(screen.grown(-4), mix(t.panel, app.look.accent, 0.16f), std::max(0, app.look.panel() - 4));
    if (!s.on || !size.w) return;
    const Rect in = screen.grown(-7);
    const int w = s.bar ? in.w * 4 / 5 : std::max(12, in.w * size.w / 640), h = s.bar ? 5 : std::clamp(in.h * size.h / 360, 6, in.h);
    const StatsPlace& place = stats_place(s.place);
    auto at = [](int side, int from, int room, int length) { return from + (room - length) * (side + 1) / 2; };
    c.fill_round({at(place.x, in.x, in.w, w), at(place.y, in.y, in.h, h), w, h}, app.look.accent, 2);
}

std::string& worn_pack(App& app, Mod kind) { return kind == Mod::Buttons ? app.settings.prompts : app.settings.sounds; }
const ModPack* pack_worn(App& app, Mod kind) {  // nullptr for the default sounds.
    for (const ModPack& p : app.mods.packs(kind))
        if (p.id == worn_pack(app, kind)) return &p;
    return nullptr;
}
std::string pack_name(App& app, Mod kind) {
    const ModPack* p = pack_worn(app, kind);
    return p ? p->name : tr("do catui", "of catui");
}
void wear_pack(App& app, Mod kind, const std::string& id) { worn_pack(app, kind) = id, save(app), app.wear_mods(); }

std::vector<Option> pack_options(App& app, Mod kind) {
    const bool buttons = kind == Mod::Buttons;
    const ModPack* worn = pack_worn(app, kind);
    const std::string pieces = worn ? std::to_string(worn->pieces) : "", by = worn && !worn->by.empty() ? worn->by + " // " : "";
    Option pack{Option::Choice, "pacote", "pack", worn ? by + pieces + (buttons ? " figuras" : " sons") : "os que vêm com ele",
                worn ? by + pieces + (buttons ? " pictures" : " sounds") : "those that come with it", nullptr,
                [kind](App& app, int way) {
                    const std::vector<ModPack>& all = app.mods.packs(kind);
                    std::vector<std::string> ids;
                    if (kind == Mod::Sounds) ids.push_back("");
                    for (const ModPack& p : all) ids.push_back(p.id);
                    const size_t n = ids.size(), at = size_t(std::find(ids.begin(), ids.end(), worn_pack(app, kind)) - ids.begin()) % std::max<size_t>(1, n);
                    if (n < 2) return app.alert(tr("nenhum outro ainda: traga um zip ou uma pasta", "no other yet: bring a zip or a folder"));
                    wear_pack(app, kind, ids[(at + (way < 0 ? n - 1 : 1)) % n]);
                },
                [kind](App& app) { return pack_name(app, kind); }, nullptr, kLayers};
    pack.roomy = true;
    auto on_its_way = [kind](App& app) { return std::string(app.mods.busy(kind) ? tr("trazendo...", "coming...") : ""); };
    Option zip{Option::Action, "trazer um zip", "bring a zip", "um pacote da internet, como veio; ou solte aqui", "a pack of the internet, as it came; or drop it here", nullptr,
               [](App&, int way) {
                   if (!way) choose_file(tr("Pacotes", "Packs"), "zip", home_dir());
               },
               on_its_way, nullptr, kImport};
    Option folder{Option::Action, "trazer uma pasta", "bring a folder", "o mesmo, já aberto", "the same, already open", nullptr,
                  [](App&, int way) {
                      if (!way) choose_folder(home_dir());
                  },
                  nullptr, nullptr, kFolder};
    zip.answer = folder.answer = [kind](App& app, const std::string& chosen) { app.mods.bring(kind, chosen); };
    return {pack, zip, folder};
}

// Only for packs added by the user. Individual replacements are kept.
void add_delete(App& app, Mod kind, std::vector<Option>& page) {
    const ModPack* worn = pack_worn(app, kind);
    if (!worn || worn->ours) return;
    page.push_back(header("este pacote", "this pack"));
    Option erase{Option::Action, "apagar " + worn->name, "delete " + worn->name, "os arquivos dele saem do catui", "its files leave catui", nullptr,
                 [kind](App& app, int way) {
                     if (way) return;
                     const std::string id = worn_pack(app, kind);
                     wear_pack(app, kind, kind == Mod::Buttons ? kDefaultPrompts : "");
                     app.mods.remove(kind, id);
                 },
                 nullptr, nullptr, mask::trash};
    erase.danger = true;
    page.push_back(erase);
}

void change_piece(App& app, Mod kind, const std::string& piece, const std::string& file) {
    const bool good = kind == Mod::Buttons ? is_picture(file) && !load_image(file).empty() : Mixer::can_play(file);
    if (!good) return app.mixer.sfx("back"), app.alert(kind == Mod::Buttons ? tr("isso não é uma imagem que dá pra ler", "this is not a picture that can be read")
                                                                        : tr("isso não é um som que dá pra ler", "this is not a sound that can be read"));
    if (!app.mods.keep_own(kind, piece, file)) return app.mixer.sfx("back"), app.alert(tr("não deu para copiar", "could not copy"));
    app.wear_mods(), app.mixer.sfx("ok");
    app.alert(tr("trocado", "changed"));
}
Option piece_option(App& app, Mod kind, const std::string& piece, Option o, bool heard) {
    o.kind = Option::Action;
    o.change = [kind](App&, int way) {
        if (way) return;
        if (kind == Mod::Buttons) choose_file(tr("Imagens", "Pictures"), kModPictures, home_dir());
        else choose_file(tr("Sons", "Sounds"), kModSounds, home_dir());
    };
    o.text = [kind, piece](App& app) { return std::string(app.mods.has_own(kind, piece) ? tr("meu", "mine") : ""); };
    o.answer = [kind, piece](App& app, const std::string& file) { change_piece(app, kind, piece, file); };
    o.takes = [kind, piece](App& app, const std::string& file) {
        std::error_code ec;
        if (fs::path(file).extension() == ".zip" || fs::is_directory(file, ec)) return false;
        return change_piece(app, kind, piece, file), true;
    };
    if (heard) o.listen = [piece](App& app) { app.mixer.sfx(piece); };
    if (app.mods.has_own(kind, piece)) o.undo = [kind, piece](App& app) { app.mods.drop_own(kind, piece), app.wear_mods(), app.mixer.sfx("back"); };
    return o;
}

struct Device {
    const char *id, *pt, *en;
    Mask icon;
};
constexpr int kDevices = 4;
const Device kDeviceNames[kDevices] = {{"key", "teclado", "keyboard", kKeys}, {"xbox", "xbox", "xbox", mask::pad}, {"playstation", "playstation", "playstation", mask::pad},
                                       {"nintendo", "nintendo", "nintendo", mask::pad}};

std::vector<Option> button_mods(App& app) {
    std::vector<Option> page = pack_options(app, Mod::Buttons);
    page.push_back(header("um por um", "one by one"));
    for (const Device& d : kDeviceNames) {
        const std::string id = d.id;
        page.push_back({Option::Submenu, d.pt, d.en, "", "", nullptr, nullptr,
                        [id](App& app) {
                            const auto& all = Prompts::names(id);
                            const auto mine = std::count_if(all.begin(), all.end(), [&](const std::string& n) { return app.mods.has_own(Mod::Buttons, n); });
                            return mine ? std::to_string(mine) + tr(" meus", " mine") : std::string();
                        },
                        [id](App& app) {
                            std::vector<Option> list;
                            for (const std::string& n : Prompts::names(id)) {
                                std::string label = Prompts::label(n);
                                std::replace(label.begin(), label.end(), '_', ' ');
                                Option o{Option::Action, label, label, piece_file(n) + ".png", piece_file(n) + ".png"};
                                o.glyph = n;
                                list.push_back(piece_option(app, Mod::Buttons, n, o, false));
                            }
                            return list;
                        },
                        d.icon});
    }
    add_delete(app, Mod::Buttons, page);
    return page;
}
void draw_buttons_preview(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    int y = r.y;
    for (const Device& d : kDeviceNames) {
        c.text(r.x, y, tr(d.pt, d.en), t.dim, Font::Thin);
        y += 10;
        int x = r.x, high = 13, rows = 1;
        const std::vector<std::string>& names = Prompts::names(d.id);
        for (const std::string& n : names)
            if (const Glyph* g = app.prompts.glyph(n)) high = std::max(high, g->h());
        for (const std::string& n : names) {
            const Glyph* g = app.prompts.glyph(n);
            // One d-pad image is enough.
            if (!g || (n.find(":dpad_") != std::string::npos && n.find("vertical") == std::string::npos)) continue;
            if (x > r.x && x + g->w() > r.right()) {
                if (++rows > 2) break;
                x = r.x, y += high + 2;
            }
            draw_prompt(app, c, n, x, y + (high - 13) / 2), x += g->w() + 2;
        }
        y += high + 7;
        if (y + 10 + high > r.bottom() + 4) break;
    }
}

std::vector<Option> sound_mods(App& app) {
    static const char* const kGroups[SoundName::kGroups][2] = {{"botões", "buttons"}, {"novidades", "news"}, {"momentos", "moments"}, {"música", "music"}};
    static const Mask kGroupIcons[SoundName::kGroups] = {kPad, kBell, kPlay, kSpeaker};
    std::vector<Option> page = pack_options(app, Mod::Sounds);
    int group = -1;
    for (const SoundName& n : sound_names()) {
        if (n.group != group) group = n.group, page.push_back(header(kGroups[group][0], kGroups[group][1]));
        const std::string file = std::string(n.id) + ".wav // ";
        page.push_back(piece_option(app, Mod::Sounds, n.id, {Option::Action, n.pt, n.en, file + n.about_pt, file + n.about_en, nullptr, nullptr, nullptr, nullptr, kGroupIcons[group]},
                                    // Music can't be previewed, since the menu music is already
                                    // playing.
                                    n.group != SoundName::Music));
    }
    add_delete(app, Mod::Sounds, page);
    return page;
}

std::vector<Option> customs(App&) {
    return {visuals({Option::Submenu, "visuals", "visuals", "modo, cores e cantos deste perfil", "mode, colours and corners of this profile", nullptr, nullptr,
                     [](App& app) {
                         const Tint& t = tint_of(app.settings.tint);
                         return std::string(app.settings.dark ? tr("escuro", "dark") : tr("claro", "light")) + " / " + tr(t.pt, t.en);
                     },
                     nullptr, kPalette}),
            own({Option::Submenu, "library", "library", "como os jogos aparecem na biblioteca", "how the library shows the games", nullptr, nullptr,
                 [](App& app) { return std::string(library_mode_name(app.settings.library)); }, nullptr, mask::icons},
                library_page()),
            own(seen({Option::Submenu, "papel de parede", "wallpaper", "uma imagem, um gif ou um vídeo atrás das telas", "a picture, a gif or a video behind the screens", nullptr, nullptr,
                      nullptr, nullptr, kPicture},
                     [](App& app, Canvas& c, const Rect& r) {
                         if (!draw_wallpaper(app, c, r, 4, app.theme())) draw_small_wall(app, c, r, app.theme());
                     }),
                wallpaper_page()),
            header("mods", "mods"),
            takes(beside({Option::Submenu, "ícones", "icons", "as figuras dos botões e das teclas", "the pictures of the buttons and the keys", nullptr, nullptr,
                          [](App& app) { return pack_name(app, Mod::Buttons); }, button_mods, kPad},
                         draw_buttons_preview),
                  [](App& app, const std::string& file) { return app.mods.bring(Mod::Buttons, file), true; }),
            takes({Option::Submenu, "sons", "sounds", "os sons e a música do catui", "the sounds and the music of catui", nullptr, nullptr,
                   [](App& app) { return pack_name(app, Mod::Sounds); }, sound_mods, kSpeaker},
                  [](App& app, const std::string& file) { return app.mods.bring(Mod::Sounds, file), true; })};
}

std::vector<Option> accessibility(App&) {
    static const char* const kInk[3][2] = {{"do tema", "of the theme"}, {"branco", "white"}, {"preto", "black"}};
    static const char* const kSight[4][2] = {{"desligado", "off"}, {"protanopia", "protanopia"}, {"deuteranopia", "deuteranopia"}, {"tritanopia", "tritanopia"}};
    return {{Option::Toggle, "texto adaptável", "adaptive text", "sobre o fundo, o texto fica branco ou preto, o que der para ler",
             "over the background, text turns white or black, whichever reads", [](App& app) { return app.settings.adaptive_text ? 1.f : 0.f; },
             [](App& app, int) { app.settings.adaptive_text = !app.settings.adaptive_text, save(app); }},
            {Option::Choice, "cor do texto e ícones", "text and icon colour", "o tema, ou sempre branco ou preto", "the theme's, or always white or black", nullptr,
             [](App& app, int way) { app.settings.text_color = (app.settings.text_color + (way < 0 ? 2 : 1)) % 3, save(app); },
             [](App& app) { return std::string(tr(kInk[app.settings.text_color][0], kInk[app.settings.text_color][1])); }},
            {Option::Toggle, "reduzir animações", "reduce motion", "nada se move; o vidro e as luzes ficam", "nothing moves; the glass and lights stay",
             [](App& app) { return app.settings.reduce_motion ? 1.f : 0.f; },
             [](App& app, int) { app.settings.reduce_motion = !app.settings.reduce_motion, app.wear_look(), save(app); }},
            {Option::Choice, "daltonismo", "color blindness", "um filtro sobre tudo, os jogos também", "a filter over everything, the games too", nullptr,
             [](App& app, int way) { app.settings.colorblind = (app.settings.colorblind + (way < 0 ? 3 : 1)) % 4, save(app); },
             [](App& app) { return std::string(tr(kSight[app.settings.colorblind][0], kSight[app.settings.colorblind][1])); }},
            {Option::Toggle, "foco mais visível", "stronger focus", "uma borda sólida em volta do que está em foco", "a solid line around what is in focus",
             [](App& app) { return app.settings.strong_focus ? 1.f : 0.f; },
             [](App& app, int) { app.settings.strong_focus = !app.settings.strong_focus, save(app); }}};
}

// Imports a file that was chosen or dropped. Cores are copied to the cores folder and games to the
// first games folder. PC games stay where they are, since they need the rest of their files.
void import(App& app, const fs::path& file) {
    Settings& set = app.settings;
    if (is_pc_program(file)) {
        std::error_code ec;
        const fs::path exe = fs::absolute(file, ec);
        if (std::find(set.pc_games.begin(), set.pc_games.end(), exe) == set.pc_games.end()) set.pc_games.push_back(exe);
        save(app), app.rescan(), app.mixer.sfx("ok");
        const auto it = std::find_if(app.library.games().begin(), app.library.games().end(), [&](const Game& g) { return g.path == exe; });
        return app.alert(tr("jogo de PC adicionado: ", "PC game added: ") + (it != app.library.games().end() ? it->name : exe.filename().string()));
    }
    const fs::path cores = data_dir() / "cores", games = set.game_folders.empty() ? data_dir() / "roms" : set.game_folders.front();
    const Imported got = import_file(file, cores, games);
    if (got.kind == Imported::Unknown) return app.mixer.sfx("back"), app.alert(tr("o catui não conhece este arquivo", "catui does not know this file"));
    if (got.kind == Imported::Failed) return app.mixer.sfx("back"), app.alert(tr("não deu para copiar ", "could not copy ") + got.name);
    if (got.kind == Imported::Core) {  // A core that was already installed keeps its games folder.
        const auto it = std::find_if(set.cores.begin(), set.cores.end(), [&](const Core& c) { return c.id == got.name; });
        if (it != set.cores.end()) it->path = got.path;
        else set.cores.push_back({got.name, got.path, "", {}});
    } else if (std::find(set.game_folders.begin(), set.game_folders.end(), games) == set.game_folders.end()) {
        set.game_folders.insert(set.game_folders.begin(), games);
    }
    save(app), app.rescan(), app.mixer.sfx("ok");
    app.alert((got.kind == Imported::Core ? tr("core importado: ", "core imported: ") : tr("jogo importado: ", "game imported: ")) + got.name);
}

std::string core_name(std::string id) { return std::replace(id.begin(), id.end(), '_', ' '), id; }

Core* installed(App& app, const std::string& id) {
    const auto it = std::find_if(app.settings.cores.begin(), app.settings.cores.end(), [&](const Core& c) { return c.id == id; });
    return it == app.settings.cores.end() ? nullptr : &*it;
}

void set_core_games(App& app, const std::string& id, const fs::path& games) {
    if (Core* core = installed(app, id)) {
        core->games = games, save(app), app.rescan();
        app.alert(games.empty() ? tr("usa a pasta universal", "uses the universal folder") : tr("pasta própria: ", "own folder: ") + games.filename().string());
    }
}

// Only deletes the file if it's in our folder, the Godot version may be using it.
void delete_core(App& app, const std::string& id) {
    auto& cores = app.settings.cores;
    const auto it = std::find_if(cores.begin(), cores.end(), [&](const Core& c) { return c.id == id; });
    if (it == cores.end()) return;
    std::error_code ec;
    if (fs::equivalent(it->path.parent_path(), data_dir() / "cores", ec)) fs::remove(it->path, ec);
    cores.erase(it), save(app), app.rescan();
    app.alert(tr("core apagado: ", "core deleted: ") + core_name(id));
}

Option core_option(const std::string& id, const GameOption& o);
const GameOptions* options_of_core(App& app, const std::string& id);
std::vector<Option> core_all_options(App& app, const std::string& id);

void switch_files(std::vector<Option>& page, const std::string& id);
void bios_files(std::vector<Option>& page, const Emulator& of);
// Of the cores that can use the drivers of the player: "eden_gpu_driver"...
bool is_driver(const GameOption& o) { return o.key.ends_with("_gpu_driver"); }
std::string driver_name(App& app, const std::string& core);
std::vector<Option> drivers_page(App& app, const std::string& core);

std::vector<Option> core_page(App& app, const std::string& id) {
    const auto& cores = app.library.cores();
    const auto core = std::find_if(cores.begin(), cores.end(), [&](const Core& c) { return c.id == id; });
    if (core == cores.end()) return {};
    std::string plays;
    for (const System* s : core->systems) plays += (plays.empty() ? "" : " // ") + std::string(s->name);
    const auto games = std::count_if(app.library.games().begin(), app.library.games().end(), [&](const Game& g) { return g.core == core->path; });
    Option card{Option::Card, core_name(id), core_name(id), plays.empty() ? "nenhum sistema usa este core ainda" : plays,
                plays.empty() ? "no system uses this core yet" : plays};
    card.art = id, card.chips = {std::to_string(games) + tr(games == 1 ? " jogo" : " jogos", games == 1 ? " game" : " games"), core->path.filename().string()};
    const bool own = !core->games.empty();
    const std::string folder = own ? core->games.string() : "";

    Option games_folder{Option::Action, "pasta própria", "own folder",
                        own ? folder : "uma pasta só para os jogos dele",
                        own ? folder : "a folder for its games alone", nullptr,
                        [own, folder](App&, int way) {
                            if (!way) choose_folder(own ? fs::path(folder) : home_dir());
                        },
                        [own, folder](App&) { return own ? fs::path(folder).filename().string() : std::string(tr("universal", "universal")); },
                        nullptr, kFolder};
    games_folder.answer = [id](App& app, const std::string& chosen) { set_core_games(app, id, chosen); };
    std::vector<Option> page{card, games_folder};
    if (own)
        page.push_back({Option::Action, "usar a pasta universal", "use the universal folder", "esquece a pasta própria deste core",
                        "forgets the own folder of this core", nullptr,
                        [id](App& app, int way) {
                            if (!way) set_core_games(app, id, {});
                        },
                        nullptr, nullptr, kFolder});
    if (const Emulator* e = core_files(id)) e->needs & Emulator::Bios ? bios_files(page, *e) : switch_files(page, e->id);
    if (Drivers::usable(id)) {
        page.push_back(header("vídeo", "video"));
        page.push_back({Option::Submenu, "driver da gpu", "gpu driver", "troque, baixe e importe; o certo muda muito o desempenho", "change, download and import; the right one changes the speed a lot",
                        nullptr, nullptr, [id](App& app) { return driver_name(app, id); }, [id](App& app) { return drivers_page(app, id); }, kChip});
    }
    page.push_back(header("opções", "options"));
    if (const GameOptions* options = options_of_core(app, id); options && !options->all.empty()) {
        for (const GameOption& o : options->all)
            if (o.group == "video" && !(is_driver(o) && Drivers::usable(id))) page.push_back(core_option(id, o));
        page.push_back({Option::Submenu, "todas as opções do core", "all the options of the core", "o que ele declara, por grupo, como no retroarch",
                        "what it declares, by group, as in retroarch", nullptr, nullptr,
                        [options](App&) { return std::to_string(std::count_if(options->all.begin(), options->all.end(), [](const GameOption& o) { return o.group != kLosslessGroup; })); }, [id](App& app) { return core_all_options(app, id); }, kChip});
    } else if (app.library.reading_options(*core)) {
        // leave out the rows below, or the focus moves when the options arrive
        page.push_back({Option::Info, "lendo as opções do core...", "reading the options of the core..."});
        return page;
    } else {
        page.push_back({Option::Info, "este core não declara opções", "this core declares no options", "ou não abriu sozinho", "or it did not open by itself"});
    }
    std::error_code ec;
    const bool ours = fs::equivalent(core->path.parent_path(), data_dir() / "cores", ec);
    Option erase{Option::Action, "apagar core", "delete core",
                 ours ? "o arquivo sai do computador; os jogos ficam" : "sai do catui; o arquivo do catui em godot fica lá",
                 ours ? "its file leaves the computer; the games stay" : "it leaves catui; the file of catui in godot stays there", nullptr,
                 [id](App& app, int way) {
                     if (!way) delete_core(app, id);
                 },
                 nullptr, nullptr, mask::trash};
    erase.danger = erase.leaves = true;
    page.push_back(erase);
    return page;
}

// Only stored if it differs from the default. Applies the next time a game is started.
Option core_option(const std::string& id, const GameOption& o) {
    auto now = [id, o](App& app) {
        const std::string chosen = app.settings.option(id, o);
        for (const auto& v : o.values)
            if (v.first == chosen) return v;
        for (const auto& v : o.values)
            if (v.first == o.fallback) return v;
        return o.values.front();
    };
    auto set = [id, o](App& app, const std::string& value) { app.settings.choose_option(id, o, value); };
    Option out{is_switch(o) ? Option::Toggle : Option::Choice, o.label, o.label, o.info, o.info};
    out.value = [now](App& app) { return says_yes(now(app).first) ? 1.f : 0.f; };
    out.text = [now](App& app) { return now(app).second; };
    out.change = [o, now, set](App& app, int way) {
        const int n = int(o.values.size());
        int at = 0;
        for (int i = 0; i < n; ++i)
            if (o.values[size_t(i)].first == now(app).first) at = i;
        set(app, o.values[size_t((at + (way ? way : 1) + n) % n)].first);
    };
    return out;
}

const GameOptions* options_of_core(App& app, const std::string& id) {
    for (const Core& c : app.library.cores())
        if (c.id == id) return &app.library.core_options(c);
    return nullptr;
}

std::vector<Option> core_all_options(App& app, const std::string& id) {
    std::vector<Option> page;
    const GameOptions* options = options_of_core(app, id);
    if (!options) return page;
    const auto groups = by_group(*options);
    for (const auto& [name, in] : groups) {
        if (!in.empty() && in.front()->group == kLosslessGroup) continue;  // set in each game
        if (groups.size() > 1) {
            const std::string shown = name.empty() ? tr("gerais", "general") : name == "?" ? tr("outras", "others") : name;
            page.push_back({Option::Header, shown, shown});
        }
        for (const GameOption* o : in) page.push_back(core_option(id, *o));
    }
    return page;
}

const GameOption* driver_option(App& app, const std::string& core) {
    if (const GameOptions* options = options_of_core(app, core))
        for (const GameOption& o : options->all)
            if (is_driver(o)) return &o;
    return nullptr;
}

std::string driver_name(App& app, const std::string& core) {
    const GameOption* o = driver_option(app, core);
    if (!o) return "";
    const std::string chosen = app.settings.option(core, *o);
    for (const auto& [id, name] : o->values)
        if (id == chosen) return name;
    return o->values.front().second;
}

std::vector<Option> installed_drivers(App& app, const std::string& core) {
    std::vector<Option> page;
    for (const GpuDriver& d : app.drivers.installed()) {
        const std::string about = d.name + (d.version.empty() ? "" : " // " + d.version);
        Option one{Option::Action, d.id, d.id, about, about, nullptr,
                   [core, id = d.id](App& app, int way) {
                       if (way) return;
                       app.drivers.remove(id), app.library.forget_options(core);
                       app.alert(tr("driver apagado: ", "driver deleted: ") + id);
                   },
                   nullptr, nullptr, kChip};
        one.danger = true, one.button = {mask::trash, "apagar", "delete"};
        page.push_back(one);
    }
    if (page.empty()) page.push_back({Option::Info, "nenhum driver instalado ainda", "no driver installed yet"});
    return page;
}

std::vector<Option> drivers_page(App& app, const std::string& core) {
    Drivers& drivers = app.drivers;
    drivers.look();
    const auto megabytes = [](int64_t bytes) { return std::to_string((bytes + (1 << 19)) >> 20) + " MB"; };
    const std::string coming = drivers.coming(), gpu = Drivers::gpu();
    Option card{Option::Card, gpu, gpu, "o driver que os jogos deste core usam", "the driver the games of this core use"};
    card.icon = kChip;
    card.chips = {std::to_string(drivers.installed().size()) + tr(drivers.installed().size() == 1 ? " instalado" : " instalados", " installed")};
    if (!coming.empty()) card.progress = drivers.progress(), card.doing = coming;
    std::vector<Option> page{card};
    if (const GameOption* o = driver_option(app, core)) {
        Option which = core_option(core, *o);
        which.pt = "driver em uso", which.en = "driver in use", which.about_pt = "vale quando o jogo for aberto de novo", which.about_en = "applies when the game is opened again";
        which.roomy = true;
        page.push_back(which);
    }
    Option import{Option::Action, "importar um driver", "import a driver", "um zip do turnip, ou de outro driver do adrenotools", "a zip of turnip, or of another driver for adrenotools", nullptr,
                  [](App&, int way) {
                      if (!way) choose_file("driver", "zip", home_dir());
                  },
                  nullptr, nullptr, kFolder};
    import.answer = [](App& app, const std::string& file) { app.drivers.bring(file); };
    page.push_back(import);
    // A page of its own, so the list below doesn't move when one is installed.
    page.push_back({Option::Submenu, "instalados", "installed", "ver e apagar os que já estão aqui", "see and delete the ones already here", nullptr, nullptr,
                    [](App& app) { return std::to_string(app.drivers.installed().size()); }, [core](App& app) { return installed_drivers(app, core); }, kLayers});
    page.push_back(header("baixar", "download"));
    Option search{Option::Field, "pesquisar", "search", "pelo nome, por quem fez ou pela data", "by name, by who made it or by date", nullptr, nullptr, [](App& app) { return app.drivers.search; }, nullptr, kGlobe};
    search.answer = [](App& app, const std::string& typed) { app.drivers.search = typed; };
    page.push_back(search);
    if (drivers.looking()) page.push_back({Option::Info, "procurando drivers...", "looking for drivers..."});
    const GameOption* const option = driver_option(app, core);
    const std::string wanted = lower(drivers.search), used = option ? app.settings.option(core, *option) : "";
    int shown = 0;
    for (const DriverOffer& offer : drivers.offers) {
        if (!wanted.empty() && lower(offer.id + " " + offer.from + " " + offer.date).find(wanted) == std::string::npos) continue;
        ++shown;
        const std::string about = offer.from + " // " + offer.date + " // " + megabytes(offer.size);
        Option one{Option::Action, offer.id, offer.id, about, about, nullptr,
                   [core, offer](App& app, int way) {
                       if (way) return;
                       if (app.drivers.coming() == offer.id) return app.drivers.cancel();
                       if (const GameOption* o = driver_option(app, core); o && app.drivers.has(offer.id)) {
                           app.settings.choose_option(core, *o, offer.id);
                           return app.alert(tr("em uso: ", "in use: ") + offer.id);
                       }
                       if (!app.drivers.coming().empty()) return app.alert(tr("espere o que já está vindo", "wait for the one already coming"));
                       app.drivers.download(offer);
                   },
                   nullptr, nullptr, kChip};
        if (coming == offer.id) one.button = {mask::stop, "cancelar", "cancel"};
        else if (offer.id == used) one.button = {kPlay, "em uso", "in use"};
        else if (drivers.has(offer.id)) one.button = {kPlay, "usar", "use"};
        else one.button = {kDown, "baixar", "download"};
        page.push_back(one);
    }
    if (!shown && !drivers.looking()) page.push_back({Option::Info, "nenhum driver encontrado", "no driver found"});
    return page;
}

Color pc_color() {
    for (const System& s : systems())
#ifdef _WIN32
        if (std::string(s.id) == "windows") return rgb(s.color);
#else
        if (std::string(s.id) == "linux") return rgb(s.color);
#endif
    return 0;
}

std::vector<Option> pc_game_page(App& app, const fs::path& exe) {
    const auto& games = app.library.games();
    const auto g = std::find_if(games.begin(), games.end(), [&](const Game& x) { return x.path == exe; });
    if (g == games.end()) return {};
    [[maybe_unused]] const bool windows = std::string(g->system->id) == "windows";
#ifdef _WIN32
    const char *const how = "windows, na janela dele", *const how_en = "windows, in its own window";
#else
    const char *const how = windows ? "windows, pelo proton" : "linux, nativo", *const how_en = windows ? "windows, through proton" : "linux, native";
#endif
    Option card{Option::Card, g->name, g->name, how, how_en};
    card.icon = kPenguin, card.ink = rgb(g->system->color);
#ifdef _WIN32
    card.chips = {exe.filename().string()};
#else
    card.chips = {exe.filename().string(), windows ? (g->proton.empty() ? std::string(tr("sem proton", "no proton")) : g->proton.filename().string()) : "seamless"};
#endif
    Option out{Option::Action, "tirar do catui", "remove from catui", "os arquivos do jogo ficam onde estão", "the files of the game stay where they are", nullptr,
               [exe](App& app, int way) {
                   if (way) return;
                   auto& list = app.settings.pc_games;
                   list.erase(std::remove(list.begin(), list.end(), exe), list.end());
                   save(app), app.rescan(), app.alert(tr("jogo tirado do catui", "game removed from catui"));
               },
               nullptr, nullptr, mask::trash};
    out.danger = out.leaves = true;
    if (g->steam)
        out = {Option::Action, "desinstalar", "uninstall", "a steam pergunta antes", "steam asks first", nullptr,
               [id = g->steam, name = g->name](App& app, int way) {
                   if (!way) app.uninstall_steam(id, name);
               },
               nullptr, nullptr, mask::trash};
    return {card, out};
}

[[maybe_unused]] std::vector<Option> pc_page(App& app) {
    const auto pcs = std::count_if(app.library.games().begin(), app.library.games().end(), [](const Game& g) { return g.pc(); });
#ifdef _WIN32
    Option card{Option::Card, "jogos de pc", "pc games", "abrem na janela deles, na frente do catui", "they open in their own window, in front of catui"};
#else
    Option card{Option::Card, "linux", "linux", "jogos de pc no catui, sem janela por cima", "pc games inside catui, no window on top"};
#endif
    card.icon = kPenguin, card.ink = pc_color();
    card.chips = {std::to_string(pcs) + tr(pcs == 1 ? " jogo de pc" : " jogos de pc", pcs == 1 ? " pc game" : " pc games")};
#ifndef _WIN32
    card.chips.push_back("seamless");
#endif
    std::vector<Option> page{card,
#ifndef _WIN32
                             own({Option::Submenu, "proton", "proton", "os pacotes que rodam os jogos de windows", "the packages that run the windows games", nullptr, nullptr,
                              [](App& app) {
                                  const fs::path used = proton_package(app.protons, app.settings.proton);
                                  return used.empty() ? std::string(tr("nenhum", "none")) : used.filename().string();
                              },
                              [](App&) { return std::vector<Option>{}; }, kPenguin},
                                 proton_shelf()),
#endif
                             header("jogos de pc", "pc games")};
    for (const Game& g : app.library.games()) {
        if (!g.pc()) continue;
        const fs::path exe = g.path;
        Option o = half({Option::Submenu, g.name, g.name, "", "", nullptr, nullptr, nullptr, [exe](App& app) { return pc_game_page(app, exe); }, kPenguin});
        o.ink = rgb(g.system->color);
        page.push_back(o);
    }
    if (!pcs) page.push_back({Option::Info, "nenhum jogo de pc ainda", "no pc games yet", "importe o programa de um, em emulação", "import the program of one, in emulation"});
    return page;
}

Color emulator_color(const Emulator& e) {
    for (const System& s : systems())
        for (const char* id : s.emulators)
            if (id == std::string(e.id)) return rgb(s.color);
    return 0;
}

// "SCPH-39001_BIOS_V7_USA_160.BIN" -> "SCPH-39001 BIOS V7 USA 160"
std::string bios_name(const std::string& file) {
    std::string out = fs::path(file).stem().string();
    std::replace(out.begin(), out.end(), '_', ' ');
    return out;
}

Option console_file(const std::string& id, Placing::Kind kind, const char* pt, const char* en, const char* about_pt, const char* about_en,
                    const char* extensions, std::function<std::string(App&, const Emulator&)> there, Mask icon) {
    Option o{Option::Action, pt, en, about_pt, about_en, nullptr,
             [kind, extensions](App&, int way) {
                 if (!way) choose_file(kind == Placing::Bios ? "bios" : kind == Placing::Keys ? tr("chaves", "keys") : "firmware", extensions, home_dir());
             },
             [id, kind, there](App& app) {
                 const Emulator* e = emulator(id);
                 if (app.placing.busy() && app.placing.kind == kind) return std::string(tr("instalando...", "installing..."));
                 return e ? there(app, *e) : std::string();
             },
             nullptr, icon};
    o.answer = [id, kind](App& app, const std::string& file) {
        if (const Emulator* e = emulator(id)) {
            if (app.placing.busy()) return app.alert(tr("espere o que já está sendo instalado", "wait for the one being installed"));
            app.placing.start(kind, *e, file);
        }
    };
    return o;
}

void switch_files(std::vector<Option>& page, const std::string& id) {
    page.push_back(header("arquivos do switch", "files of the switch"));
    page.push_back(console_file(id, Placing::Keys, "chaves", "keys", "um zip com o prod.keys, ou o próprio prod.keys",
                                "a zip with prod.keys, or prod.keys itself", "zip;keys",
                                [](App&, const Emulator& e) { return std::string(has_keys(e) ? tr("instaladas", "installed") : tr("faltam", "missing")); },
                                kKey));
    page.push_back(console_file(id, Placing::Firmware, "firmware", "firmware", "o zip do firmware, ou um .nca da pasta dele",
                                "the zip of the firmware, or a .nca of its folder", "zip;nca",
                                [](App&, const Emulator& e) {
                                    const int n = firmware_count(e);
                                    return n ? std::to_string(n) + tr(" arquivos", " files") : std::string(tr("falta", "missing"));
                                },
                                kLayers));
}

void bios_files(std::vector<Option>& page, const Emulator& of) {
    const std::string id = of.id;
    page.push_back(header("bios", "bios"));
    page.push_back(console_file(id, Placing::Bios, "instalar bios", "install bios", "um zip de bios, ou o arquivo .bin de uma",
                                "a zip of bioses, or the .bin file of one", "zip;bin;rom0",
                                [](App&, const Emulator& e) {
                                    const size_t n = bioses(e).size();
                                    return n ? std::to_string(n) + tr(n == 1 ? " instalada" : " instaladas", " installed") : std::string(tr("nenhuma", "none"));
                                },
                                kChip));
    if (!bioses(of).empty()) {
        Option which{Option::Choice, "bios usada", "bios in use", "a que o ps2 liga; a região dela é a dos jogos", "the one the ps2 boots; its region is the games'"};
        which.text = [id](App&) {
            const Emulator* e = emulator(id);
            const std::string chosen = e ? chosen_bios(*e) : "";
            return chosen.empty() ? std::string(tr("nenhuma", "none")) : bios_name(chosen);
        };
        which.change = [id](App& app, int way) {
            const Emulator* e = emulator(id);
            if (!e) return;
            const std::vector<std::string> all = bioses(*e);
            if (all.empty()) return;
            const auto at = std::find(all.begin(), all.end(), chosen_bios(*e));
            const int now = at == all.end() ? -1 : int(at - all.begin()), n = int(all.size());
            choose_bios(*e, all[size_t(((now + (way ? way : 1)) % n + n) % n)]), app.rescan();
        };
        page.push_back(which);
    }
}

std::vector<Option> emulator_page(App& app, const std::string& id) {
    const Emulator* e = emulator(id);
    if (!e) return {};
    std::string plays;
    for (const System& s : systems())
        for (const char* x : s.emulators)
            if (x == std::string(id)) plays += (plays.empty() ? "" : " // ") + std::string(s.name);
    const auto games = std::count_if(app.library.games().begin(), app.library.games().end(), [&](const Game& g) { return g.emulator_id == id; });
    Option card{Option::Card, emulator_title(*e), emulator_title(*e), plays, plays};
    card.art = e->mark;
    card.chips = {std::to_string(games) + tr(games == 1 ? " jogo" : " jogos", games == 1 ? " game" : " games"), e->app ? "app" : "seamless"};
    std::vector<Option> page{card};
    if (e->app)
        page.push_back({Option::Action, "abrir o emulador", "open the emulator", "bios, chaves, controles e saves ficam nele", "its bios, keys, controls and saves are kept there", nullptr,
                        [id](App& app, int way) {
                            const Emulator* e = emulator(id);
                            if (!way && e && !launcher::open_app(emulator_program(*e).string())) app.mixer.sfx("back"), app.alert(tr("esse app não abriu", "that app did not open"));
                        },
                        nullptr, nullptr, kPlay});
    if (e->needs & Emulator::Bios) bios_files(page, *e);
    if (e->needs & (Emulator::Keys | Emulator::Firmware)) switch_files(page, id);
    // Options we write to the emulator's config, starting with the console language.
    if (const GameOptions options = emulator_options(*e); !options.all.empty()) {
        page.push_back(header("opções", "options"));
        for (const GameOption& o : options.all) page.push_back(core_option(id, o));
    }
    return page;
}

std::vector<Option> emulation(App& app) {
    std::vector<Option> page{
        {Option::Submenu, "pastas de jogos", "games folders", "onde procurar os jogos, cada lugar onde eles estão",
         "where to look for the games, each place they are in", nullptr, nullptr,
         [](App& app) {
             const auto& folders = app.settings.game_folders;
             if (folders.empty()) return std::string(tr("nenhuma", "none"));
             return folders.front().filename().string() + (folders.size() > 1 ? " +" + std::to_string(folders.size() - 1) : "");
         },
         [](App& app) {
             Option add{Option::Action, "adicionar pasta", "add a folder", "mais um lugar onde procurar jogos", "one more place to look for games", nullptr,
                        [](App&, int way) {
                            if (!way) choose_folder(home_dir());
                        },
                        nullptr, nullptr, kImport};
             add.answer = [](App& app, const std::string& chosen) {
                 auto& folders = app.settings.game_folders;
                 if (std::find(folders.begin(), folders.end(), fs::path(chosen)) != folders.end())
                     return app.mixer.sfx("back"), app.alert(tr("essa pasta já está aqui", "that folder is here already"));
                 folders.emplace_back(chosen), save(app), app.rescan(), app.mixer.sfx("ok");
                 app.alert(tr("procurando jogos em ", "looking for games in ") + fs::path(chosen).filename().string());
             };
             // Number of games in a folder, and their consoles.
             auto in = [&](const fs::path& folder, std::map<std::string, int>* consoles = nullptr) {
                 int n = 0;
                 for (const std::vector<Game>* list : std::initializer_list<const std::vector<Game>*>{&app.library.games(), &app.library.waiting()})
                     for (const Game& g : *list) {
                         const auto [end, _] = std::mismatch(folder.begin(), folder.end(), g.path.begin(), g.path.end());
                         if (end != folder.end()) continue;
                         ++n;
                         if (consoles && g.system) (*consoles)[g.system->tag]++;
                     }
                 return n;
             };
             auto games_text = [](size_t n) { return std::to_string(n) + tr(n == 1 ? " jogo" : " jogos", n == 1 ? " game" : " games"); };
             const size_t folders = app.settings.game_folders.size(), found = app.library.games().size() + app.library.waiting().size();
             Option card{Option::Card, "pastas de jogos", "games folders", "o catui procura nelas e em tudo o que está dentro",
                         "catui looks in them and in all that is inside"};
             card.icon = kFolder;
             card.chips = {std::to_string(folders) + tr(folders == 1 ? " pasta" : " pastas", folders == 1 ? " folder" : " folders"), games_text(found)};
             if (const size_t waiting = app.library.waiting().size()) card.chips.push_back(std::to_string(waiting) + tr(" esperam o core", " wait for a core"));
             std::vector<Option> page{card, add};
             if (folders) page.push_back(header("pastas", "folders"));
             for (const fs::path& f : app.settings.game_folders) {
                 std::map<std::string, int> consoles;
                 const int n = in(f, &consoles);
                 std::string seen;
                 for (const auto& [tag, count] : consoles) seen += (seen.empty() ? "" : " ") + tag;
                 if (seen.empty()) seen = tr("nenhum jogo achado aqui", "no game found here");
                 page.push_back({Option::Submenu, f.filename().string(), f.filename().string(), seen, seen, nullptr, nullptr,
                                 [n, games_text](App&) { return games_text(size_t(n)); },
                                 [f, n, consoles, games_text](App&) {
                                     Option card{Option::Card, f.filename().string(), f.filename().string(), f.string(), f.string()};
                                     card.icon = kFolder, card.chips = {games_text(size_t(n))};
                                     for (const auto& [tag, count] : consoles) card.chips.push_back(tag + " " + std::to_string(count));
                                     Option open{Option::Action, "abrir no computador", "open on the computer", "a pasta, na janela do sistema",
                                                 "the folder, in the window of the system", nullptr,
                                                 [f](App& app, int way) {
                                                     if (!way) open_folder(f), app.mixer.sfx("ok");
                                                 },
                                                 nullptr, nullptr, kFolder};
                                     Option out{Option::Action, "tirar esta pasta", "remove this folder", "os jogos dela saem da biblioteca; os arquivos ficam",
                                                "its games leave the library; the files stay", nullptr,
                                                [f](App& app, int way) {
                                                    if (!way) std::erase(app.settings.game_folders, f), save(app), app.rescan();
                                                },
                                                nullptr, nullptr, mask::trash};
                                     out.danger = out.leaves = true;
                                     return std::vector<Option>{card, open, out};
                                 },
                                 kFolder});
             }
             return page;
         },
         kFolder},
        {Option::Action, "importar core ou jogo", "import core or game", "escolha um arquivo do computador, ou solte-o na janela",
         "choose a file of your computer, or drop it on the window", nullptr,
         [](App&, int way) {
             if (way) return;
             std::string extensions = std::string(core_suffix()).substr(std::string(core_suffix()).rfind('.') + 1);
             for (const System& s : systems())
                 for (const char* e : s.extensions) extensions += ";" + std::string(e + 1);
             for (const char* e : disc_extensions()) extensions += ";" + std::string(e + 1);
#ifdef _WIN32
             extensions += ";exe";
#elif !defined(__ANDROID__)
             // PC games. Files without an extension need "all files".
             extensions += ";exe;x86_64;AppImage;bin;sh";
#endif
             choose_file(tr("cores e jogos", "cores and games"), extensions, home_dir());
         },
         nullptr, nullptr, kImport},
        header("instalados", "installed")};
#ifndef __ANDROID__
#ifdef _WIN32
    const char *const pcs = "jogos de pc", *const pcs_en = "pc games";
#else
    const char *const pcs = "linux", *const pcs_en = "linux";
#endif
    Option pc = half({Option::Submenu, pcs, pcs_en, "", "", nullptr, nullptr, nullptr, pc_page, kPenguin});
    pc.ink = pc_color();
    page.push_back(pc);
#endif
    for (const Core& core : app.library.cores()) {
        const std::string name = core_name(core.id), id = core.id;
        Option o = half({Option::Submenu, name, name, "", "", nullptr, nullptr, nullptr, [id](App& app) { return core_page(app, id); }, kChip});
        if (!core.systems.empty()) o.ink = rgb(core.systems.front()->color);
        o.art = core.id;
        page.push_back(o);
    }
    for (const Emulator& e : emulators()) {
        if (emulator_program(e).empty()) continue;
        const std::string id = e.id, name = emulator_title(e);
        Option o = half({Option::Submenu, name, name, "", "", nullptr, nullptr, nullptr, [id](App& app) { return emulator_page(app, id); }, kChip});
        o.ink = emulator_color(e), o.art = e.mark;
        page.push_back(o);
    }
    if (app.library.cores().empty())
        page.push_back({Option::Info, "nenhum core ainda", "no cores yet", "importe um para jogar", "import one to play"});
    return page;
}

std::string media_status(const MediaState& m) {
    switch (m.kind) {
        case MediaState::Off: return tr("desligado", "off");
        case MediaState::Working: return tr("baixando...", "downloading...");
        case MediaState::Done: return tr("tudo baixado", "all downloaded");
        case MediaState::Refused: return tr("chave recusada", "key refused");
        // Tried again on the next start.
        case MediaState::Offline: return tr("sem resposta", "no answer");
    }
    return "";
}

void working(Option& card, const MediaState& m) {
    if (m.kind != MediaState::Working) return;
    card.progress = m.total > 0 ? float(m.have) / float(m.total) : 0, card.doing = m.now;
}
std::string service_state(const MediaState& m) {
    if (m.kind == MediaState::Working) return tr("baixando ", "downloading ") + std::to_string(m.have) + "/" + std::to_string(m.total);
    if (m.kind == MediaState::Done) return tr("pronto", "done");
    return media_status(m);
}

std::vector<Option> iidb_page(App& app) {
    const MediaState m = app.library.media();
    Option card{Option::Card, "iidb", "iidb", "iidb.iisu.network", "iidb.iisu.network"};
    card.showcase = true, card.shelf = "iidb";
    card.chips = {std::to_string(m.have) + " / " + std::to_string(m.total)};
    if (m.kind != MediaState::Done) card.chips.push_back(m.kind == MediaState::Off ? tr("sem chave", "no key") : media_status(m));
    working(card, m);
    Option key{Option::Field, "chave da api", "api key", "", "", nullptr, nullptr, [](App& app) { return app.settings.iidb_key; }, nullptr, kKey};
    key.answer = [](App& app, const std::string& typed) {
        app.settings.iidb_key = typed, app.settings.own_iidb_key = typed, save(app);
        app.library.set_media_key(typed);
        app.alert(typed.empty() ? tr("iidb desligado", "iidb turned off") : tr("chave guardada", "key kept"));
    };
    return {card, key,
            {Option::Action, "pegar uma chave", "get a key", "", "", nullptr,
             [](App&, int way) {
                 if (!way) open_in_system("https://accounts.iisu.network");
             },
             nullptr, nullptr, kGlobe}};
}

std::vector<Option> launchbox_page(App& app) {
    const MediaState m = app.library.launchbox();
    Option card{Option::Card, "launchbox", "launchbox", "gamesdb.launchbox-app.com", "gamesdb.launchbox-app.com"};
    card.showcase = true, card.shelf = "launchbox";
    card.chips = {std::to_string(m.have) + " / " + std::to_string(m.total)};
    if (m.kind != MediaState::Done) card.chips.push_back(media_status(m));
    working(card, m);
    return {card,
            {Option::Toggle, "launchbox", "launchbox", "usar o launchbox games database", "use the launchbox games database",
             [](App& app) { return app.settings.launchbox ? 1.f : 0.f; },
             [](App& app, int) { app.settings.launchbox = !app.settings.launchbox, save(app), app.library.set_launchbox(app.settings.launchbox); }},
            {Option::Action, "abrir o site", "open the site", "", "", nullptr,
             [](App&, int way) {
                 if (!way) open_in_system("https://gamesdb.launchbox-app.com");
             },
             nullptr, nullptr, kGlobe}};
}

std::vector<Option> lossless_page(App& app) {
    const fs::path dll = app.lossless_dll;
    const bool here = !dll.empty(), good = here && lossless_has_shaders(dll), own = !app.settings.lossless_file.empty();
    constexpr bool steam = !launcher::kBuilt;  // There is none on Android, only the file.
    Option card{Option::Card, "lossless scaling", "lossless scaling", steam ? "mais quadros em qualquer jogo, com a sua cópia da steam" : "mais quadros em qualquer jogo, com a sua Lossless.dll",
                steam ? "more frames in any game, with your own copy of steam" : "more frames in any game, with your own Lossless.dll"};
    card.art = "lossless_scaling";
    card.chips = {!here ? tr("não encontrado", "not found") : good ? tr("pronto", "ready") + std::string(lossless_has(dll, 4) ? ", lsfg 4" : ", lsfg 3.1") : tr("sem shaders do vulkan", "no shaders for vulkan")};
    if (here) card.chips.push_back(own && dll == app.settings.lossless_file ? tr("escolhido por você", "chosen by you") : dll.parent_path().filename() == "Lossless Scaling" ? "steam" : tr("achado na sua pasta", "found in your folder"));
    auto choose = [](App& app, const fs::path& file) {
        app.settings.lossless_file = file, save(app);
        app.lossless_dll = find_lossless(file, app.settings.game_folders);
    };
    Option file{Option::Action, "Lossless.dll", "Lossless.dll", here ? dll.string() : "escolha onde ela está", here ? dll.string() : "choose where it is", nullptr,
                [](App&, int way) {
                    if (!way) choose_file("Lossless.dll", "dll", home_dir());
                },
                nullptr, nullptr, kFolder};
    file.answer = [choose](App& app, const std::string& chosen) {
        if (!lossless_has_shaders(chosen)) return app.mixer.sfx("back"), app.alert(tr("esta dll não tem os shaders do vulkan", "this dll has no shaders for vulkan"));
        choose(app, chosen), app.mixer.sfx("ok");
    };
    std::vector<Option> page{card, file};
    if (own)
        page.push_back({Option::Action, "achar sozinho", "find it by itself", "esquece a escolhida", "forgets the one chosen", nullptr,
                        [choose](App& app, int way) {
                            if (!way) choose(app, {});
                        },
                        nullptr, nullptr, kFolder});
    if (!steam && !good)
        page.push_back({Option::Info, here ? "essa versão não serve" : "ou deixe o catui achar", here ? "this version does not work" : "or let catui find it",
                        here ? "ela não tem os shaders que o catui usa" : "numa pasta lossless, ao lado da pasta dos jogos", here ? "it has no shaders catui can use" : "in a folder called lossless, beside the one of the games"});
    else if (!good)
        page.push_back({Option::Info, here ? "na steam: propriedades, betas, lsfg-vk" : "instale o lossless scaling pela steam", here ? "on steam: properties, betas, lsfg-vk" : "install lossless scaling from steam",
                        here ? "essa versão traz os shaders que o catui usa" : "depois, em propriedades, betas, escolha lsfg-vk", here ? "that version has the shaders catui uses" : "then, in properties, betas, choose lsfg-vk"});
    else
        page.push_back({Option::Info, "ligue em cada jogo", "turn it on in each game", "no menu do jogo: configurações, lossless", "in the menu of the game: settings, lossless"});
    return page;
}

std::string steam_status(const App& app) {
    switch (app.steam.state()) {
        case Steam::State::Off: return tr("desligada", "off");
        case Steam::State::Reading: return tr("lendo...", "reading...");
        case Steam::State::Missing: return tr("não encontrada", "not found");
        case Steam::State::Ready: return std::to_string(app.steam.games().size()) + tr(app.steam.games().size() == 1 ? " jogo" : " jogos", app.steam.games().size() == 1 ? " game" : " games");
    }
    return "";
}

std::vector<Option> steam_page(App& app) {
    const Steam::State state = app.steam.state();
    const bool ready = state == Steam::State::Ready, off = state == Steam::State::Off;
    Option card{Option::Card, "steam", "steam", "os instalados aparecem na biblioteca", "the installed ones show in the library"};
    card.showcase = true, card.shelf = "steam";
    card.chips = {steam_status(app)};
    // The same rows whatever the state, so nothing moves when it's turned on.
    std::vector<Option> page{card,
                             {Option::Toggle, "sincronizar com a steam", "sync with steam", "só lê os arquivos dela, neste computador", "only reads its files, on this computer",
                              [](App& app) { return app.settings.steam ? 1.f : 0.f; },
                              [](App& app, int) { app.settings.steam = !app.settings.steam, save(app), app.follow_steam(); }, nullptr, nullptr, kPlug},
                             header("quando ligada", "when it's on"),
                             {Option::Toggle, "capas da steam", "steam covers", "as capas que a steam já baixou", "the covers steam already has",
                              [](App& app) { return app.settings.steam_art ? 1.f : 0.f; },
                              [](App& app, int) { app.settings.steam_art = !app.settings.steam_art, save(app), app.follow_steam(); }, nullptr, nullptr, kPicture}};
#ifdef _WIN32
    page.push_back({Option::Toggle, "abrir pela steam", "open with steam", "só os que precisam dela: saves na nuvem e conquistas", "only those that need it: cloud saves and achievements",
                    [](App& app) { return app.settings.steam_opens ? 1.f : 0.f; },
                    [](App& app, int) { app.settings.steam_opens = !app.settings.steam_opens, save(app); }, nullptr, nullptr, kPlug});
#endif
    const bool missing = state == Steam::State::Missing;
    const std::string where = ready ? app.steam.root().string() : "";
    Option folder{Option::Action, "pasta da steam", "steam folder", ready ? where : missing ? "não encontrada: escolha onde ela está" : "o catui procura sozinho",
                  ready ? where : missing ? "not found: choose where it is" : "catui looks for it", nullptr,
                  [](App&, int way) {
                      if (!way) choose_folder(home_dir());
                  },
                  nullptr, nullptr, kFolder};
    folder.answer = [](App& app, const std::string& file) {
        std::error_code ec;
        if (!fs::is_directory(fs::path(file) / "steamapps", ec)) return app.mixer.sfx("back"), app.alert(tr("a steam não está nesta pasta", "steam is not in this folder"));
        app.settings.steam_folder = file, save(app), app.follow_steam(), app.mixer.sfx("ok");
    };
    page.push_back(folder);
    for (size_t i = 3; i < page.size(); ++i) page[i].idle = off;
    return page;
}

std::string g_retro_user;  // Typed, until the password is.

std::vector<Option> retroachievements_page(App& app) {
    const Achievements& all = app.achievements;
    const bool in = all.in();
    Option card{Option::Card, "retroachievements", "retroachievements", "conquistas nos jogos clássicos", "achievements in classic games"};
    card.art = "retroachievements";
    if (in) card.chips = {all.name(), std::to_string(all.points()) + " pts"};
    else card.chips = {all.entering() ? tr("conectando...", "connecting...") : tr("desconectado", "disconnected")};
    std::vector<Option> page{card};
    if (!in) {
        Option user{Option::Field, "usuário", "user", "", "", nullptr, nullptr, [](App&) { return g_retro_user; }, nullptr, mask::at};
        user.hint_pt = "seu usuário", user.hint_en = "your user", user.shown = Option::Shown::Whole;
        user.answer = [](App&, const std::string& typed) { g_retro_user = typed; };
        Option password{Option::Field, "senha", "password", "", "", nullptr, nullptr, [](App&) { return std::string(); }, nullptr, kKey};
        password.hint_pt = "sua senha", password.hint_en = "your password", password.shown = Option::Shown::Never;
        password.answer = [](App& app, const std::string& typed) {
            if (typed.empty()) return;
            if (g_retro_user.empty()) return app.mixer.sfx("back"), app.alert(tr("falta o usuário", "the user is missing"));
            app.achievements.enter(g_retro_user, typed);
        };
        auto site = [](const char* pt, const char* en, const char* url) {
            return half({Option::Action, pt, en, "", "", nullptr, [url](App&, int way) { if (!way) open_in_system(url); }, nullptr, nullptr, kGlobe});
        };
        page.insert(page.end(), {user, password, site("criar conta", "make an account", "https://retroachievements.org/createaccount.php"),
                                 site("esqueci a senha", "forgot the password", "https://retroachievements.org/forgot-password")});
    }
    auto toggle = [&](const char* pt, const char* en, const char* about_pt, const char* about_en, auto field) {
        Option o{Option::Toggle, pt, en, about_pt, about_en, [field](App& app) { return field(app.settings) ? 1.f : 0.f; },
                 [field](App& app, int) { field(app.settings) = !field(app.settings), save(app); }};
        o.idle = !in;
        page.push_back(o);
    };
    page.push_back(header("como jogar", "how to play"));
    toggle("hardcore", "hardcore", "sem carregar save state. libera os placares", "no loading of save states. opens the leaderboards", [](Settings& s) -> bool& { return s.achievements.hardcore; });
    page.back().soon = !Achievements::has_hardcore();
    // It starts the open game over.
    page.back().danger = Achievements::has_hardcore() && !app.settings.achievements.hardcore && app.open_game();
    toggle("encore", "encore", "ganhar de novo as que você já tem", "earn again the ones you already have", [](Settings& s) -> bool& { return s.achievements.encore; });
    toggle("não oficiais", "unofficial", "conquistas ainda em teste", "achievements still being tested", [](Settings& s) -> bool& { return s.achievements.unofficial; });
    page.push_back(header("avisos no jogo", "in the game"));
    toggle("conquista ganha", "achievement earned", "o cartão no canto da tela", "the card in the corner of the screen", [](Settings& s) -> bool& { return s.achievement_news.won; });
    toggle("progresso", "progress", "no card do seu perfil", "in the card of your profile", [](Settings& s) -> bool& { return s.achievement_news.progress; });
    toggle("desafios", "challenges", "no card do seu perfil, quando um começa", "in the card of your profile, when one starts", [](Settings& s) -> bool& { return s.achievement_news.challenges; });
    toggle("placares", "leaderboards", "no card do seu perfil, só no hardcore", "in the card of your profile, only in hardcore", [](Settings& s) -> bool& { return s.achievement_news.boards; });
    toggle("som", "sound", "ao ganhar uma conquista", "when an achievement is earned", [](Settings& s) -> bool& { return s.achievement_news.sound; });
    if (in) {
        static const char* const cross[7] = {"#.....#", ".#...#.", "..#.#..", "...#...", "..#.#..", ".#...#.", "#.....#"};
        Option leave{Option::Action, "desconectar", "disconnect", all.name(), all.name(), nullptr,
                     [](App& app, int way) {
                         if (!way) g_retro_user.clear(), app.achievements.leave(), app.alert(tr("desconectado", "disconnected"));
                     },
                     nullptr, nullptr, kPlug};
        leave.danger = true, leave.button = {cross, "", ""};
        page.push_back(header("conta", "account")), page.push_back(leave);
    }
    return page;
}

std::vector<Option> integrations(App& app) {
    const std::string iidb = service_state(app.library.media()), launchbox = service_state(app.library.launchbox());
    // Nothing is sent to Discord while the status is hidden, so show the option as off.
    const bool hidden = app.settings.discord && app.settings.status == Status::Hidden;
    return {header("mídias dos jogos", "media of the games"),
            half(branded({Option::Submenu, "iidb", "iidb", iidb, iidb, nullptr, nullptr, nullptr, iidb_page}, "iidb")),
            half(branded({Option::Submenu, "launchbox", "launchbox", launchbox, launchbox, nullptr, nullptr, nullptr, launchbox_page}, "launchbox")),
#ifndef __ANDROID__
            header("lojas de jogos", "game stores"),
            branded({Option::Submenu, "steam", "steam", "os instalados aparecem na biblioteca", "the installed ones show in the library", nullptr, nullptr,
                     [](App& app) { return steam_status(app); }, steam_page}, "steam"),
#endif
            header("enquanto joga", "while you play"),
            branded({Option::Submenu, "lossless scaling", "lossless scaling", "mais quadros por segundo em qualquer jogo", "more frames a second in any game", nullptr, nullptr,
                     [](App& app) { return std::string(app.lossless_dll.empty() ? tr("não encontrado", "not found") : tr("encontrado", "found")); }, lossless_page}, "lossless_scaling"),
            branded({Option::Toggle, "discord", "discord", hidden ? "seu status está invisível: ligue para aparecer" : "o que você joga, no seu perfil do discord",
                     hidden ? "your status is invisible: turn it on to be seen" : "what you play, on your discord profile",
                     [](App& app) { return app.settings.discord && app.settings.status != Status::Hidden ? 1.f : 0.f; },
                     [](App& app, int) {
                         const bool unseen = app.settings.status == Status::Hidden;
                         app.settings.discord = unseen || !app.settings.discord;
                         if (unseen) app.settings.status = Status::Free, app.alert(tr("seu status agora é disponível", "your status is available now"));
                         save(app);
                     }}, "discord"),
            branded({Option::Submenu, "retroachievements", "retroachievements", "conquistas nos jogos clássicos", "achievements in classic games", nullptr, nullptr,
                     [](App& app) { return app.achievements.in() ? app.achievements.name() : std::string(tr("desconectado", "disconnected")); }, retroachievements_page}, "retroachievements")};
}

OwnPage& button_map(const std::string& runner, bool guide = false) {
    static std::map<std::string, ButtonMap> pages;
    return pages.try_emplace(runner, runner, guide).first->second;
}

void draw_touch_preview(App& app, Canvas& c, const Rect& r) {
    static const System* const gba = &*std::find_if(systems().begin(), systems().end(), [](const System& s) { return std::string_view(s.id) == "gba"; });
    const TouchLook& look = app.settings.touch;
    static Image shown;
    static std::vector<int> made;
    const int w = r.w, h = w * 9 / 20;
    const std::vector<int> now{w, look.body, look.opacity, look.size, int(app.look.accent), app.settings.dark};
    if (made != now) {
        Canvas screen;
        screen.resize(800, 360), screen.clear(app.settings.dark ? rgb(0x26282f) : rgb(0xcfc4f3));
        screen.blend(TouchPad::picture(gba, look.body, look, app.look.accent, 800, 360), 0, 0);
        shown = cover_fit(screen.image(), w, h), made = now;
    }
    const Rect at{r.x, r.y, w, h};
    draw_panel(app, c, at.grown(3)), c.picture(shown, at, app.look.key(), 1, 0, 0);
    c.text_center(r.cx(), at.bottom() + 10, look.body ? tr("com o corpo", "with the body") : tr("só os botões", "buttons alone"), app.look.accent);
    int y = at.bottom() + 24;
    for (const std::string& line : wrap(tr("por enquanto o snes, o mega drive, o gba, o psp, o ps1, o ps2 e o switch têm corpo. os outros usam os botões sobre o jogo", "for now the snes, the mega drive, the gba, the psp, the ps1, the ps2 and the switch have a body. the others use the buttons over the game"), r.w, Font::Thin))
        c.text_center(r.cx(), y, line, app.theme().dim, Font::Thin), y += 9;
}

std::vector<Option> touch_controls(App&) {
    auto percent = [](int TouchLook::*field, int least, int most) {
        return std::pair{std::function<float(App&)>([=](App& app) { return float(app.settings.touch.*field - least) / float(most - least); }),
                         std::function<void(App&, int)>([=](App& app, int way) { app.settings.touch.*field = std::clamp(app.settings.touch.*field + (way ? way : 1) * TouchLook::kStep, least, most), save(app); })};
    };
    const auto opacity = percent(&TouchLook::opacity, TouchLook::kFaintest, 100), size = percent(&TouchLook::size, TouchLook::kSmallest, TouchLook::kLargest);
    return {{Option::Choice, "mostrar", "show", "automático some quando um controle é usado", "automatic hides them when a controller is used", nullptr,
             [](App& app, int way) { app.settings.touch.show = TouchLook::Show((int(app.settings.touch.show) + (way < 0 ? 2 : 1)) % int(TouchLook::Show::Count)), save(app); },
             [](App& app) {
                 static const char* const kNames[][2] = {{"automático", "automatic"}, {"sempre", "always"}, {"nunca", "never"}};
                 const auto& now = kNames[size_t(app.settings.touch.show)];
                 return std::string(tr(now[0], now[1]));
             }},
            {Option::Toggle, "corpo do console", "console body", "a tela vira o console, sem controle ligado", "the screen becomes the console, without a controller",
             [](App& app) { return app.settings.touch.body ? 1.f : 0.f; }, [](App& app, int) { app.settings.touch.body = !app.settings.touch.body, save(app); }},
            {Option::Slider, "opacidade", "opacity", "dos botões sem o corpo", "of the buttons without the body", opacity.first, opacity.second,
             [](App& app) { return std::to_string(app.settings.touch.opacity); }},
            {Option::Slider, "tamanho", "size", "dos botões sem o corpo", "of the buttons without the body", size.first, size.second,
             [](App& app) { return std::to_string(app.settings.touch.size); }}};
}

std::vector<Option> controls(App& app) {
    std::vector<Option> page{
        {Option::Pad, "controle", "controller"},
        own({Option::Submenu, "ordem dos controles", "controller order", "quem é o jogador 1, 2...", "who is player 1, 2...", nullptr, nullptr,
             [](App& app) {
                 const size_t n = app.input.controllers().size() - 1;  // Don't count the keyboard.
                 return n ? std::to_string(n) + tr(n == 1 ? " ligado" : " ligados", " connected") : std::string(tr("nenhum ligado", "none connected"));
             },
             [](App&) { return std::vector<Option>{}; }, kPad},
            player_order_page()),
        {Option::Choice, "botões de ação", "face buttons", "qual botão confirma e qual volta", "which button confirms and which goes back", nullptr,
         [](App& app, int) { app.settings.nintendo_face = !app.settings.nintendo_face, app.settings.controls(app.input), save(app); },
         [](App& app) { return std::string(app.settings.nintendo_face ? "nintendo" : "xbox / ps"); }, nullptr, kFace},
        only_if(app.input.touch_screen, beside({Option::Submenu, "controles na tela", "on-screen controls", "os botões para jogar com o dedo", "the buttons to play with a finger", nullptr, nullptr, nullptr, touch_controls, kTouch},
                                               draw_touch_preview)),
        header("mapeamentos", "mappings")};
    auto changed = [](App& app, const std::string& runner) {
        const Mapping& m = app.settings.mapping(runner);
        int n = 0;
        for (size_t b = 0; b < m.pad.size(); ++b) n += m.pad[b] != Mapping::standard().pad[b] || m.key[b] != Mapping::standard().key[b];
        return n ? std::to_string(n) + tr(n == 1 ? " trocado" : " trocados", n == 1 ? " changed" : " changed") : std::string(tr("padrão", "default"));
    };
    for (const Core& core : app.library.cores()) {
        const std::string name = core_name(core.id), id = core.id;
        Option o = half({Option::Submenu, name, name, "", "", nullptr, nullptr, [id, changed](App& app) { return changed(app, id); },
                         [](App&) { return std::vector<Option>{}; }, kChip});
        o = own(o, button_map(id));
        if (!core.systems.empty()) o.ink = rgb(core.systems.front()->color);
        o.art = core.id;
        page.push_back(o);
    }
    for (const Emulator& e : emulators()) {
        const bool guide = std::string_view(e.id) == "rpcs3_standalone";
        if ((!guide && !emulator_pads(e)) || emulator_program(e).empty()) continue;
        const std::string id = e.id;
        Option o = half({Option::Submenu, e.name, e.name, "", "", nullptr, nullptr, [id, changed, guide](App& app) {
                             return guide ? std::string(tr("guia", "guide")) : changed(app, id);
                         },
                         [](App&) { return std::vector<Option>{}; }, kChip});
        o = own(o, button_map(id, guide));
        o.ink = emulator_color(e), o.art = e.mark;
        page.push_back(o);
    }
    return page;
}

// The first option is always the next step: check, download or restart. If there is no package for
// this system (Android, source builds), it opens the release page.
std::vector<Option> updates_page(App& app) {
    const Updates& u = app.updates;
    const std::string name = "catui " + (u.newer ? u.newer->version : std::string(kVersion));
    const auto megabytes = [](double bytes) { return std::to_string(int(std::lround(bytes / (1 << 20)))); };
    const bool none = u.newer && !u.ready && u.newer->url.empty();
    Option card{Option::Card, name, name, "a versão deste computador", "the version of this computer"};
    if (u.coming()) card.about_pt = "baixando do github", card.about_en = "downloading from github";
    else if (u.ready) card.about_pt = "baixado: falta só reiniciar", card.about_en = "downloaded: only a restart is missing";
    else if (none) card.about_pt = "saiu: a página dela diz como atualizar", card.about_en = "it is out: its page says how to update";
    else if (u.newer) card.about_pt = "saiu uma versão nova", card.about_en = "a new version is out";
    card.icon = mask::import, card.ink = u.newer ? notice_color(NoticeKind::Update) : 0;
    card.chips = {u.newer ? tr("você tem a ", "you have ") + std::string(kVersion) : "build " + std::to_string(kBuild), system_info().arch};
    if (u.newer && u.newer->size) card.chips.push_back(megabytes(double(u.newer->size)) + " MB");
    if (u.coming()) {
        card.progress = u.progress;
        card.doing = u.placing() ? tr("conferindo...", "checking...") : megabytes(double(u.newer->size) * double(u.progress)) + " / " + megabytes(double(u.newer->size)) + " MB";
    }
    Option next{Option::Action, "procurar agora", "look now", "uma versão nova do catui", "a new version of catui", nullptr,
                [](App& app, int way) {
                    if (!way) app.updates.look(true);
                },
                [](App& app) { return std::string(app.updates.looking() ? tr("procurando...", "looking...") : ""); }, nullptr, kGlobe};
    next.again = [](App& app) { return app.updates.looking(); };
    if (u.coming()) {
        next = {Option::Action, "baixando a nova versão", "downloading the new version", "dá pra cancelar, nada muda", "you can cancel it, nothing changes", nullptr,
                [](App& app, int way) {
                    if (!way) app.updates.cancel();
                },
                nullptr, nullptr, mask::import};
        next.button = {mask::stop, "cancelar", "cancel"};
    } else if (u.ready) {
        next = {Option::Action, "pronta para instalar", "ready to install", "o catui fecha, se atualiza e abre de novo", "catui closes, updates and opens again", nullptr,
                [](App& app, int way) {
                    if (way) return;
                    if (app.open_game()) return app.alert(tr("feche o jogo antes", "close the game first"));
                    const Profile* me = app.profiles.active();
                    for (const Profile& p : app.profiles.all())
                        if ((!me || p.id != me->id) && app.plays_elsewhere(p.id)) return app.alert(tr("feche a outra janela do catui antes", "close the other window of catui first"));
                    if (app.updates.restart()) app.quit = true;
                },
                nullptr, nullptr, kPlay};
        next.button = {kAgain[0], "reiniciar", "restart"};
    } else if (none) {
        next = {Option::Action, "abrir a página", "open its page", "no github, com o que mudou", "on github, with what changed", nullptr,
                [](App& app, int way) {
                    if (!way && app.updates.newer) open_in_system(app.updates.newer->page);
                },
                nullptr, nullptr, kGlobe};
    } else if (u.newer) {
        next = {Option::Action, "atualizar para a " + u.newer->version, "update to " + u.newer->version, "você continua usando enquanto vem", "you go on using it while it comes", nullptr,
                [](App& app, int way) {
                    if (!way) app.updates.bring();
                },
                nullptr, nullptr, mask::import};
        next.button = {kDown, "baixar", "download"};
    }
    std::vector<Option> page{card, next,
                             {Option::Toggle, "procurar sozinho", "look by itself", "e avisar quando sair uma versão nova", "and say when a new version is out",
                              [](App& app) { return app.settings.updates ? 1.f : 0.f; }, [](App& app, int) { app.settings.updates = !app.settings.updates, save(app); }, nullptr, nullptr, kBell}};
    if (u.newer && !none)
        page.push_back({Option::Action, "o que mudou", "what changed", "a página dela, no github", "its page, on github", nullptr,
                        [](App& app, int way) {
                            if (!way && app.updates.newer) open_in_system(app.updates.newer->page);
                        },
                        nullptr, nullptr, kGlobe});
    return page;
}

std::vector<Option> system_page(App& app) {
    const auto none = [](App&) { return std::vector<Option>{}; };
    std::vector<Option> page{
        {Option::Action, "loja", "store", "cores e emuladores para baixar", "cores and emulators to download", nullptr,
         [](App& app, int way) {
             if (!way) app.mixer.sfx("ok"), app.show(make_store(app));
         },
         nullptr, nullptr, kStore},
        {Option::Action, "arquivos", "files", "suas pastas, o pendrive e o que baixou", "your folders, usb drives and downloads", nullptr,
         [](App& app, int way) {
             if (!way) app.mixer.sfx("ok"), app.show(make_files(app));
         },
         nullptr, nullptr, mask::folder},
        {Option::Toggle, "seletor de arquivos externo", "external file picker", "escolher arquivos e pastas na janela do sistema", "choose files and folders in the window of the system",
         [](App& app) { return app.settings.system_picker ? 1.f : 0.f; }, [](App& app, int) { app.settings.system_picker = !app.settings.system_picker, save(app); }, nullptr, nullptr, mask::import},
        {Option::Submenu, "integrações", "integrations", "contas, mídias e serviços conectados", "accounts, media and connected services", nullptr, nullptr, nullptr, integrations, kPlug},
        {Option::Submenu, "atualizações", "updates", "uma versão nova do catui", "a new version of catui", nullptr, nullptr,
         [](App& app) {
             const Updates& u = app.updates;
             return u.coming() ? tr("baixando ", "downloading ") + std::to_string(int(std::lround(u.progress * 100))) + "%" : u.newer ? u.newer->version + (u.ready ? tr(" pronta", " ready") : tr(" disponível", " available")) : std::string(kVersion);
         }, updates_page, mask::import}};
    if (launcher::supported())
        page.push_back({Option::Toggle, "tela inicial do aparelho", "home screen of the device", "abre ao ligar e no botão home; os apps ficam na dock",
                        "opens at startup and with the home button; your apps on the dock", [](App&) { return launcher::on() ? 1.f : 0.f; },
                        [](App& app, int) {
                            // Android may restart CATui when it becomes the home screen.
                            app.rest(), launcher::turn(!launcher::on());
                        },
                        nullptr, nullptr, kMonitor});
    page.push_back(app.account.in() ? header("sua conta", "your account") : header("convidado", "guest"));
    if (!app.account.in())
        page.push_back(own({Option::Submenu, "entrar ou criar conta", "sign in or make an account", "seus amigos e seu nível em qualquer pc", "your friends and your level on any pc", nullptr, nullptr, nullptr, none, mask::people}, account_page(AccountPage::Of::Guest)));
    else {
        page.push_back(own({Option::Submenu, app.account.password ? "mudar senha" : "criar uma senha", app.account.password ? "change password" : "make a password", "a senha da sua conta", "the password of your account", nullptr, nullptr,
                            [](App& app) { return handle_text(app.account.name); }, none, mask::key}, account_page(AccountPage::Of::Password)));
        const bool tied = app.account.discord;
        page.push_back(own({Option::Submenu, tied ? "desvincular o discord" : "vincular o discord", tied ? "unlink discord" : "link discord", tied ? "ele entra na sua conta" : "entre na conta por ele também", tied ? "it signs in to your account" : "sign in with it too",
                            nullptr, nullptr, nullptr, none, mask::discord}, account_page(AccountPage::Of::Discord)));
        page.push_back(red(own({Option::Submenu, "apagar conta", "delete account", "para sempre: o nome, os amigos, o nível e os saves na nuvem", "for good: its name, friends, level and saves in the cloud", nullptr, nullptr, nullptr, none, mask::trash}, account_page(AccountPage::Of::Delete))));
    }
    page.push_back(header("neste aparelho", "on this device"));
    page.push_back(app.account.in() ? Option{Option::Session, "perfil atual", "current profile"} : Option{Option::Session, "jogando como convidado", "playing as a guest"});
    // A guest has nothing anywhere else, so for them it's gone for good.
    page.push_back(app.account.in() ? asks({Option::Action, "remover perfil deste aparelho", "remove profile from this device", "a sua conta continua: é só entrar de novo", "your account stays: just sign in again", nullptr, nullptr, nullptr, nullptr, mask::person_off})
                                    : red(asks({Option::Action, "apagar perfil", "delete profile", "para sempre: os saves, a home e o visual dele", "for good: its saves, home and look", nullptr, nullptr, nullptr, nullptr, mask::trash})));
    return page;
}

const std::vector<Part>& parts() {
    static const std::vector<Part> all = {
        {"interface", "interface", "aparência e navegação", "appearance and navigation", kInterface, rgb(0x3b82f6),
         {header("aparência", "appearance"),
          {Option::Submenu, "catui customs", "catui customs", "deixe o catui do seu jeito", "make catui truly yours", nullptr, nullptr, nullptr, customs, kPalette},
          {Option::Submenu, "bolha do foco", "focus bubble", "o nome do que está em foco, na home", "the name of what is in focus, on the home", nullptr, nullptr,
           [](App& app) { return std::string(app.settings.bubble_on ? tr("ligada", "on") : tr("desligada", "off")); }, focus_bubble, kBubble},
          {Option::Submenu, "bolha do jogador", "player bubble", "seu status, e você nos jogos", "your status, and you in the games", nullptr, nullptr,
           [](App& app) { return std::string(status_name(app.settings.status)); }, player_bubble, kBubble},
          {Option::Choice, "escala da interface", "interface scale", "o tamanho de tudo, para telas pequenas ou longe", "the size of everything, for screens that are small or far away", nullptr,
           [](App& app, int way) {
               const std::vector<int>& all = interface_scales();
               const int n = int(all.size()), at = int(std::find(all.begin(), all.end(), app.settings.scale) - all.begin());
               app.settings.scale = all[size_t((at + (way < 0 ? n - 1 : 1)) % n)], save(app);
           },
           [](App& app) { return std::to_string(app.settings.scale) + "%"; }, nullptr, kScale},
          {Option::Choice, "tamanho da dock", "dock size", "os ícones do menu que abre embaixo", "the icons of the menu that opens at the bottom", nullptr,
           [](App& app, int way) {
               const int n = int(dock_sizes().size());
               app.settings.dock = (app.settings.dock + (way < 0 ? n - 1 : 1)) % n, save(app);
           },
           [](App& app) { return std::string(tr(dock_sizes()[size_t(app.settings.dock)].pt, dock_sizes()[size_t(app.settings.dock)].en)); }, nullptr, kDock},
          header("geral", "general"),
          {Option::Toggle, "tela cheia", "fullscreen", "usar a tela inteira para o catui", "use the entire display for catui",
           [](App& app) { return app.settings.fullscreen ? 1.f : 0.f; }, [](App& app, int) { app.settings.fullscreen = !app.settings.fullscreen, save(app); }, nullptr, nullptr, kMonitor},
          {Option::Toggle, "teclado na tela", "on-screen keyboard", "para digitar com o controle ou o dedo",
           "to type with a pad or a finger", [](App& app) { return app.settings.screen_keyboard ? 1.f : 0.f; },
           [](App& app, int) { app.settings.screen_keyboard = !app.settings.screen_keyboard, save(app); }, nullptr, nullptr, kKeys},
          only_if(haptics::supported(), {Option::Choice, "vibração ao tocar", "touch vibration", "sinta os botões nos dedos", "feel the buttons under your fingers", nullptr,
                                         [](App& app, int way) { app.settings.vibration = (app.settings.vibration + (way < 0 ? 3 : 1)) % 4, save(app); },
                                         [](App& app) {
                                             static const char* const kStrength[4][2] = {{"desligada", "off"}, {"leve", "light"}, {"média", "medium"}, {"forte", "strong"}};
                                             const auto& now = kStrength[app.settings.vibration];
                                             return std::string(tr(now[0], now[1]));
                                         }, nullptr, kVibration}),
          beside({Option::Submenu, "estatísticas", "performance stats", "fps, placa de vídeo, processador e memória sobre o jogo", "fps, graphics card, processor and memory over the game", nullptr, nullptr,
                  [](App& app) { return std::string(app.settings.stats.on ? tr("ligadas", "on") : tr("desligadas", "off")); }, performance_stats, kGauge},
                 draw_stats_preview),
          {Option::Submenu, "acessibilidade", "accessibility", "o que ajuda a ver e a usar o catui", "what helps to see and use catui", nullptr, nullptr,
           nullptr, accessibility, kAccess},
          {Option::Toggle, "interface leve", "low end interface", "sem animações nem efeitos, para hardwares fracos", "no animations nor effects, for weak hardware",
           [](App& app) { return app.settings.low_end ? 1.f : 0.f; }, [](App& app, int) { app.settings.low_end = !app.settings.low_end, app.wear_look(), save(app); }, nullptr, nullptr, kLeaf},
          header("avisos", "notices"),
          {Option::Choice, "notificações", "notifications", "o canto onde os avisos aparecem", "the corner where the messages pop up", nullptr,
           [](App& app, int way) { app.settings.notice_corner = (app.settings.notice_corner + (way < 0 ? int(Corner::Count) - 1 : 1)) % int(Corner::Count), save(app); },
           [](App& app) { return std::string(corner_name(app.settings.notice_corner)); }, nullptr, kBell},
          soon({Option::Toggle, "aviso de shaders", "shader compilation popup", "um aviso enquanto os shaders do jogo compilam",
                "a notice while the shaders of the game compile", [](App&) { return 0.f; }, nullptr, nullptr, nullptr, kBell}),
          header("avançado", "advanced"),
          soon({Option::Toggle, "ajustes avançados", "advanced settings", "mostrar as opções para quem sabe", "show the options for those who know",
                [](App&) { return 0.f; }, nullptr, nullptr, nullptr, kSliders}),
          soon({Option::Toggle, "console de debug", "show debug console", "o que acontece por dentro", "what happens inside", [](App&) { return 0.f; }, nullptr, nullptr, nullptr, kChip})}},
        {"emulação", "emulation", "cores, emuladores e opções", "cores, emulators and options", kChip, rgb(0xf59e0b), {}, false, emulation},
        {"controles", "controls", "botões e entradas", "map buttons and inputs", kPad, rgb(0x8b5cf6), {}, false, controls},
        {"áudio", "audio", "volume do jogo e da interface", "game and interface volume", kSpeaker, rgb(0x22a55a),
         {level("volume", "volume", "de tudo: o jogo e a interface", "of everything: the game and the interface", &Settings::volume),
          header("separado", "apart"),
          level("interface", "interface", "os sons dos botões", "the sounds of the buttons", &Settings::interface_volume),
          level("música", "music", "a música da interface", "the music of the interface", &Settings::music_volume),
          level("sons dos jogos", "game sounds", "em foco na biblioteca e ao abrir um", "in focus in the library and as one opens",
                &Settings::games_volume)}},
        {"saves", "saves", "saves automáticos e histórico", "auto-saves and save history", kSave, rgb(0x14a89a),
         {{Option::Action, "biblioteca de saves", "save library", "os saves de todos os jogos, em 3d", "the saves of every game, in 3d", nullptr,
           [](App& app, int way) {
               if (!way) app.mixer.sfx("ok"), app.show(make_saves(app));
           },
           nullptr, nullptr, kSave},
          {Option::Toggle, "saves na nuvem", "cloud saves", "os mesmos saves em todos os seus aparelhos, na sua conta", "the same saves on all of your devices, in your account",
           [](App& app) { return app.account.in() && app.settings.cloud_saves ? 1.f : 0.f; },
           [](App& app, int) {
               if (!app.account.in()) return app.alert(tr("precisa de uma conta: entre em ajustes > sistema", "it takes an account: sign in at settings > system"));
               app.settings.cloud_saves = !app.settings.cloud_saves, save(app), app.cloud_saves.look_again();
           },
           [](App& app) {
               const uint64_t most = app.cloud_saves.most();
               return most ? std::to_string((app.cloud_saves.used() + (1 << 20) - 1) >> 20) + "/" + std::to_string(most >> 20) + " mb" : std::string();
           }, nullptr, kSave},
          soon({Option::Slider, "máximo de auto-saves", "max auto-saves", "quantos ficam guardados", "how many are kept", [](App&) { return 0.2f; },
                nullptr, [](App&) { return std::string("5"); }, nullptr, kSave}),
          soon({Option::Choice, "intervalo do auto-save", "auto-save interval", "de quanto em quanto tempo", "how often", nullptr, nullptr,
                [](App&) { return std::string(tr("5 min", "5 mins")); }, nullptr, kSave})}},
        {"sistema", "system", "contas e serviços", "accounts and services", kSliders, rgb(0x0ea5e9),
         {}, false, system_page},
        {"sobre", "about", "versão e detalhes do projeto", "version and project details", kInfo, rgb(0x64748b), {}, true},
    };
    return all;
}

constexpr int kTop = 62, kSide = 152, kPartPitch = 44, kRow = 36, kLowRow = 26, kTile = 44, kHeaderPitch = 20, kCardPitch = 90, kGap = 8, kApart = 6, kBeside = 152, kSeenW = 40;
constexpr float kRoll = 44;  // Pixels per wheel step.

// Regular rows are grouped in a shared box. Tiles, cards and the profile have their own.
bool in_group(const Option& o) { return !o.half && o.kind != Option::Header && o.kind != Option::Card && o.kind != Option::Pad && o.kind != Option::Session; }

// Height of an option, including the gap below. card is the current height of the controller card,
// which can expand.
int height_of(const Option& o, int card = kCardPitch) {
    if (o.kind == Option::Header) return kHeaderPitch;
    if (o.kind == Option::Card || o.kind == Option::Pad) return card;
    return !in_group(o) ? kTile : o.about_pt.empty() ? kLowRow : kRow;
}

// Position of an option. column is -1 for the full width, or 0 and 1 for each half. The last one
// marks the end of the list.
struct Place {
    int y = 0, column = -1;
};
// Halves are stacked on narrow screens.
std::vector<Place> places(const std::vector<Option>& options, int width, int card = kCardPitch) {
    std::vector<Place> at;
    int y = 0;
    bool open = false;
    const bool two = width >= 300;
    for (size_t i = 0; i < options.size(); ++i) {
        const Option& o = options[i];
        const bool half = o.half && two;
        if (half && open) at.push_back({at.back().y, 1}), open = false;
        else at.push_back({y, half ? 0 : -1}), y += height_of(o, card), open = half;
        if (in_group(o) && (i + 1 == options.size() || !in_group(options[i + 1]))) y += kApart;
    }
    at.push_back({y, -1});
    return at;
}

class SettingsScreen final : public Screen {
public:
    const char* name() const override { return "settings"; }
    // Opens a section and option by their English names, to return from another screen.
    void open_at(App& app, std::string_view part, std::string_view option) {
        const std::vector<Part>& all = parts();
        for (int i = 0; i < int(all.size()); ++i) {
            if (part != all[size_t(i)].en) continue;
            choose_part(app, i, false);
            part_y_ = float(part_ * kPartPitch), page_time_ = kTurn;  // Skip the animations.
            const std::vector<Option> options = options_of(app, all[size_t(i)]);
            for (int o = 0; o < int(options.size()); ++o)
                if (option == options[size_t(o)].en && options[size_t(o)].chosen()) {
                    option_ = o, inside_ = true;
                    if (options[size_t(o)].kind != Option::Submenu) return;
                    own_ = options[size_t(o)].own, path_.push_back(o);
                    option_ = own_ ? 0 : std::max(0, first(options[size_t(o)].page(app)));
                    return own_ ? own_->start(app) : void();
                }
            for (int o = 0; o < int(options.size()); ++o) {  // Inside one of its pages.
                if (!options[size_t(o)].page) continue;
                const std::vector<Option> inside = options[size_t(o)].page(app);
                const auto it = std::find_if(inside.begin(), inside.end(), [&](const Option& one) { return option == one.en && one.page; });
                if (it == inside.end()) continue;
                path_ = {o, int(it - inside.begin())}, inside_ = true;
                return void(option_ = std::max(0, first(it->page(app))));
            }
            return;
        }
    }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool typing() const override { return editing_ || (own_ && own_->typing()); }
    bool busy() const override { return pad_shown_ || languages_open_ || (own_ && (own_->takes_x() || own_->captures())) || ask_.is_open(); }
    int language_width(App& app) const {
        return 12 + 13 + 6 + Canvas::text_width(tr("PT", "EN")) + 6 + Canvas::text_width(tr("português", "english")) + 8 + key_width(app, Act::Edit) + 8;
    }

    bool goes_back() const override { return inside() || busy() || editing_ || pad_.testing(); }

    void act(App& app, Act a) override {
        if (leaving_ >= 0) return;
        list_rolled_ = false;
        if (ask_.act(app, a)) return;
        if (languages_open_) return act_languages(app, a);
        if (editing_) return act_field(app, a);
        if (pad_.testing()) return pad_.act(app, a);
        if (own_ && own_->captures()) return with_own(app, a);
        if (a == Act::Notices && shows_pad(app)) return pad_.start(app);
        const std::vector<Part>& all = parts();
        if (a == Act::Menu) return app.dock.open(app);
        if (a == Act::Notices || a == Act::Edit)  // Shortcuts of the focused row.
            if (const auto o = focused(app))
                if (const auto& does = a == Act::Edit ? o->undo : o->listen) return changed_ = 0, does(app);
        // Edit opens the language list from anywhere.
        if (a == Act::Edit && !(own_ && own_->takes_edit())) {
            languages_open_ = true, languages_in_ = {};
            for (int k = 0; k < int(languages().size()); ++k)
                if (!languages()[size_t(k)].soon && languages()[size_t(k)].portuguese == app.settings.portuguese) language_at_ = k;
            language_lit_ = float(language_at_);
            return app.mixer.sfx("open");
        }
        if ((a == Act::PrevPage || a == Act::NextPage) && !(own_ && own_->takes_pages())) return;
        if (!inside()) {
            if (a == Act::Back) return;
            if (a == Act::Up || a == Act::Down) {
                const int to = std::clamp(part_ + (a == Act::Down ? 1 : -1), 0, int(all.size()) - 1);
                if (to != part_) choose_part(app, to, false), app.mixer.sfx("nav");
            } else if ((a == Act::Ok || a == Act::Right) && (first(page(app)) >= 0 || all[size_t(part_)].about)) {
                choose_part(app, part_, true), app.mixer.sfx("ok");
            }
            return;
        }
        if (visuals_) {
            // Leaves from any part, without going through the rest.
            const LookPicker::Went went = a == Act::Notices ? LookPicker::Went::Done : picker_.act(app, a);
            if (went == LookPicker::Went::Changed) save(app);
            else if (went == LookPicker::Went::Done || went == LookPicker::Went::Back) {
                gone_ = trail(app).back(), visuals_ = false, option_ = path_.back(), path_.pop_back(), turn_page(-1, true);
                app.mixer.sfx(went == LookPicker::Went::Done ? "ok" : "back");
            }
            return;
        }
        if (own_) return with_own(app, a);
        if (a == Act::Back) {
            if (path_.empty()) inside_ = false;
            else gone_ = trail(app).back(), option_ = path_.back(), path_.pop_back(), turn_page(-1, true);
            return app.mixer.sfx("back");
        }
        if (parts()[size_t(part_)].about) {
            if (a != Act::Up && a != Act::Down) return;
            const float to = std::clamp(list_to_ + (a == Act::Down ? 1.f : -1.f) * kRoll, 0.f, float(list_most_));
            if (to != list_to_) list_to_ = to, app.mixer.sfx("nav");
            return;
        }
        const std::vector<Option> options = page(app);
        if (option_ < 0 || option_ >= int(options.size())) return;
        const Option& o = options[size_t(option_)];
        if (a != Act::Ok) armed_ = false;
        const std::vector<Place> at = places(options, list_w_);
        if (a == Act::Up || a == Act::Down) {  // In a grid, stay in the same column if possible.
            const int way = a == Act::Down ? 1 : -1;
            int to = -1;
            for (int i = option_ + way; i >= 0 && i < int(options.size()) && to < 0; i += way)
                if (options[size_t(i)].chosen() && at[size_t(i)].y != at[size_t(option_)].y) to = i;
            if (to < 0) return;
            for (int i = 0; i < int(options.size()); ++i)
                if (at[size_t(i)].y == at[size_t(to)].y && options[size_t(i)].chosen() &&
                    (at[size_t(i)].column == at[size_t(option_)].column || (at[size_t(option_)].column < 0 && at[size_t(i)].column <= 0)))
                    to = i;
            return option_ = to, chosen_ = 0, app.mixer.sfx("nav");
        }
        if (at[size_t(option_)].column >= 0 && (a == Act::Left || a == Act::Right)) {
            const int to = option_ + (a == Act::Right ? 1 : -1);
            if (to >= 0 && to < int(options.size()) && at[size_t(to)].column >= 0 && at[size_t(to)].y == at[size_t(option_)].y)
                option_ = to, chosen_ = 0, app.mixer.sfx("nav");
            return;
        }
        if (a != Act::Ok && a != Act::Left && a != Act::Right) return;
        if (o.soon) return app.mixer.sfx("back"), app.alert(tr("isso ainda não existe", "this does not exist yet"));
        if (o.kind == Option::Session) {
            if (a == Act::Ok) leaving_ = 0, app.mixer.sfx("back");
            return;
        }
        if (o.asks) return a == Act::Ok ? ask_delete(app) : void();
        if (o.kind == Option::Field) {
            if (a == Act::Ok)
                editing_ = true, entry_.start(o.text(app), int(kLongestField), false), o.shown == Option::Shown::Never ? entry_.hide(false) : void(), entry_name_ = tr(o.pt.c_str(), o.en.c_str()), entry_since_ = 0,
                app.input.typed.clear(), changed_ = 0, app.mixer.sfx("ok");
            return;
        }
        if (o.kind == Option::Submenu && (a == Act::Ok || a == Act::Right)) {
            visuals_ = o.visuals, own_ = o.own;
            const int at = visuals_ || own_ ? 0 : std::max(0, first(o.page(app)));
            path_.push_back(option_), option_ = at, chosen_ = 0, turn_page(1, true);
            if (visuals_) picker_.start();
            if (own_) own_->start(app);
            return app.mixer.sfx("ok");
        }
        if (!o.change || ((o.kind == Option::Action || o.kind == Option::Session) && a != Act::Ok)) return;
        if (o.danger && !armed_) {
            armed_ = true, changed_ = 0;
            return app.mixer.sfx("nav");
        }
        armed_ = false;
        if (o.answer) waiting_ = o.answer;
        if (o.leaves) {
            gone_ = trail(app).back();
            o.change(app, 0);
            option_ = path_.empty() ? 0 : path_.back();
            if (!path_.empty()) path_.pop_back();
            const std::vector<Option> now = page(app);
            if (option_ >= int(now.size()) || !now[size_t(option_)].chosen()) option_ = std::max(0, first(now));
            return turn_page(-1, true), app.mixer.sfx("back");
        }
        o.change(app, a == Act::Ok ? 0 : a == Act::Right ? 1 : -1);
        changed_ = 0, changed_way_ = a == Act::Left ? -1 : 1;
        // The list may be shorter now.
        if (const std::vector<Option> now = page(app); !now.empty()) {
            option_ = std::min(option_, int(now.size()) - 1);
            while (option_ > 0 && !now[size_t(option_)].chosen()) --option_;
        }
        app.mixer.sfx(a == Act::Ok ? "ok" : "nav");
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        languages_in_.update(app.look, dt);
        languages_out_ = std::clamp(languages_out_ + float(dt) / (languages_open_ ? 0.22f : -0.16f), 0.f, 1.f);
        language_lit_ = follow(language_lit_, float(language_at_), dt, 22);
        if (leaving_ >= 0 && (leaving_ += float(dt)) >= kLeaving && !left_) {
            left_ = true;
            if (deleting_) app.remove_profile();
            app.show(app.profiles.empty() ? make_welcome(app, true) : make_profiles(app));
            return;
        }
        if (ask_.update(app, dt)) deleting_ = true, leaving_ = 0, app.mixer.sfx("back");
        held_ = chosen_ <= 0 ? 0.f : held_ + float(dt);
        chosen_ = std::min(1.f, chosen_ + float(dt) * 6);
        read_boxes(app);
        {
            const bool shown = boxes_to_read_.empty() && (shelf_strip_.empty() || boxes_.size() == strip_n_);
            shelf_alpha_ = still() ? (shown ? 1.f : 0.f) : std::clamp(shelf_alpha_ + float(dt) / (shown ? 0.4f : -0.2f), 0.f, 1.f);
        }
        if (inside() && !visuals_ && !own_)
            for (const Option& o : page(app))
                if (o.kind == Option::Card) {
                    // Don't animate it when it's shown for the first time.
                    if (!card_turn_.count(o.en)) card_turn_[o.en] = {o.progress >= 0, 1, std::max(0.f, o.progress)};
                    CardTurn& turn = card_turn_[o.en];
                    if ((o.progress >= 0) != turn.working) turn.working = o.progress >= 0, turn.since = 0;
                    turn.since += float(dt);
                    if (o.progress >= 0) turn.shown = follow(turn.shown, o.progress, dt, 6);
                }
        if (editing_) entry_.update(app, dt), entry_since_ += float(dt);
        page_time_ += float(dt), changed_ += float(dt);
        if (!own_ || !own_->takes_files()) {
            if (std::string file = take_chosen_file(); !file.empty()) {
                if (waiting_) std::exchange(waiting_, nullptr)(app, file);
                else import(app, file);
            }
            if (!app.input.dropped.empty()) {
                const std::string file = std::exchange(app.input.dropped, {});
                if (!taken(app, file)) import(app, file);
            }
        }
        if (inside() && !visuals_ && !own_ && !parts()[size_t(part_)].about) {
            const std::vector<Option> options = page(app);
            if (!options.empty()) {
                const std::vector<Place> all = places(options, list_w_, card(options));
                const int i = std::clamp(option_, 0, int(options.size()) - 1);
                const Place at = all[size_t(i)];
                const int w = (list_w_ - kGap) / 2, high = height_of(options[size_t(i)], card(options)) + (in_group(options[size_t(i)]) ? kApart : 0);
                focus_to_ = at.y, focus_x_to_ = at.column == 1 ? list_w_ - w : 0, focus_w_to_ = at.column < 0 ? list_w_ : w, focus_h_to_ = high;
                const bool stays = app.spots.leads() && !pad_.testing();
                const int to = stays ? std::clamp(int(std::lround(list_scroll_)), at.y + high - list_h_, std::max(at.y, at.y + high - list_h_)) : at.y - (list_h_ - high) / 2;
                if (!list_rolled_) list_to_ = float(std::clamp(to, 0, std::max(0, all.back().y - 6 - list_h_)));
                if ((i == first(options) && !stays) || pad_.testing()) list_to_ = 0;
            }
            if (focus_snap_) {  // New page, so skip the animations.
                focus_y_ = float(focus_to_), focus_x_ = float(focus_x_to_), focus_w_ = float(focus_w_to_), focus_h_ = float(focus_h_to_), focus_snap_ = false;
                list_scroll_ = list_to_;
            }
        } else if (parts()[size_t(part_)].about) {
            list_to_ = std::min(list_to_, float(list_most_));
        } else if (!inside() && !list_rolled_) {
            list_to_ = 0;
        }
        if (list_rolled_) list_to_ = std::min(list_to_, float(list_most_));
        focus_y_ = follow(focus_y_, float(focus_to_), dt, 22);
        focus_x_ = follow(focus_x_, float(focus_x_to_), dt, 22), focus_w_ = follow(focus_w_, float(focus_w_to_), dt, 22);
        focus_h_ = follow(focus_h_, float(focus_h_to_), dt, 22);
        part_y_ = follow(part_y_, float(part_ * kPartPitch), dt, 22);
        {
            const std::vector<std::string> steps = trail(app);
            int x = 0;
            for (size_t i = 0; i + 1 < steps.size(); ++i) x += Canvas::text_width(steps[i] + kBetween);
            const int w = Canvas::text_width(steps.back());
            if (mark_w_ <= 0) mark_x_ = float(x), mark_w_ = float(w);
            mark_x_ = follow(mark_x_, float(x), dt, 18), mark_w_ = follow(mark_w_, float(w), dt, 18);
        }
        side_lit_ = follow(side_lit_, inside() ? 0.45f : 1.f, dt, 14);
        content_lit_ = follow(content_lit_, inside() ? 1.f : 0.5f, dt, 14);
        if (visuals_) picker_.update(dt);
        if (own_) own_->update(app, dt);
        if (own_ && own_->done()) leave_own(app);
        pad_.update(app, dt);
        pad_shown_ = shows_pad(app);
        side_scroll_ = follow(side_scroll_, side_to_, dt, 16);
        list_scroll_ = follow(list_scroll_, list_to_, dt, 16);
    }

    void draw(App& app, Canvas& c) override {
        draw_pattern(app, c);

        const bool narrow = c.w() < 480;
        const int top = narrow ? 92 : kTop;
        entrance_.piece(c, {0, 0, c.w(), top - 4}, turn::player, [&](Canvas& on) { draw_title(app, on, narrow); });

        const int bottom = c.h() - 12;
        const int under = hints_height(app) + 6;  // hints and a gap
        const Rect whole{16, top, c.w() - 32, bottom - top - under};
        const Rect side = narrow ? whole : Rect{16, top, kSide, bottom - top};
        app.spots.roll(c, c.bounds(), nullptr);  // Ignore the wheel outside of both lists.
        const Rect body = narrow ? whole : Rect{side.right() + 12, top, c.w() - 16 - side.right() - 12, bottom - top - under};
        if (!narrow || !inside()) entrance_.piece(c, side.grown(14), turn::panel, [&](Canvas& on) { draw_parts(app, on, side); });
        if (!narrow || inside()) entrance_.piece(c, body.grown(14), turn::clock, [&](Canvas& on) { draw_body(app, on, body); });

        const int box_w = std::min(kTypingW, c.w() - 20), box_h = std::min(kTypingH, c.h() - 60);
        const Rect box{(c.w() - box_w) / 2, (c.h() - box_h) / 2 - 10, box_w, box_h};
        if (editing_ || pad_.testing()) app.spots.over(c, editing_ && app.settings.screen_keyboard ? box : Rect{});

        std::vector<Hint> hints;
        if (!visuals_ || !picker_.last()) hints.push_back({Act::Ok, visuals_ ? tr("próxima", "next") : tr("escolher", "select")});
        if (visuals_) hints.push_back({Act::Notices, tr("finalizar", "finish")});
        if (inside()) hints.push_back({Act::Back, tr("voltar", "back")});
        if (editing_) hints = entry_.hints(app, tr("cancelar", "cancel"));
        if (own_) hints = own_->hints(app);
        if (const auto o = focused(app); o && !editing_ && (o->listen || o->undo || o->takes) && o->kind == Option::Action) {
            hints = {{Act::Ok, tr("trocar", "change")}};
            if (o->listen) hints.push_back({Act::Notices, tr("ouvir", "listen")});
            if (o->undo) hints.push_back({Act::Edit, tr("tirar o meu", "take mine away")});
            hints.push_back({Act::Back, tr("voltar", "back")});
        }
        const Rect foot{body.x, bottom - hints_height(app), body.w, hints_height(app)};
        entrance_.piece(c, foot.grown(14), turn::actions, [&](Canvas& on) { draw_panel(app, on, foot), draw_foot(app, on, hints, foot, !editing_ && !pad_.testing() && !(own_ && own_->captures())); });
        if (editing_ && app.settings.screen_keyboard) {
            draw_panel(app, c, box, true);
            entry_.draw(app, c, box.grown(-12), entry_name_.c_str(), app.input.without_keys() ? tr("digite ou cole", "type or paste") : tr("cole com ctrl+v ou digite", "paste with ctrl+v or type"), entry_since_);
        }
        if (languages_open_ || languages_out_ > 0) draw_languages(app, c);
        draw_asking(app, c);
        if (own_) own_->draw_over(app, c);
        draw_opening(app, c, entrance_.time());
        if (leaving_ >= 0) {
            const float k = std::min(1.f, leaving_ / kLeaving), e = k * k * (3 - 2 * k);
            c.flatten();
            const Image whole = c.image();
            c.clear(theme_colors(true, tints().front().id).back);
            c.stretch(whole, c.bounds(), 1 - 0.06f * e, 1 - 0.06f * e, 0, 1 - e);
        }
    }

private:
    static constexpr size_t kLongestField = 256;
    // Loads up to 12 box art images for the background of a service card, using the image loader,
    // one at a time.
    void read_boxes(App& app) {
        if (!inside() || visuals_ || own_) return;
        const std::vector<Option> options = page(app);
        const auto card = std::find_if(options.begin(), options.end(), [](const Option& o) { return o.showcase; });
        if (card == options.end()) return;
        if (card->shelf != boxes_of_)
            boxes_of_ = card->shelf, boxes_.clear(), boxes_seen_.clear(), boxes_to_read_.clear(), boxes_have_ = -1, shelf_strip_ = {}, box_waited_ = 0;
        const bool launchbox = boxes_of_ == "launchbox", steam = boxes_of_ == "steam";
        if (const int have = steam ? int(app.steam.changes()) : (launchbox ? app.library.launchbox() : app.library.media()).have; have != boxes_have_) {
            boxes_have_ = have;
            std::error_code ec;
            for (const SteamGame& g : app.steam.games()) {
                if (!steam || boxes_seen_.size() >= 12) break;
                const fs::path& box = g.cover;
                if (!box.empty() && boxes_seen_.insert(box.string()).second) boxes_to_read_.push_back(box), app.art.ahead(box);
            }
            for (const Game& g : app.library.games()) {
                if (steam || boxes_seen_.size() >= 12) break;
                fs::path box = g.media_dir() / kMediaThumb;
                if (launchbox) {
                    const std::vector<fs::path> art = art_of(g);
                    const auto it = std::find_if(art.begin(), art.end(), [](const fs::path& p) { return p.filename().string().starts_with(kLaunchBoxArt[0]); });
                    if (it == art.end()) continue;
                    box = *it;
                }
                if (fs::exists(box, ec) && boxes_seen_.insert(box.string()).second) boxes_to_read_.push_back(box), app.art.ahead(box);
            }
        }
        if (boxes_to_read_.empty()) return;
        if (const auto box = app.art.image(boxes_to_read_.front(), 112)) boxes_.push_back(*box), box_waited_ = 0;
        else if (++box_waited_ < 240) return;  // Still loading. Skip it after a while, the file may be invalid.
        boxes_to_read_.erase(boxes_to_read_.begin()), box_waited_ = 0;
    }
    void act_field(App& app, Act a) {
        const std::vector<Option> options = page(app);
        if (option_ < 0 || option_ >= int(options.size()) || options[size_t(option_)].kind != Option::Field) return void(editing_ = false);
        const TextEntry::Went went = entry_.act(app, a);
        if (went == TextEntry::Went::Stay) return;
        editing_ = false, changed_ = 0, app.mixer.sfx(went == TextEntry::Went::Done ? "ok" : "back");
        if (went == TextEntry::Went::Done) options[size_t(option_)].answer(app, entry_.text);
    }
    // X only starts the controller test inside of that page.
    bool shows_pad(App& app) const {
        if (!inside() || visuals_ || own_ || parts()[size_t(part_)].about) return false;
        const std::vector<Option> options = page(app);
        return std::any_of(options.begin(), options.end(), [](const Option& o) { return o.kind == Option::Pad; });
    }
    // Shows the first characters of a key and masks the rest.
    static std::string hidden(const std::string& text, size_t letters) {
        if (text.size() <= 4) return text;
        return text.substr(0, 4) + std::string(std::min(text.size() - 4, letters), '*');
    }

    void act_languages(App& app, Act a) {
        const int n = int(languages().size());
        switch (a) {
            case Act::Up:
            case Act::Down: {
                const int way = a == Act::Down ? 1 : -1;
                int to = language_at_ + way;
                while (to >= 0 && to < n && languages()[size_t(to)].soon) to += way;
                if (to >= 0 && to < n) language_at_ = to, app.mixer.sfx("nav");
                return;
            }
            case Act::Ok: {
                const LanguageChoice& l = languages()[size_t(language_at_)];
                languages_open_ = false;
                if (l.portuguese == app.settings.portuguese) return app.mixer.sfx("back");
                app.settings.portuguese = l.portuguese, set_portuguese(l.portuguese), app.settings.save();
                return app.mixer.sfx("ok");
            }
            case Act::Back:
            case Act::Edit:
            case Act::Menu: languages_open_ = false, app.mixer.sfx("back"); return;
            default: return;
        }
    }
    static constexpr Turn language_in(int k) { return {0.01f * float(k), 0.14f, 0.98f, 1}; }
    void draw_languages(App& app, Canvas& c) {
        const Theme& t = app.theme();
        const int n = int(languages().size()), row = 22;
        const int w = std::min(220, c.w() - 20), h = std::min(30 + n * row + 16 + popup_foot(app), c.h() - 20);
        const Rect r{(c.w() - w) / 2, (c.h() - h) / 2, w, h};
        draw_popup(app, c, languages_layer_, r, languages_out_, languages_open_, {{Act::Ok, tr("escolher", "choose")}, {Act::Back, tr("fechar", "close")}},
                   [&](Canvas& on, const Rect& body) {
            languages_in_.piece(on, {body.x, body.y, body.w, 20}, language_in(0), [&](Canvas& to) {
                to.text(body.x + 10, body.y + 8, tr("idioma", "language"), t.text, Font::Big);
            });
            const int top = body.y + 26;
            for (int k = 0; k < n; ++k) {
                const LanguageChoice& l = languages()[size_t(k)];
                const Rect at{body.x + 8, top + k * row, body.w - 16, row - 3};
                languages_in_.piece(on, at.grown(4), language_in(k), [&](Canvas& to) {
                    if (!l.soon) app.spots.pick(to, at, language_at_, k);
                    to.fill_round(at, mix(t.panel_light, t.panel, l.soon ? 0.75f : 0.35f), 5);
                    const Image& f = flag(l.code);
                    to.blend(f, at.x + 8, at.cy() - f.h / 2, l.soon ? 0.3f : 1.f);
                    const std::string code = upper(l.code);
                    to.text(at.x + 8 + f.w + 7, at.cy() - 2, code, l.soon ? mix(t.dim, t.panel, 0.5f) : t.dim);
                    const int x = at.x + 8 + f.w + 7 + Canvas::text_width(code) + 7;
                    to.text(x, at.cy() - 2, ellipsis(l.name ? l.name : tr(l.pt, l.en), at.right() - 16 - x), l.soon ? mix(t.dim, t.panel, 0.5f) : t.text);
                    if (!l.soon && l.portuguese == app.settings.portuguese) to.fill_round({at.right() - 12, at.cy() - 2, 5, 5}, app.look.accent, 2);
                });
            }
            draw_focus(app, on, {body.x + 8, top + int(std::lround(language_lit_ * float(row))), body.w - 16, row - 3}, 5,
                       languages_in_.seen(language_in(language_at_)));
            {
                const std::string note = tr("os apagados vêm em breve", "the faded ones come soon");
                const int nw = 9 + 6 + Canvas::text_width(note, Font::Thin), nx = body.cx() - nw / 2, ny = body.bottom() - 12;
                on.mask(mask::warning, 8, nx, ny - 2, rgb(0xe0504a));
                on.text(nx + 15, ny, note, mix(t.dim, t.panel, 0.3f), Font::Thin);
            }
        });
    }

    void draw_title(App& app, Canvas& c, bool narrow) {
        const Theme& t = app.theme();
        const int up = app.player_bubble.above();
        draw_place_icon(app, c, {16, 14 - up, 36, 36}, kSettingsColor, icon::gears);
        c.text(62, 20 - up, tr("ajustes", "settings"), t.text, Font::Big);
        c.text(62, 37 - up, ellipsis(tr("configure seu catui", "configure your catui"), c.w() - 78), t.dim);
        const std::string code = tr("PT", "EN"), language = tr("português", "english");
        const int pill_w = language_width(app);
        const Rect pill = narrow ? Rect{16, 58, pill_w, 25} : Rect{c.w() - 16 - pill_w, 20, pill_w, 25};
        const auto row = focused(app);
        const bool answers = (!own_ || !own_->takes_edit()) && !(row && row->undo);
        if (answers) app.spots.button(c, pill, Act::Edit);
        draw_panel(app, c, pill);
        int x = pill.x + 12;
        c.blend(flag(portuguese() ? "pt" : "en"), x, pill.y + 8);
        x += 19;
        c.text(x, pill.y + 10, code, t.dim);
        x += Canvas::text_width(code) + 6;
        c.text(x, pill.y + 10, language, t.text);
        if (answers)  // Hide the key if the page uses Edit for something else.
            draw_key(app, c, Act::Edit, pill.right() - 8 - key_width(app, Act::Edit), pill.y + 6);
    }

    // Starts a page transition. across: entering or leaving a submenu. Otherwise it's a different
    // section.
    void turn_page(int way, bool across) { page_time_ = 0, page_way_ = way, across_ = across, focus_snap_ = true, list_rolled_ = false; }
    void draw_parts(App& app, Canvas& c, const Rect& side) {
        const Theme& t = app.theme();
        const std::vector<Part>& all = parts();
        draw_panel(app, c, side);
        side_melt_.keep(c, side.grown(-1));
        const int view = side.h - 16, most = std::max(0, int(all.size()) * kPartPitch - 4 - view);
        const int here = part_ * kPartPitch;
        // Don't scroll while the mouse is in use.
        if (app.spots.leads()) side_stays_ = true;
        else if (!inside()) side_stays_ = side_rolled_ = false;
        if (side_rolled_) side_to_ = std::clamp(side_to_, 0.f, float(most));
        else side_to_ = float(std::clamp(side_stays_ ? std::clamp(int(std::lround(side_scroll_)), here + kPartPitch - view, here) : here - (view - kPartPitch) / 2, 0, most));
        app.spots.roll(c, side, [this, most](float by) { side_rolled_ = true, side_to_ = std::clamp(side_to_ - by * kRoll, 0.f, float(most)); }, kRoll);
        const int side_moved = int(std::lround(side_scroll_));
        const Rect window = side.grown(-2);
        c.set_clip(window);
        for (int i = 0; i < int(all.size()); ++i) {
            const Part& p = all[size_t(i)];
            const Rect r{side.x + 8, side.y + 8 + i * kPartPitch - side_moved, side.w - 16, kPartPitch - 4};
            if (r.bottom() < side.y || r.y > side.bottom()) continue;
            const bool under = app.spots.add(c, r.grown(2), nullptr, [this, i](App& app) {
                choose_part(app, i, parts()[size_t(i)].about || first(options_of(app, parts()[size_t(i)])) >= 0);
                app.mixer.sfx("ok");
            });
            draw_panel(app, c, r);
            if (under && i != part_) c.fill_round(r.grown(-1), see_through(t.text, 0.07f), std::max(0, app.look.panel() - 1));
            const int hop = i == part_ && !across_ && page_time_ < 0.1f ? 2 : 0;
            if (i == part_) draw_accent(app, c, picture_of(p.icon), r.x + 9, r.y + 16 - hop);
            else c.mask(p.icon, 7, r.x + 9, r.y + 16, t.dim);
            c.text(r.x + 25, r.y + 12, tr(p.pt, p.en), t.text);
            c.text(r.x + 25, r.y + 23, ellipsis(tr(p.about_pt, p.about_en), r.w - 31), t.dim);
        }
        const Rect lit_in{side.x + 8, side.y + 8 + int(std::lround(part_y_)) - side_moved, side.w - 16, kPartPitch - 4};
        draw_focus(app, c, lit_in, app.look.panel(), side_lit_);
        c.reset_clip();
        side_melt_.draw(c, side_moved, most - side_moved);
    }

    // The first click on the options only enters them, whatever is under it, so nothing is pressed by accident.
    // Covers everything that was drawn there.
    void enter_by_click(App& app, const Canvas& c, const Rect& body) {
        app.spots.add(c, body, nullptr, [this](App& app) {
            const Mouse m = app.mouse();
            const int x = int(m.x), y = int(m.y);
            for (const auto& [r, i] : entries_)
                if (x >= r.x && y >= r.y && x < r.right() && y < r.bottom()) return inside_ = true, option_ = i, chosen_ = 0, armed_ = false, app.mixer.sfx("ok");
            Spots::press(app, Act::Ok);
        });
    }

    void draw_body(App& app, Canvas& c, const Rect& body) {
        entries_.clear();
        const Part& part = parts()[size_t(part_)];
        draw_panel(app, c, body);
        // It doesn't move until the player enters it (enter_by_click).
        if (!inside()) app.spots.roll(c, body, nullptr);
        else if (visuals_ || own_) app.spots.wheel(c, body, Act::Up, Act::Down);
        else app.spots.roll(c, body, [this](float by) { list_rolled_ = true, list_to_ = std::clamp(list_to_ - by * kRoll, 0.f, float(list_most_)); }, kRoll);
        const bool titled = tall_head(app);
        const int head = titled ? 45 : 25;
        titled ? draw_title_of(app, c, body, head) : draw_trail(app, c, body);
        const Rect list{body.x + 16, body.y + head + 8, body.w - 32, body.h - head - 16};
        const auto beside = body.w >= 400 ? beside_of(app) : nullptr;
        const int taken = beside ? kBeside + 18 : 0;
        const Rect area{body.x + 1, body.y + head, body.w - 2, body.h - head - 1}, ends{area.x, area.y, area.w - taken, area.h};
        body_melt_.keep(c, ends);
        Scrolled left;
        auto content = [&](Canvas& on, const Rect& at) {
            if (part.about) left = draw_about(app, on, at);
            else if (visuals_) draw_visuals(app, on, at);
            else if (own_) on.set_clip(intersect(area, on.clip())), own_->draw(app, on, at), on.reset_clip();
            else {
                left = draw_options(app, on, {at.x, at.y, at.w - taken, at.h}, page(app));
                if (!beside) return;
                on.set_clip(intersect(area.grown(-1), on.clip()));
                beside(app, on, {at.right() - kBeside, at.y, kBeside, at.h});
                on.reset_clip();
            }
        };
        const float in = std::min(1.f, page_time_ / kTurn), alpha = std::min(1.f, in * 2.5f) * content_lit_;
        if (in >= 1 && content_lit_ >= 1) content(c, list);
        else {
                // Slide the page in, clipped to the panel. Slightly faded while the sections have
                // the focus.
            const float k = in >= 1 ? 0 : 1 - ease_back(in, app.look.bounce * 0.5f);
            const int dx = across_ ? int(std::lround(k * 34 * float(page_way_))) : 0, dy = across_ ? 0 : int(std::lround(k * 16 * float(page_way_)));
            page_.layer_of(c, area), page_.reset_clip();
            content(page_, list.moved(dx, dy));
            c.set_clip(area);
            c.stretch(page_, area, 1, 1, 0, alpha);
            c.reset_clip();
        }
        if (!inside()) enter_by_click(app, c, body);
        if (own_) left = {own_->above(), own_->below()};
        if (visuals_) return;
        body_melt_.draw(c, left.above, left.below);
        if (inside_)
            draw_more_beside(app, c, list.right() - taken, beside ? list.right() - kBeside : body.right(), list, left.above, left.below);
    }

    bool inside() const { return inside_; }
    static int first(const std::vector<Option>& options) {
        for (int i = 0; i < int(options.size()); ++i)
            if (options[size_t(i)].chosen()) return i;
        return -1;
    }
    void choose_part(App& app, int to, bool enter) {
        const bool changed = to != part_;
        if (to != part_) turn_page(to > part_ ? 1 : -1, false);
        part_ = to, side_rolled_ = false, path_.clear(), chosen_ = 0, visuals_ = false, own_ = nullptr;
        const int at = first(options_of(app, parts()[size_t(to)]));
        option_ = std::max(0, at);
        inside_ = enter || (inside_ && !changed && at >= 0);
        if (changed) list_scroll_ = list_to_ = 0, inside_ = enter;
    }
    std::vector<Option> page(App& app) const {
        std::vector<Option> options = options_of(app, parts()[size_t(part_)]);
        // The item no longer exists, for example because a core was deleted.
        for (int step : path_) {
            if (step < 0 || step >= int(options.size()) || !options[size_t(step)].page) return {};
            options = options[size_t(step)].page(app);
        }
        return options;
    }
    std::vector<Option> entered(App& app) const {
        std::vector<Option> in, options = options_of(app, parts()[size_t(part_)]);
        for (int step : path_) {
            if (step < 0 || step >= int(options.size())) return {};
            in.push_back(options[size_t(step)]);
            if (in.back().page) options = in.back().page(app);
            else options.clear();
        }
        return in;
    }
    std::function<void(App&, Canvas&, const Rect&)> beside_of(App& app) const {
        if (path_.empty() || visuals_ || own_) return nullptr;
        const std::vector<Option> in = entered(app);
        return in.empty() ? nullptr : in.back().beside;
    }
    // The focused option, if it's in a list.
    std::optional<Option> focused(App& app) const {
        if (!inside() || visuals_ || own_) return std::nullopt;
        const std::vector<Option> options = page(app);
        return option_ >= 0 && option_ < int(options.size()) ? std::optional<Option>(options[size_t(option_)]) : std::nullopt;
    }
    // Offers a dropped file to the focused option, then to the pages it's in.
    bool taken(App& app, const std::string& file) const {
        if (const auto o = focused(app); o && o->takes && o->takes(app, file)) return true;
        const std::vector<Option> in = entered(app);
        return std::any_of(in.rbegin(), in.rend(), [&](const Option& o) { return o.takes && o.takes(app, file); });
    }
    std::vector<std::string> trail(App& app) const {
        const Part& part = parts()[size_t(part_)];
        std::vector<std::string> steps{tr(part.pt, part.en)};
        std::vector<Option> options = options_of(app, part);
        for (int step : path_) {
            if (step < 0 || step >= int(options.size())) break;
            const Option& o = options[size_t(step)];
            steps.push_back(tr(o.pt.c_str(), o.en.c_str()));
            if (o.visuals || !o.page) break;
            options = o.page(app);
        }
        return steps;
    }

    // Regular lists have a large title. Pages with a card or their own layout only show the path.
    bool tall_head(App& app) const {
        if (visuals_ || own_ || parts()[size_t(part_)].about) return false;
        const std::vector<Option> options = page(app);
        return options.empty() || options.front().kind != Option::Card;
    }
    void draw_title_of(App& app, Canvas& c, const Rect& body, int head) {
        const Theme& t = app.theme();
        const Part& part = parts()[size_t(part_)];
        const std::vector<std::string> steps = trail(app);
        const float in = ease_out(std::min(1.f, page_time_ / kTurn));
        const int dx = int(std::lround((1 - in) * 12 * float(across_ ? page_way_ : 0))), dy = int(std::lround((1 - in) * 5 * float(across_ ? 0 : page_way_)));
        const Rect mark{body.x + 14, body.y + 9, 27, 28};
        draw_mask(c, part.icon, mark.cx(), mark.cy(), 3, part.color);
        std::string under = tr(part.about_pt, part.about_en);
        if (steps.size() > 1) {
            under.clear();
            for (size_t i = 0; i + 1 < steps.size(); ++i) under += (i ? kBetween : "") + steps[i];
        }
        const int x = mark.right() + 11, room = body.right() - 16 - x;
        const bool big = Canvas::text_width(steps.back(), Font::Big) <= room;
        c.text(x + dx, body.y + (big ? 11 : 14) + dy, big ? steps.back() : ellipsis(steps.back(), room), see_through(t.text, in), big ? Font::Big : Font::Small);
        c.text(x, body.y + 28, ellipsis(under, room), t.dim);
        c.fill({body.x + 1, body.y + head - 1, body.w - 2, 1}, t.panel_light);
    }

    void draw_trail(App& app, Canvas& c, const Rect& body) {
        const Theme& t = app.theme();
        const std::vector<std::string> steps = trail(app);
        const float in = std::min(1.f, page_time_ / kTurn), k = 1 - ease_back(in, app.look.bounce * 0.5f);
        const int y = body.y + 11, room = body.w - 24, line = body.y + 24;
        std::string all;
        for (const std::string& s : steps) all += (all.empty() ? "" : kBetween) + s;
        int x = body.x + 12;
        const bool whole = Canvas::text_width(all) <= room;
        if (!whole) c.text(x, y, ellipsis(all, room), t.text);
        else
            for (size_t i = 0; i < steps.size(); ++i) {
                if (i) c.text(x, y, kBetween, t.dim), x += Canvas::text_width(kBetween);
                const bool last = i + 1 == steps.size(), coming = last && across_ && page_way_ > 0 && in < 1;
                const int dx = coming ? int(std::lround(k * 14)) : 0, dy = last && !across_ ? int(std::lround(k * 6 * float(page_way_))) : 0;
                // Fade with alpha. Blending towards the panel color looks wrong on glass panels.
                const Color ink = last ? see_through(t.text, coming || !across_ ? ease_out(in) : 1) : t.dim;
                c.text(x + dx, y + dy, steps[i], ink);
                x += Canvas::text_width(steps[i]);
                if (last && across_ && page_way_ < 0 && in < 1 && !gone_.empty()) {
                    const int out = int(std::lround(ease_out(in) * 14)), w = Canvas::text_width(kBetween + gone_);
                    if (x + out + w <= body.right() - 12) c.text(x + out, y, kBetween + gone_, see_through(t.dim, 1 - ease_out(in)));
                }
            }
        c.fill({body.x + 1, line, body.w - 2, 1}, t.panel_light);
        if (!whole) return;
        const Rect mark{body.x + 12 + int(std::lround(mark_x_)), line, std::max(2, int(std::lround(mark_w_))), 1};
        c.fill(mark, app.look.accent);
        c.fill({mark.x + 2, line - 1, std::max(0, mark.w - 4), 1}, see_through(app.look.accent, 0.35f));
    }

    void draw_visuals(App& app, Canvas& c, const Rect& list) {
        const Theme& t = app.theme();
        int top = list.y;
        if (const Profile* me = app.profiles.active()) {
            c.text(list.x, list.y + 1, ellipsis(tr("o visual de ", "the look of ") + me->name, list.w), t.text);
            c.text(list.x, list.y + 11, ellipsis(tr("só deste perfil: cada um tem o seu", "only of this profile: each has its own"), list.w), t.dim);
            top = list.y + 26;
        }
        picker_.draw(app, c, {list.x, top, list.w, list.bottom() - top});
    }

    int card(const std::vector<Option>& options) const {
        return std::any_of(options.begin(), options.end(), [](const Option& o) { return o.kind == Option::Pad; }) ? pad_.height() : card_base();
    }
    int card_base() const { return list_w_ < 300 ? 124 : kCardPitch; }

    struct Scrolled { int above = 0, below = 0; };

    Scrolled draw_options(App& app, Canvas& c, const Rect& list, const std::vector<Option>& options) {
        const Theme& t = app.theme();
        if (first(options) < 0) {
            c.text_center(list.cx(), list.y + list.h / 2 - 12, tr("nada aqui ainda...", "nothing here yet..."), t.dim);
            if (options.empty()) return {};
        }
        const bool resized = list.w != list_w_;
        list_h_ = list.h, list_w_ = list.w;
        const int hw = (list.w - kGap) / 2;
        if (resized && option_ < int(options.size()) && !options[size_t(std::max(0, option_))].half) focus_w_to_ = list.w, focus_w_ = float(list.w);
        const std::vector<Place> top = places(options, list.w, card(options));
        const int moved = int(std::lround(list_scroll_));
        const Rect window = list.grown(6);
        c.set_clip(window);
        // If some rows in a group have an icon, align all of them.
        std::vector<bool> marked(options.size());
        for (size_t i = 0; i < options.size(); ++i) {
            if (!in_group(options[i]) || (i && in_group(options[i - 1]))) continue;
            size_t last = i;
            bool icons = options[i].icon != nullptr;
            while (last + 1 < options.size() && in_group(options[last + 1])) icons |= options[++last].icon != nullptr;
            std::fill(marked.begin() + long(i), marked.begin() + long(last) + 1, icons);
            const int own = int(std::lround((1 - ease_out(std::clamp((page_time_ - 0.03f - float(i) * 0.03f) / 0.18f, 0.f, 1.f))) * 8));
            const Rect box{list.x, list.y + top[i].y - moved + own, list.w, top[last].y + height_of(options[last]) - top[i].y};
            if (box.bottom() >= list.y - 6 && box.y <= list.bottom() + 6) draw_panel(app, c, box);
        }
        for (int i = 0; i < int(options.size()); ++i) {
            const Option& o = options[size_t(i)];
            const int y = list.y + top[size_t(i)].y - moved;
            if (o.kind == Option::Header) {
                c.text(list.x + 3, y + 9, tr(o.pt.c_str(), o.en.c_str()), app.look.accent);
                continue;
            }
            const float own = std::clamp((page_time_ - 0.03f - float(i) * 0.03f) / 0.18f, 0.f, 1.f);
            const int column = top[size_t(i)].column;
            const Rect r{column == 1 ? list.right() - hw : list.x, y + int(std::lround((1 - ease_out(own)) * 8)), column < 0 ? list.w : hw,
                         height_of(o, card(options)) - (in_group(o) ? 0 : kApart)};
            if (r.bottom() < list.y - 6 || r.y > list.bottom() + 6) continue;
            const bool on = inside() && i == option_;
            if (o.chosen()) {
                if (!inside()) entries_.push_back({r, i});
                else {
                    app.spots.add(c, r, [this, i](App& app) {
                        if (i == option_) return;
                        option_ = i, chosen_ = 0, armed_ = false, app.mixer.sfx("nav");
                    });
                    if (o.kind == Option::Session) app.spots.quiet();
                }
            }
            if (!in_group(o)) draw_panel(app, c, r);
            else if (i && in_group(options[size_t(i) - 1])) c.fill({r.x + 12, r.y, r.w - 24, 1}, see_through(t.text, 0.08f));
            if (o.kind == Option::Card) {
                draw_card(app, c, o, r);
                continue;
            }
            if (o.kind == Option::Pad) {
                pad_.draw(app, c, r);
                continue;
            }
            if (o.kind == Option::Session) {
                draw_session(app, c, o, r, on);
                continue;
            }
            const Image* art = o.art.empty() || emulator_icon(o.art).empty() ? nullptr : &emulator_icon(o.art);
            constexpr int kGlyphW = 34;  // Fixed width, to keep the names aligned.
            const int left = r.x + (!o.glyph.empty() ? 10 + kGlyphW + 8 : art ? 10 + std::max(16, art->w) + 8 : o.icon || marked[size_t(i)] ? 29 : 12);
            const bool tight = r.w < (o.roomy ? 220 : 300);
            const int room = std::max(24, r.right() - 12 - control_width(app, o, tight) - 10 - left);
            if (!o.glyph.empty()) {
                const Glyph* g = app.prompts.glyph(o.glyph);
                draw_prompt(app, c, o.glyph, r.x + 10 + (kGlyphW - (g ? g->w() : 13)) / 2, r.cy() - 6);
            } else if (art) c.blend(*art, r.x + 10 + (std::max(16, art->w) - art->w) / 2, r.cy() - art->h / 2);
            else if (o.icon) c.mask(o.icon, 7, r.x + 11, r.y + r.h / 2 - 3, o.soon || o.idle ? t.dim : o.ink ? o.ink : mix(parts()[size_t(part_)].color, t.text, 0.25f));
            const bool asking = o.danger && on && armed_;  // Waiting for the second press.
            const std::string about = asking                  ? tr("aperte de novo para confirmar", "press again to confirm")
                                                              : tr(o.about_pt.c_str(), o.about_en.c_str());
            const Color ink = o.soon || o.idle ? t.dim : o.danger || o.red ? notice_color(NoticeKind::Alert) : t.text;
            if (asking) c.fill_round(r.grown(-1), see_through(notice_color(NoticeKind::Alert), 0.12f), std::max(0, app.look.panel() - 1));
            if ((o.danger || o.red) && o.icon) c.mask(o.icon, 7, r.x + 11, r.y + r.h / 2 - 3, ink);
            const std::string name = tr(o.pt.c_str(), o.en.c_str()), value = o.kind == Option::Choice && o.text ? o.text(app) : "";
            const std::initializer_list<int> overs{Canvas::text_width(name) - room, Canvas::text_width(about) - room,
                                                   Canvas::text_width(value) - (control_width(app, o, tight) - 30)};
            const float held = on ? held_ : -1;  // Only scroll one of the long texts at a time.
            draw_fitted(app, c, left, about.empty() ? r.cy() - 2 : r.cy() - 8, room, name, ink, fitted_turn(held, overs, 0));
            if (!about.empty()) draw_fitted(app, c, left, r.cy() + 3, room, about, t.dim, fitted_turn(held, overs, 1));
            choice_held_ = fitted_turn(held, overs, 2);
            draw_control(app, c, o, r, on, tight);
        }
        if (inside()) {
            const Rect lit{list.x + int(std::lround(focus_x_)), list.y + int(std::lround(focus_y_)) - moved, int(std::lround(focus_w_)), int(std::lround(focus_h_)) - kApart};
            draw_focus(app, c, lit, app.look.panel(), 0.35f + 0.65f * ease_out(chosen_));
        } else focus_snap_ = true;
        c.reset_clip();
        list_most_ = std::max(0, top.back().y - kApart - list.h);
        return {moved, list_most_ - moved};
    }

    // Has to match draw_control.
    static int control_width(App& app, const Option& o, bool tight) {
        switch (o.kind) {
            case Option::Toggle: return 22;
            case Option::Choice: return tight ? 86 : 132;
            case Option::Slider: return 24 + 8 + 76;
            case Option::Action:
                if (o.button.icon) return row_button_width(tight ? "" : tr(o.button.pt, o.button.en));
                [[fallthrough]];
            case Option::Submenu: return 18 + (o.seen ? 8 + kSeenW : o.text && !tight ? 8 + Canvas::text_width(o.text(app)) : 0);
            case Option::Info: return Canvas::text_width(o.text ? o.text(app) : "");
            case Option::Field: return tight ? 64 : 150;
            case Option::Pad:
            case Option::Header:
            case Option::Session:
            case Option::Card: return 0;
        }
        return 0;
    }

    void draw_card(App& app, Canvas& c, const Option& o, const Rect& r) {
        const Theme& t = app.theme();
        c.fill_round(r.grown(-1), see_through(app.look.accent, 0.07f), std::max(0, app.look.panel() - 1));
        if (o.showcase) return draw_showcase(app, c, o, r);
        const Image& mark = emulator_icon(o.art, IconCut::Big);
        const bool column = r.w < 300;
        const int side = column ? 40 : std::min(72, r.h - 24);
        const int block = column ? side + 8 + 44 : 44, start = r.cy() - block / 2;
        const int tw = std::max(side, mark.w + 16);
        const Rect tile = column ? Rect{r.cx() - tw / 2, start, tw, side} : Rect{r.x + 12, r.cy() - side / 2, tw, side};
        draw_panel(app, c, tile);
        if (!mark.empty()) c.blend(mark, tile.cx() - mark.w / 2, tile.cy() - mark.h / 2);
        else {
            const Mask icon = o.icon ? o.icon : kChip;
            const int width = int(std::strlen(icon[0])), scale = std::max(1, (tile.h - 24) / 7);
            const int x0 = tile.cx() - width * scale / 2, y0 = tile.cy() - 7 * scale / 2;
            for (int y = 0; y < 7; ++y)
                for (int x = 0; x < width; ++x)
                    if (icon[y][x] == '#') c.fill({x0 + x * scale, y0 + y * scale, scale, scale}, o.ink ? o.ink : t.dim);
        }
        const int x = column ? r.x + 12 : tile.right() + 14, room = r.right() - 12 - x, top = column ? tile.bottom() + 8 : start;
        const std::string name = ellipsis(tr(o.pt.c_str(), o.en.c_str()), room), about = ellipsis(tr(o.about_pt.c_str(), o.about_en.c_str()), room);
        if (column) c.text_center(r.cx(), top, name, t.text, Font::Big), c.text_center(r.cx(), top + 16, about, t.dim);
        else c.text(x, top, name, t.text, Font::Big), c.text(x, top + 16, about, t.dim);
        std::vector<std::string> chips;
        int width = 0;
        for (const std::string& text : o.chips) {
            const int w = Canvas::text_width(text) + 12 + (chips.empty() ? 0 : 5);
            if (width + w > room) break;
            chips.push_back(text), width += w;
        }
        draw_state(app, c, o, chips, column ? r.x + 12 : x, column ? r.cx() - width / 2 : x, top + 29, room, r.bottom() - 6);
    }

    // Shows the chips or the download progress, with a transition between them.
    void draw_state(App& app, Canvas& c, const Option& o, const std::vector<std::string>& chips, int x, int chip_x, int y, int room, int floor) {
        const Theme& t = app.theme();
        const CardTurn turn = card_turn_.count(o.en) ? card_turn_.at(o.en) : CardTurn{o.progress >= 0, 1, std::max(0.f, o.progress)};
        const float k = ease_out(std::min(1.f, turn.since / 0.35f)), working = turn.working ? k : 1 - k;
        const Rect area{std::min(x, chip_x) - 4, y - 4, room + 8 + std::abs(x - chip_x), floor - y + 8};
        auto chips_on = [&](Canvas& on) {
            int chip = chip_x;
            for (const std::string& text : chips) {
                const Rect b{chip, y, Canvas::text_width(text) + 12, 15};
                if (b.right() > chip_x + room) break;
                draw_panel(app, on, b);
                on.text(b.x + 6, b.y + 5, text, t.dim);
                chip = b.right() + 5;
            }
        };
        auto working_on = [&](Canvas& on) { draw_working(app, on, o, turn.shown, x, y, room, floor); };
        if (working >= 1) return working_on(c);
        if (working <= 0) return chips_on(c);
        state_layer_.layer_of(c, area), chips_on(state_layer_);
        c.stretch(state_layer_, area, 1, 1, working * 6, 1 - working);
        state_layer_.layer_of(c, area), working_on(state_layer_);
        c.stretch(state_layer_, area, 1, 1, -(1 - working) * 6, working);
    }

    void draw_working(App& app, Canvas& c, const Option& o, float progress, int x, int y, int room, int floor) {
        const Theme& t = app.theme();
        draw_loading(app, c, x + 6, y + 7, 6);
        const std::string count = std::to_string(int(std::lround(progress * 100))) + "%";
        // The bold font makes numbers hard to read.
        c.text(x + 18, y + 5, count, app.look.accent, Font::Thin);
        const int name_x = x + 18 + Canvas::text_width(count, Font::Thin) + 8;
        if (!o.doing.empty()) c.text(name_x, y + 5, ellipsis(o.doing, x + room - name_x), t.dim, Font::Thin);
        const int bar_y = std::min(y + 19, floor - 4);
        const Rect bar{x, bar_y, room, 4};
        c.fill_round(bar, t.panel_light, 2);
        c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(progress * float(bar.w)))), bar.h}, app.look.accent, 2);
    }

    // Service card with a strip of box art that scrolls slowly and fades at both edges. On narrow
    // screens it goes below the text.
    void draw_showcase(App& app, Canvas& c, const Option& o, const Rect& r) {
        const Theme& t = app.theme();
        const bool column = r.w < 300;
        const int side = column ? std::min(64, r.h - 74) : r.h - 24, gap = 6;
        const std::string name = tr(o.pt.c_str(), o.en.c_str()), about = tr(o.about_pt.c_str(), o.about_en.c_str());
        int block = std::max(Canvas::text_width(name, Font::Big), Canvas::text_width(about, Font::Thin)), chips = 0;
        for (const std::string& text : o.chips) chips += Canvas::text_width(text) + 12 + 5;
        block = std::min(std::max(block, o.progress >= 0 ? 150 : chips - 5), r.w / 2);
        const int x = r.x + 16, top = column ? r.y + 14 : r.cy() - 22;
        const int x0 = column ? r.x + 12 : std::min(x + block + 16, r.right() - 12 - 2 * side), w = r.right() - 12 - x0;
        const int strip_y = column ? r.bottom() - 12 - side : r.cy() - side / 2;
        // The strip is generated once and repeated to fill the width. It's hidden while images are
        // loading and fades back in when it's ready.
        const std::vector<Image>& shown = boxes_.empty() ? placeholders(app, side) : boxes_;
        const bool resized = w != strip_w_ || side != strip_h_, stale = boxes_.size() != strip_n_ || shelf_strip_.empty();
        if (side > 8 && w > side && boxes_to_read_.empty() && (resized || (stale && (shelf_alpha_ <= 0.02f || shelf_strip_.empty())))) {
            strip_w_ = w, strip_h_ = side, strip_n_ = boxes_.size();
            const int pitch = side + gap, round = int(shown.size()) * pitch, times = std::max(1, (w + side) / round + 1);
            shelf_strip_ = Image(round * times, side, 0);
            const int radius = app.look.tile();
            for (size_t i = 0; i < shown.size(); ++i) {
                const Image box = cover_fit(shown[i], side, side);
                for (int k = 0; k < times; ++k)
                    for (int y = 0; y < side; ++y)
                        for (int bx = 0; bx < side; ++bx)
                            if (in_round(bx, y, side, side, radius)) shelf_strip_.at(k * round + int(i) * pitch + bx, y) = box.at(bx, y) | 0xff000000u;
            }
            shelf_view_ = Image(w, side, 0);
        }
        if (!shelf_strip_.empty() && strip_w_ == w && strip_h_ == side) {
            const int loop = shelf_strip_.w, moved = still() ? 0 : int(std::fmod(app.time * 14.0, double(loop)));
            const int fade_in = std::max(1, w / 6), fade_out = std::max(1, w / 7);
            for (int x = 0; x < w; ++x) {
                const float fog = std::min({1.f, float(x) / float(fade_in), float(w - 1 - x) / float(fade_out)});
                const uint32_t keep = uint32_t(std::clamp(fog, 0.f, 1.f) * 0.9f * shelf_alpha_ * 256);
                const int from = (x + moved) % loop;
                for (int y = 0; y < side; ++y) {
                    const Color p = shelf_strip_.at(from, y);
                    shelf_view_.at(x, y) = (p & 0xffffff) | ((p >> 24) * keep >> 8) << 24;
                }
            }
            if (shelf_alpha_ > 0.01f) c.blend(shelf_view_, x0, strip_y);
        }
        c.text(x, top, name, t.text, Font::Big);
        c.text(x, top + 16, about, t.dim, Font::Thin);
        draw_state(app, c, o, o.chips, x, x, top + 29, column ? r.right() - 12 - x : x0 - 12 - x, r.bottom() - 6);
    }

    // Shown until there is box art from iiDB, in the style of iiSU's icons.
    const std::vector<Image>& placeholders(App& app, int side) {
        if (!placeholders_.empty() && placeholders_.front().w == side && placeholder_radius_ == app.look.tile()) return placeholders_;
        static constexpr uint32_t kColors[] = {0xff6b6b, 0xffc94d, 0x5fd3a0, 0x5ab4ff, 0xa98bff, 0xff8fc7, 0xff9f4a};
        placeholders_.clear(), placeholder_radius_ = app.look.tile();
        const int radius = app.look.tile(), inset = side * 22 / 100, inner = side - 2 * inset, inner_radius = std::max(2, radius * 3 / 4);
        for (uint32_t color : kColors) {
            Image p(side, side, 0);
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x) {
                    if (!in_round(x, y, side, side, radius)) continue;
                    const bool in = x >= inset && y >= inset && x < inset + inner && y < inset + inner && in_round(x - inset, y - inset, inner, inner, inner_radius);
                    p.at(x, y) = in ? rgb(color) : rgb(0xf4f5f8);
                }
            placeholders_.push_back(std::move(p));
        }
        return placeholders_;
    }

    void draw_session(App& app, Canvas& c, const Option& o, const Rect& r, bool on) {
        const Theme& t = app.theme();
        const Profile* me = app.profiles.active();
        const int side = std::min(34, r.h - 12);
        const Rect cat{r.x + 8, r.cy() - side / 2, side, side};
        if (me) draw_avatar(c, cat, *me, app.look.key());
        const int x = me ? cat.right() + 9 : r.x + 12;
        const bool small = r.w < 260;
        const char* out = small ? "" : tr("sair", "log out");
        const int bw = row_button_width(out);
        const Rect button{r.right() - 12 - bw, r.y + (r.h - kRowButton) / 2, bw, kRowButton};
        c.text(x, r.cy() - 8, ellipsis(tr(o.pt.c_str(), o.en.c_str()), button.x - 8 - x), t.dim);
        c.text(x, r.cy() + 3, ellipsis(me ? me->name : app.settings.player, button.x - 10 - x), t.text);
        app.spots.button(c, button, Act::Ok);
        draw_row_button(app, c, button, kDoor, out, on, on && leaving_ >= 0);
    }

    void ask_delete(App& app) {
        saves_ = 0;
        std::error_code ec;
        for (const char* folder : {"saves", "states"})  // Count the saves that would be deleted.
            for (fs::recursive_directory_iterator it(profile_data_dir() / folder, ec), end; !ec && it != end; it.increment(ec)) saves_ += it->is_regular_file(ec);
        ask_.open(app);
    }
    void draw_asking(App& app, Canvas& c) {
        const Profile* me = app.profiles.active();
        if (!me) return;
        const std::string many = std::to_string(saves_) + tr(saves_ == 1 ? " arquivo de save, " : " arquivos de save, ", saves_ == 1 ? " save file, " : " save files, ");
        const auto face = [&](Canvas& on, const Rect& r) { draw_avatar(on, r, *me, app.look.key()); };
        if (!app.account.in())
            return ask_.draw(app, c, tr("apagar ", "delete ") + me->name + "?", (saves_ ? many : std::string()) + tr("a home e o visual somem de vez", "the home and the look are gone for good"),
                             tr("os jogos, as capas e as mídias ficam", "the games, the covers and the media stay"), face);
        const std::string here = std::to_string(saves_) + tr(saves_ == 1 ? " arquivo de save sai" : " arquivos de save saem", saves_ == 1 ? " save file leaves" : " save files leave") + tr(" deste aparelho", " this device");
        ask_.draw(app, c, tr("remover ", "remove ") + me->name + "?",
                  !saves_ ? tr("a home e o visual saem deste aparelho", "the home and the look leave this device") : here + (app.settings.cloud_saves ? "" : tr(", e não estão na nuvem", ", and they are not in the cloud")),
                  app.settings.cloud_saves ? tr("a sua conta guarda a home, o visual e os saves da nuvem", "your account keeps the home, the look and the cloud saves") : tr("a sua conta guarda a home e o visual", "your account keeps the home and the look"),
                  face, tr("segure para remover", "hold to remove"));
    }

    void draw_control(App& app, Canvas& c, const Option& o, const Rect& r, bool on, bool tight) {
        const Theme& t = app.theme();
        const int right = r.right() - 12, mid = r.y + r.h / 2;
        const Color ink = o.soon ? t.dim : t.text;
        const float since = on ? changed_ : 1e9f;
        auto box = [&](const Rect& b, const std::string& text) {
            draw_panel(app, c, b);
            c.text_center(b.cx(), b.y + (b.h - 5) / 2, text, ink);
        };
        switch (o.kind) {
            case Option::Toggle: draw_switch(app, c, right, mid, o.value(app) > 0.5f, since, o.soon || o.idle); break;
            case Option::Choice: draw_choice(app, c, right, mid, control_width(app, o, tight), o.text(app), on, since, changed_way_, o.soon, on ? choice_held_ : -1); break;
            case Option::Slider: draw_slider(app, c, right, mid, o.value(app), o.text(app), o.soon); break;
            case Option::Action:
            case Option::Submenu: {
                const Rect key{right - 18, mid - 8, 18, 16};
                if (o.again) {
                    const bool turning = !still() && (o.again(app) || since * kAgainPace < 8);
                    const int step = turning ? int(std::fmod((since < 1e6f ? double(since) : app.time) * kAgainPace, 8.0)) : 0;
                    draw_panel(app, c, key);
                    for (int y = 0; y < 7; ++y)
                        for (int x = 0; x < 7; ++x) {
                            if (kAgain[step % 2][y][x] != '#') continue;
                            int px = x, py = y;
                            for (int quarter = 0; quarter < step / 2; ++quarter) px = 6 - std::exchange(py, px);
                            c.fill({key.x + 6 + px, key.y + 5 + py, 1, 1}, turning ? app.look.accent : ink);
                        }
                } else if (o.button.icon) {
                    const int w = control_width(app, o, tight);
                    draw_row_button(app, c, {right - w, mid - kRowButton / 2, w, kRowButton}, o.button.icon, tight ? "" : tr(o.button.pt, o.button.en), on, since < 0.12f);
                    break;
                } else box(key, ">");
                if (o.seen) o.seen(app, c, {key.x - 8 - kSeenW, mid - kSeenW * 9 / 32, kSeenW, kSeenW * 9 / 16});
                else if (o.text && !tight) {
                    const std::string value = o.text(app);
                    c.text(key.x - 8 - Canvas::text_width(value), mid - 2, value, t.dim);
                }
                break;
            }
            case Option::Field: {
                const int w = control_width(app, o, tight);
                const Rect b{right - w, mid - 8, w, 16};
                draw_panel(app, c, b);
                if (editing_ && on && !app.settings.screen_keyboard) {
                    std::string shown = entry_.text;
                    while (!shown.empty() && Canvas::text_width(shown, Font::Cased) > b.w - 20) drop_first_letter(shown);
                    c.fill_round(b.grown(1), app.look.accent, 6);
                    draw_panel(app, c, b);
                    const int y = b.y + (b.h - 7) / 2;
                    const int x = entry_.secret ? draw_password(app, c, b.x + 7, y, b.w - 20, entry_.text, entry_.seen, &entry_, ink, t.panel)
                                                : draw_typed(app, c, b.x + 7, y, shown, entry_.typed(), entry_.gone(), entry_.erased(), ink, t.panel, Font::Cased);
                    if (int(app.time * 2.2) % 2 == 0) c.fill({x + 1, b.y + 4, 1, b.h - 8}, app.look.accent);
                    break;
                }
                const std::string value = o.text(app);  // Keys are never shown in full.
                std::string shown = value.empty() ? std::string(o.hint_pt ? tr(o.hint_pt, o.hint_en) : tr("vazia", "empty")) : o.shown == Option::Shown::Whole ? value : hidden(value, 64);
                const Font font = value.empty() ? Font::Small : Font::Cased;
                while (!shown.empty() && Canvas::text_width(shown, font) > b.w - 18) drop_last_letter(shown);
                const Rect was = c.clip();
                c.set_clip(intersect(b.grown(-2), was));
                c.text(b.x + 7, b.y + (b.h - (font == Font::Cased ? 7 : 5)) / 2, shown, value.empty() ? t.dim : ink, font);
                c.set_clip(was);
                break;
            }
            case Option::Info:
            case Option::Header:
            case Option::Session:
            case Option::Pad:
            case Option::Card: break;
        }
    }

    Scrolled draw_about(App& app, Canvas& c, const Rect& list) {
        const Theme& t = app.theme();
        static const Image art = load_image(asset_path("icon/catui-art.png").string());
        const int columns = list.w < 300 ? 1 : 2, lines = 6 / columns;
        // Distribute the free height between the card and the rows.
        const int least = columns == 1 ? 14 : 22, high = 72 + 8 + lines * least + 14, spare = std::max(0, list.h - high);
        list_most_ = std::max(0, high - list.h);
        const int moved = std::min(int(std::lround(list_scroll_)), list_most_);
        c.set_clip(list.grown(6));
        const Rect card{list.x, list.y - moved, list.w, 72 + spare / 3};
        const int down = (card.h - 72) / 2;
        draw_panel(app, c, card);
        c.fill_round(card.grown(-1), see_through(app.look.accent, 0.07f), std::max(0, app.look.panel() - 1));
        const Rect tile{card.x + 12, card.y + down + 8, 56, 56};
        if (!art.empty()) c.blend(art, tile.x + (tile.w - art.w) / 2, tile.y + (tile.h - art.h) / 2);
        const int x = tile.right() + 16;
        c.text(x, card.y + down + 11, "CATUI", t.text, Font::Big);
        int chip = x;
        for (const std::string& text : {"build " + std::to_string(kBuild) + " (" + kVersion + ")", system_info().arch}) {
            const Rect r{chip, card.y + down + 28, Canvas::text_width(text) + 12, 15};
            if (r.right() > card.right() - 8) break;
            draw_panel(app, c, r);
            c.text(r.x + 6, r.y + 5, text, t.dim);
            chip = r.right() + 5;
        }
        c.text(x, card.y + down + 51, ellipsis(tr("um lar aconchegante para seus jogos", "a cozy home for your games"), card.right() - 10 - x), t.dim);

        const SystemInfo& s = system_info();
        const std::string display = app.window_w ? std::to_string(app.window_w) + " x " + std::to_string(app.window_h) : "";
        const std::string rows[6][2] = {{tr("sistema", "system"), s.os},
                                        {tr("processador", "processor"), s.cpu},
                                        {tr("gráficos", "graphics"), app.gpu.empty() ? tr("sem janela", "no window") : app.gpu},
                                        {tr("memória", "memory"), s.memory},
                                        {tr("tela", "display"), display},
                                        {"runtime", s.runtime + " // opengl 3.3"}};
        const Rect facts{list.x, card.bottom() + 8, list.w, std::max(high, list.h) - card.h - 8};
        const int pitch = (facts.h - 14) / lines, tall = columns == 1 ? 5 : 15;
        draw_panel(app, c, facts);
        const int column = (facts.w - 28 - (columns - 1) * 8) / columns;
        for (int i = 0; i < 6; ++i) {
            const int fx = facts.x + 14 + (i % columns) * (column + 8), fy = facts.y + 7 + (i / columns) * pitch + (pitch - tall) / 2;
            c.text(fx, fy, rows[i][0], t.dim);
            if (columns == 1) {
                const std::string value = ellipsis(rows[i][1], column - Canvas::text_width(rows[i][0]) - 8);
                c.text(fx + column - Canvas::text_width(value), fy, value, t.text);
                continue;
            }
            c.text(fx, fy + 10, ellipsis(rows[i][1], column - (i == 4 ? 40 : 8)), t.text);
            if (i == 4 && app.refresh > 1) {
                const std::string hz = std::to_string(int(std::lround(app.refresh))) + " hz";
                const Rect r{fx + Canvas::text_width(rows[i][1]) + 6, fy + 6, Canvas::text_width(hz) + 10, 13};
                draw_panel(app, c, r);
                c.text(r.x + 5, r.y + 4, hz, t.dim);
            }
        }
        c.reset_clip();
        return {moved, list_most_ - moved};
    }

    int part_ = 0, option_ = 0, list_most_ = 0;
    std::vector<std::pair<Rect, int>> entries_;  // Options that can be entered by a click, and where they are.
    float side_to_ = 0, list_to_ = 0;
    bool side_rolled_ = false, list_rolled_ = false;
    bool side_stays_ = false;
    std::vector<int> path_;  // Indexes of the open submenus.
    static constexpr float kTurn = 0.3f, kLeaving = 0.4f;
    float leaving_ = -1;  // Time since the player left the profile, or -1.
    bool left_ = false;
    static inline const std::string kBetween = "  >  ";
    Entrance entrance_;
    Canvas page_;
    EdgeMelt side_melt_, body_melt_;
    float page_time_ = 0, changed_ = 1, focus_y_ = 0, part_y_ = 0, side_lit_ = 1;
    int page_way_ = 0, changed_way_ = 1, focus_to_ = 0;
    bool across_ = false, focus_snap_ = true;
    std::string gone_;  // Name of the page that was just closed, for the transition.
    float mark_x_ = 0, mark_w_ = 0;
    float content_lit_ = 0.5f;
    int list_h_ = 200, list_w_ = 400;
    int focus_x_to_ = 0, focus_w_to_ = 400, focus_h_to_ = kRow + kApart;
    float focus_x_ = 0, focus_w_ = 400, focus_h_ = kRow + kApart;
    bool inside_ = false, visuals_ = false;
    void with_own(App& app, Act a) {
        if (own_->act(app, a) == OwnPage::Went::Back) leave_own(app);
    }
    void leave_own(App& app) { gone_ = trail(app).back(), own_ = nullptr, option_ = path_.back(), path_.pop_back(), turn_page(-1, true); }
    OwnPage* own_ = nullptr;
    bool editing_ = false;
    bool languages_open_ = false;
    int language_at_ = 0;
    float languages_out_ = 0, language_lit_ = 0;
    Entrance languages_in_;
    Canvas languages_layer_;
    TextEntry entry_;
    std::string entry_name_;
    float entry_since_ = 0;
    std::vector<fs::path> boxes_to_read_;
    std::vector<Image> boxes_;
    std::set<std::string> boxes_seen_;
    int boxes_have_ = -1, box_waited_ = 0;
    std::string boxes_of_;
    // Transition between the chips and the download progress of a card.
    struct CardTurn {
        bool working = false;
        float since = 1, shown = 0;
    };
    std::map<std::string, CardTurn> card_turn_;
    Canvas state_layer_;
    std::vector<Image> placeholders_;
    int placeholder_radius_ = -1;
    Image shelf_strip_, shelf_view_;
    float shelf_alpha_ = 0;
    int strip_w_ = 0, strip_h_ = 0;
    size_t strip_n_ = 0;
    bool armed_ = false;  // Waiting for a second press.
    HoldAsk ask_;
    bool deleting_ = false;
    int saves_ = 0;
    PadPreview pad_;
    bool pad_shown_ = false;
    // Receives the result of the file picker.
    std::function<void(App&, const std::string&)> waiting_;
    LookPicker picker_{LookPicker::Mode, 7};
    float chosen_ = 0, side_scroll_ = 0, list_scroll_ = 0, held_ = 0, choice_held_ = -1;
};

}  // namespace

std::unique_ptr<Screen> make_settings(App& app, std::string_view part, std::string_view option) {
    auto screen = std::make_unique<SettingsScreen>();
    screen->open_at(app, part, option);
    return screen;
}

}  // namespace catui
