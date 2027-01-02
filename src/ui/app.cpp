#include <map>
#include "ui/app.hpp"
#include "ui/avatar.hpp"
#include "ui/files.hpp"
#include "ui/switch_game.hpp"

#include <SDL3/SDL_platform.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>

#include "core/haptics.hpp"
#include "core/kept.hpp"
#include "core/launcher.hpp"
#include "core/profiles.hpp"
#include "gfx/present.hpp"
#include "ui/wallpaper.hpp"
#include "ui/widgets.hpp"

namespace catui {

const Theme& dark_theme() {
    static const Theme t{rgb(0x0f1116), rgb(0x161920), rgb(0x1a1d25), rgb(0x434854), rgb(0xa3aabb), rgb(0xf4f3f0), rgb(0x8d93a3), rgb(0x020306)};
    return t;
}
const Theme& light_theme() {
    static const Theme t{rgb(0xdfe3ee), rgb(0xd5dae7), rgb(0xf3f5fb), rgb(0xbcc3d3), rgb(0xffffff), rgb(0x252833), rgb(0x757c90), rgb(0x6d7690)};
    return t;
}

const std::vector<LanguageChoice>& languages() {
    static const std::vector<LanguageChoice> all = {
        {"pt", "português", nullptr, nullptr, true, false},  {"en", "english", nullptr, nullptr, false, false},
        {"zh", nullptr, "chinês", "chinese", false, true},  {"ja", nullptr, "japonês", "japanese", false, true},
        {"ru", nullptr, "russo", "russian", false, true},   {"uk", nullptr, "ucraniano", "ukrainian", false, true}};
    return all;
}

const std::vector<Tint>& tints() {
    static const std::vector<Tint> all = {
        {"graphite", "grafite", "graphite", 0},       {"blue", "azul", "blue", rgb(0x4a6cd4)},     {"purple", "roxo", "purple", rgb(0x8a3ff0), 2.6f},
        {"green", "verde", "green", rgb(0x3fa86a)},   {"teal", "oceano", "ocean", rgb(0x2aa0b0)},  {"brown", "café", "coffee", rgb(0xa8743f)},
        {"orange", "abóbora", "pumpkin", rgb(0xe8862a)}, {"pink", "rosa", "rose", rgb(0xd0507e)},
        {"violet", "violeta", "violet", rgb(0x6c34f7), 2.4f}, {"amethyst", "ametista", "amethyst", rgb(0xb832e0), 2}, {"lavender", "lavanda", "lavender", rgb(0x9a78fa), 2.1f},
        {"cherry", "cereja", "cherry", rgb(0xd8323c), 1.8f},
    };
    return all;
}

const Tint& tint_of(std::string_view id) {
    for (const Tint& t : tints())
        if (id == t.id) return t;
    return tints().front();
}

// Tints the theme. Backgrounds and lines get more color than text.
const Theme& theme_colors(bool dark, std::string_view tint) {
    static std::map<std::pair<bool, std::string>, Theme> made;
    const Tint& t = tint_of(tint);
    auto [it, fresh] = made.try_emplace({dark, t.id});
    if (fresh) {
        const Theme& b = dark ? dark_theme() : light_theme();
        if (!t.hue) it->second = b;
        else {
            auto lean = [&](Color c, float k) { return mix(c, t.hue, k) | 0xff000000u; };
            const float d = dark ? t.depth : 1 + (t.depth - 1) * 0.6f;
            it->second = dark ? Theme{lean(b.back, 0.1f * d), lean(b.pattern, 0.13f * d), lean(b.panel, 0.13f * d), lean(b.panel_light, 0.2f * d), lean(b.edge, 0.25f * d),
                                      lean(b.text, 0.03f), lean(b.dim, 0.2f / d), lean(b.shadow, 0.08f)}
                              : Theme{lean(b.back, 0.15f * d), lean(b.pattern, 0.19f * d), lean(b.panel, 0.05f * d), lean(b.panel_light, 0.22f * d), b.edge,
                                      lean(b.text, 0.12f), lean(b.dim, 0.25f), lean(b.shadow, 0.3f)};
        }
    }
    return it->second;
}

const std::vector<FocusColors>& focus_colors() {
    static const std::vector<FocusColors> all = {
        {"limão", "lime", rgb(0x4fd46a), rgb(0xffe352)},     {"oceano", "ocean", rgb(0x3fb8f0), rgb(0x7ff0d8)},
        {"chiclete", "bubblegum", rgb(0xf27ab0), rgb(0xb89cf0)}, {"pôr do sol", "sunset", rgb(0xff9a2e), rgb(0xffe352)},
        {"cereja", "cherry", rgb(0xe0504a), rgb(0xf27ab0)},  {"uva", "grape", rgb(0x9a6cf0), rgb(0x5fc2f0)},
        {"neve", "snow", rgb(0xe8ecf5), rgb(0xa3aabb)},          {"neon", "neon", rgb(0x8b3dff), rgb(0xf062ff)},
    };
    return all;
}

const std::vector<Corners>& corners() {
    static const std::vector<Corners> all = {{"retos", "square", 0}, {"suaves", "soft", 0.5f}, {"normais", "normal", 1}, {"redondos", "round", 1.7f}};
    return all;
}

const char* name_of(LookTab tab) {
    switch (tab) {
        case LookTab::Focus: return tr("foco", "focus");
        case LookTab::Home: return "home";
        case LookTab::Panel: return tr("painel", "panel");
        case LookTab::Button: return tr("botão", "button");
        case LookTab::Dock: return "dock";
        case LookTab::Alert: return tr("alerta", "alert");
        case LookTab::Notice: return tr("notificação", "notice");
        case LookTab::Profile: return tr("perfil", "profile");
        default: return tr("geral", "general");
    }
}
Look Look::calmer() const {
    Look l = *this;
    l.still = true;
    l.speed = 0, l.zoom = 0, l.floating = 0, l.drift = 0, l.bounce = 0, l.opening = 0.3f;
    l.version += 1 << 21;
    return l;
}

const Theme& App::theme() const {
    static thread_local Theme worn;
    worn = theme_colors(settings.dark, settings.tint);
    if (settings.text_color) {
        worn.text = settings.text_color == 1 ? rgb(0xffffff) : rgb(0x000000);
        worn.dim = mix(worn.text, worn.panel, 0.3f);
    }
    return worn;
}

Look Look::lighter() const {
    Look l = *this;
    l.still = true;
    l.speed = 0, l.halo = 0, l.room = 0, l.zoom = 0, l.floating = 0, l.drift = 0, l.bounce = 0, l.opening = 0.3f;
    l.material = 0, l.glass_blur = 0, l.refraction = 0, l.sheen = 0;
    l.version += 1 << 20;  // Make sure cached drawings are updated.
    return l;
}

void App::wear_look() {
    look = settings.low_end ? settings.look.lighter() : settings.reduce_motion ? settings.look.calmer() : settings.look;
    for (float Look::*size : {&Look::dock_size, &Look::dock_lift, &Look::dock_radius, &Look::dock_gap}) look.*size *= dock_sizes()[size_t(settings.dock)].scale;
    set_still(look.still);
}

const std::vector<LookSetting>& look_settings() {
    static const std::vector<LookSetting> all = {
        {LookTab::Focus, "speed", "velocidade", "speed", &Look::speed, 0, 1},
        {LookTab::Focus, "halo", "luz em volta", "light around", &Look::halo, 0, 3},
        {LookTab::Focus, "zoom", "zoom da imagem", "picture zoom", &Look::zoom, 0, 0.4f},
        {LookTab::Focus, "floating", "flutuar", "floating", &Look::floating, 0, 10},
        {LookTab::Home, "room", "luz do fundo", "wall light", &Look::room, 0, 2},
        {LookTab::Home, "drift", "velocidade das ondas", "wave speed", &Look::drift, 0, 20},
        {LookTab::Home, "tile_radius", "raio do ícone", "tile radius", &Look::tile_radius, 0, 24},
        {LookTab::Home, "melt", "borda da capa", "cover edge", &Look::melt, 0, 1.25f},
        {LookTab::Home, "bubble_time", "tempo do nome", "name time", &Look::bubble_time, 0.5f, 8},
        {LookTab::Panel, "panel_radius", "raio", "radius", &Look::panel_radius, 0, 24},
        {LookTab::Panel, "glass", "vidro", "glass", &Look::glass, 0, 1},
        {LookTab::Panel, "front_glass", "vidro da frente", "front glass", &Look::front_glass, 0, 1},
        {LookTab::Panel, "shadow", "sombra", "shadow", &Look::shadow, 0, 3},
        {LookTab::Panel, "material", "material", "material", &Look::material, 0, 2},
        {LookTab::Panel, "clear_glass", "vidro claro", "clear glass", &Look::clear_glass, 0, 1},
        {LookTab::Panel, "glass_blur", "desfoque", "blur", &Look::glass_blur, 0, 16},
        {LookTab::Panel, "refraction", "refração", "refraction", &Look::refraction, 0, 3},
        {LookTab::Panel, "sheen", "brilho da borda", "rim light", &Look::sheen, 0, 3},
        {LookTab::Button, "key_radius", "raio", "radius", &Look::key_radius, 0, 8},
        {LookTab::Button, "prompt_size", "ícones", "icons", &Look::prompt_size, 1, 2},
        {LookTab::Dock, "dock_size", "tamanho", "size", &Look::dock_size, 20, 48},
        {LookTab::Dock, "dock_zoom", "zoom", "zoom", &Look::dock_zoom, 1, 1.8f},
        {LookTab::Dock, "dock_lift", "salto", "lift", &Look::dock_lift, 0, 30},
        {LookTab::Dock, "dock_radius", "raio", "radius", &Look::dock_radius, 0, 40},
        {LookTab::Dock, "dock_gap", "espaço", "gap", &Look::dock_gap, 0, 16},
        {LookTab::Alert, "alert_time", "tempo", "time", &Look::alert_time, 1, 8},
        {LookTab::Notice, "notice_time", "tempo", "time", &Look::notice_time, 1, 10},
        {LookTab::General, "roundness", "arredondado", "roundness", &Look::roundness, 0, 2},
        {LookTab::General, "opening", "abertura", "opening", &Look::opening, 0.3f, 3},
        {LookTab::General, "bounce", "quique", "bounce", &Look::bounce, 0, 6},
        {LookTab::General, "game_radius", "cantos do jogo", "game corners", &Look::game_radius, 0, 40},
    };
    return all;
}
static std::string hex(Color c) {
    char text[8];
    std::snprintf(text, sizeof text, "#%02x%02x%02x", c & 255, c >> 8 & 255, c >> 16 & 255);
    return text;
}
static Color from_hex(const std::string& s, Color otherwise) {
    unsigned value;
    return s.size() == 7 && std::sscanf(s.c_str(), "#%6x", &value) == 1 ? rgb(value) : otherwise;
}

// Only writes the values that differ from `base`.
static Json look_json(const Look& look, const Look& base) {
    Json j = Json::object();
    if (look.accent != base.accent) j["accent"] = hex(look.accent);
    if (look.accent_to != base.accent_to) j["accent_to"] = hex(look.accent_to);
    for (const LookSetting& s : look_settings())
        if (look.*s.value != base.*s.value) j[s.id] = std::round(double(look.*s.value) * 1000) / 1000;
    return j;
}
const std::vector<DockSize>& dock_sizes() {
    static const std::vector<DockSize> all = {{"pequena", "small", 0.85f}, {"média", "medium", 1}, {"grande", "large", 1.35f}, {"enorme", "huge", 1.7f}};
    return all;
}

const std::vector<int>& interface_scales() {
    static const std::vector<int> all = {90, 100, 115, 133};
    return all;
}

static void read_look(const Json& saved, Look& look) {
    look.accent = from_hex(saved["accent"].str_or(""), look.accent);
    look.accent_to = from_hex(saved["accent_to"].str_or(""), look.accent_to);
    for (const LookSetting& s : look_settings()) look.*s.value = std::clamp(float(saved[s.id].as_number(double(look.*s.value))), s.least, s.most);
}
static fs::path defaults_path() {  // CATUI_LOOK overrides the path. Used by the tests.
    const char* other = std::getenv("CATUI_LOOK");
    return other && *other ? fs::path(other) : asset_path("look.json");
}

void Settings::save_defaults() {
    std::string text = look_json(defaults, Look{}).dump(2) + "\n";
    if (!write_file(defaults_path(), text.data(), text.size())) log("%s: not written", defaults_path().string().c_str());
    save();
}

static bool dark_in(const Json& me) { return me["theme"].str_or("dark") != "light"; }

const Theme& theme_of(const Profile& p) {
    const Json me = read_kept(profile_folder(p) / "config.json");
    return theme_colors(dark_in(me), me["tint"].str_or(""));
}

static constexpr const char* kLibraryModes[] = {"classic", "accordion", "horizontal"};
const char* library_mode_name(LibraryMode mode) {
    return mode == LibraryMode::Accordion ? tr("sanfona", "accordion") : mode == LibraryMode::Horizontal ? "horizontal" : tr("clássico", "classic");
}

void Settings::wear(bool in) {
    const int version = look.version;
    inside = in, look = defaults;
    const Json me = in ? read_kept(profile_config_dir() / "config.json") : Json::object();
    dark = dark_in(me);
    tint = tint_of(me["tint"].str_or("")).id;
    screen_keyboard = me["screen_keyboard"].as_bool(true);  // Always on without a profile.
    low_end = me["low_end"].as_bool(false);
    adaptive_text = me["adaptive_text"].as_bool(false);
    text_color = std::clamp(int(me["text_color"].as_number(0)), 0, 2), colorblind = std::clamp(int(me["colorblind"].as_number(0)), 0, 3);
    home_peek = me["home_peek"].as_bool(false);
    library = LibraryMode::Classic;
    for (int i = 0; i < int(LibraryMode::Count); ++i)
        if (me["library"].str_or("") == kLibraryModes[i]) library = LibraryMode(i);
    reduce_motion = me["reduce_motion"].as_bool(false), strong_focus = me["strong_focus"].as_bool(false);
    bubble_on = me["bubble_on"].as_bool(true), bubble_opacity = std::clamp(float(me["bubble_opacity"].as_number(1)), 0.1f, 1.f);
    bubble_stay = std::clamp(int(me["bubble_stay"].as_number(0)), 0, 5), bubble_wait = std::clamp(int(me["bubble_wait"].as_number(1)), 0, 2);
    const Json& paper = me["wallpaper"];
    wallpaper = {};
    wallpaper.file = paper["file"].str_or("");
    if (paper.has("fit")) wallpaper.motion = media_of(paper).motion;
    wallpaper.veil = std::clamp(int(paper["veil"].as_number(30)) / Wallpaper::kVeilStep * Wallpaper::kVeilStep, 0, Wallpaper::kVeilMost);
    if (paper["mine"].is_array())
        for (const Json& f : paper["mine"].arr()) wallpaper.mine.emplace_back(f.str_or(""));
    read_look(me["look"], look);
    look.version = version + 1;
}

void Settings::load() {
    defaults = Look{};
    try {
        if (std::string text = read_text(defaults_path()); !text.empty()) read_look(Json::parse(text), defaults);
    } catch (const std::exception& e) {
        log("look.json: %s", e.what());
    }
    shipped = defaults;
    // config.json of this computer (folders, sound, window) and of the profile (look, language). A
    // root profile uses the same file for both.
    const Json j = computer = read_kept(config_dir() / "config.json");
    const Json me = profile_config_dir() == config_dir() ? j : read_kept(profile_config_dir() / "config.json");
    wear(inside);
    std::string language = me["language"].str_or("");
    portuguese = language.empty() ? system_portuguese() : language == "pt";
    set_portuguese(portuguese);
    fullscreen = j["fullscreen"].as_bool(false);
    volume = float(j["volume"].as_number(0.8));
    music_volume = float(j["music_volume"].as_number(1)), interface_volume = float(j["interface_volume"].as_number(1));
    games_volume = float(j["games_volume"].as_number(1));
    scale = int(j["scale"].as_number(100));
    if (std::find(interface_scales().begin(), interface_scales().end(), scale) == interface_scales().end()) scale = 100;
    dock = std::clamp(int(j["dock"].as_number(kDockSize)), 0, int(dock_sizes().size()) - 1);
    vibration = std::clamp(int(j["vibration"].as_number(2)), 0, 3);
    files_grid = j["files_grid"].as_bool(false), files_hidden = j["files_hidden"].as_bool(false), files_order = std::clamp(int(j["files_order"].as_number(0)), 0, 3);
    system_picker = j["system_picker"].as_bool(false);
    const std::string user = user_name();
    player = me["player"].str_or(user.empty() ? tr("jogador", "player") : user);
    prompts = me["inputs"].str_or(kDefaultPrompts), sounds = me["sounds"].str_or("");
    notice_corner = std::clamp(int(me["notices"].as_number(0)), 0, int(Corner::Count) - 1);
    refuses = int(me["refuses"].as_number(0)) & kAllRefuses;
    status = Status(std::clamp(int(me["status"].as_number(0)), 0, int(Status::Count) - 1));
    in_game = InGame(std::clamp(int(me["bubble_in_game"].as_number(0)), 0, int(InGame::Count) - 1));
    games_own.clear();
    if (me["games_own"].is_object())
        for (auto& [game, kept] : me["games_own"].obj()) {
            if (!kept.is_object()) continue;
            GameOwn own;
            if (const Json& screen = kept["screen"]; screen.is_object()) {
                own.viewed = true;
                for (const FitName& f : fit_names())
                    if (screen["fit"].str_or("") == f.id) own.view.fit = f.fit;
                own.view.size = std::clamp(int(screen["size"].as_number(kFitSizes.fallback)), kFitSizes.least, kFitSizes.most);
                if (screen["fit"].str_or("") == "whole") own.view.size = kFitSizes.most;  // from an older version
            }
            own.hide_mouse = kept["hide_mouse"].as_bool(false), own.cloud = kept["cloud"].as_bool(true);
            own.achievements = kept["achievements"].as_bool(true), own.encore = kept["encore"].as_bool(false), own.unofficial = kept["unofficial"].as_bool(false);
            if (kept.has("console_body")) own.body = kept["console_body"].as_bool(true);
            if (const Json& l = kept["lossless"]; l.is_object()) {
                FrameGenLook& look = own.lossless;
                look.on = l["on"].as_bool(false), look.adaptive = l["adaptive"].as_bool(false), look.performance = l["performance"].as_bool(look.performance);
                look.multiplier = std::clamp(int(l["multiplier"].as_number(2)), 2, FrameGenLook::kMost), look.target = std::clamp(int(l["target"].as_number(0)), 0, 1000);
                look.limit = std::clamp(int(l["limit"].as_number(0)), 0, 1000), look.model = l["model"].as_number(look.model) == 3 ? 3 : 4;
                look.flow = std::clamp(int(l["flow"].as_number(100)), FrameGenLook::kFlowLeast, 100);
            }
            if (const Json& filter = kept["filter"]; filter.is_object())
                own.filter = {filter["id"].str_or(""), std::clamp(float(filter["strength"].as_number(0.75)), 0.f, 1.f)};
            if (kept["options"].is_object())
                for (auto& [key, value] : kept["options"].obj()) own.options[key] = value.str_or("");
            if (!own.empty()) games_own[game] = std::move(own);
        }
    core_options.clear();
    if (me["core_options"].is_object())
        for (auto& [core, chosen] : me["core_options"].obj())
            if (chosen.is_object())
                for (auto& [key, value] : chosen.obj()) core_options[core][key] = value.str_or("");
    game_cores.clear();
    if (me["game_cores"].is_object())
        for (auto& [game, core] : me["game_cores"].obj()) game_cores[game] = core.str_or("");
    pad_order.clear();
    if (j["pad_order"].is_array())
        for (const Json& id : j["pad_order"].arr()) pad_order.push_back(id.str_or(""));
    nintendo_face = me["face_buttons"].str_or("") == "nintendo";
    mappings.clear();
    if (me["mappings"].is_object())
        for (auto& [runner, buttons] : me["mappings"].obj()) {
            Mapping m = Mapping::standard();
            for (int b = 0; b < int(Pad::Count) && buttons.is_object(); ++b)
                if (const Json& one = buttons[name_of(Pad(b))]; one.is_object()) {
                    m.pad[size_t(b)] = int(one["pad"].as_number(m.pad[size_t(b)]));
                    m.key[size_t(b)] = int(one["key"].as_number(m.key[size_t(b)]));
                }
            if (!(m == Mapping::standard())) mappings[runner] = m;
        }
    const Json& panel = me["game_panel"];
    game_panel.left = panel["side"].str_or("right") == "left";
    game_panel.blur = panel["blur"].as_bool(true);
    game_panel.opacity = std::clamp(float(panel["opacity"].as_number(1)), 0.4f, 1.f);
    const Json& over = me["stats"];
    stats = {};
    stats.on = over["on"].as_bool(false), stats.bar = over["bar"].as_bool(false);
    stats.back = std::clamp(float(over["back"].as_number(double(stats.back))), 0.f, 1.f);
    for (int i = 0; i < Stats::kPlaces; ++i)
        if (over["place"].str_or("") == stats_place(i).id) stats.place = i;
    for (size_t i = 0; i < stats.shown.size(); ++i) stats.shown[i] = over["shown"][name_of(Stat(i)).id].as_bool(stats.shown[i]);
    const Json& together = me["party_overlay"];
    const Json& fingers = j["touch"];
    touch = {};
    for (int i = 0; i < int(TouchLook::Show::Count); ++i)
        if (fingers["show"].str_or("") == name_of(TouchLook::Show(i))) touch.show = TouchLook::Show(i);
    touch.body = fingers["body"].as_bool(touch.body);
    touch.opacity = std::clamp(int(fingers["opacity"].as_number(touch.opacity)), TouchLook::kFaintest, 100);
    touch.size = std::clamp(int(fingers["size"].as_number(touch.size)), TouchLook::kSmallest, TouchLook::kLargest);
    party_look = {};
    party_look.on = together["on"].as_bool(party_look.on);
    party_look.signal = together["signal"].as_bool(party_look.signal), party_look.balloons = together["balloons"].as_bool(party_look.balloons);
    party_look.key = int(together["key"].as_number(party_look.key)), party_look.equal = together["equal"].as_bool(party_look.equal);
    for (int i = 0; i < Stats::kPlaces; ++i)
        if (stats_place(i).x && together["place"].str_or("") == stats_place(i).id) party_look.place = i;
    auto folders = [&](const char* key, std::vector<fs::path>& out) {
        out.clear();
        if (j[key].is_array())
            for (const Json& f : j[key].arr()) out.emplace_back(f.str_or(""));
        return j[key].is_array();
    };
    const bool games_known = folders("games", game_folders);
    folders("pc_games", pc_games);
    proton = j["proton"].str_or("");
    iidb_key = j["iidb_key"].str_or("");
    own_iidb_key = me["own_iidb_key"].is_string() ? std::optional(me["own_iidb_key"].as_string()) : std::nullopt;
    launchbox = j["launchbox"].as_bool(false);
    steam = j["steam"].as_bool(false), steam_art = j["steam_art"].as_bool(true), steam_opens = j["steam_opens"].as_bool(true), steam_folder = j["steam_folder"].str_or("");
    updates = j["updates"].as_bool(true);
    discord = me["discord"].as_bool(true), cloud_saves = me["cloud_saves"].as_bool(true);
    const Json& earning = me["achievements"];
    achievements = {earning["hardcore"].as_bool(false)};
    achievement_news = {earning["won"].as_bool(true), earning["progress"].as_bool(true), earning["challenges"].as_bool(true), earning["boards"].as_bool(true), earning["sound"].as_bool(true)};
    lossless_file = j["lossless_dll"].str_or("");
    cores.clear();
    const bool cores_known = j["cores"].is_array() && (j["cores"].arr().empty() || j["cores"].arr().front().is_object());
    if (cores_known)
        for (const Json& c : j["cores"].arr()) cores.push_back({c["id"].str_or(""), c["path"].str_or(""), c["games"].str_or(""), {}});
    std::error_code ec;
    if (games_known && cores_known) return;

    // First start: add common ROM folders (EmuDeck, RetroPie, ~/roms) that exist and are not inside
    // another one. ~/Games is skipped, since it may contain a whole Steam library.
    if (!games_known) {
        const fs::path home = home_dir();
        for (const fs::path& place : {home / "roms", home / "ROMs", home / "Roms", home / "Emulation/roms", home / "RetroPie/roms",
                                      home / "catui-externals/roms", data_dir() / "roms"}) {
            if (!fs::is_directory(place, ec)) continue;
            const fs::path real = fs::weakly_canonical(place, ec);
            const bool inside = std::any_of(game_folders.begin(), game_folders.end(), [&](const fs::path& f) {
                const fs::path there = fs::weakly_canonical(f, ec);
                const auto [end, _] = std::mismatch(there.begin(), there.end(), real.begin(), real.end());
                // "roms" and "ROMs" may be the same folder (Windows, Android).
                return end == there.end() || fs::equivalent(f, place, ec);
            });
            if (!inside) game_folders.push_back(place);
        }
    }
    save();
}

const std::vector<FitName>& fit_names() {
    static const std::vector<FitName> all = {
        {Fit::Adjust, "adjust", "ajustar", "adjust"},
        {Fit::Fill, "fill", "preencher", "fill"},
    };
    return all;
}

const GameOption* lossless_option(const GameOptions* options, std::string_view end) {
    if (options)
        for (const GameOption& o : options->all)
            if (o.group == kLosslessGroup && o.key.ends_with(end)) return &o;
    return nullptr;
}

bool core_generates(const GameOptions* options, const FrameGenLook& look) {
    return !look.dll.empty() && lossless_option(options, "_frame_gen") && lossless_has(look.dll, 3) && lossless_model(look.dll, look.model) == 3;
}

int option_number(const std::string& value) { return says_yes(value) ? 1 : std::atoi(value.c_str()); }

std::vector<std::pair<std::string, std::string>> core_lossless(const GameOptions& options, const FrameGenLook& look, double refresh) {
    std::vector<std::pair<std::string, std::string>> out;
    const bool on = look.on && core_generates(&options, look);
    auto set = [&](std::string_view end, int wanted) {
        const GameOption* const o = lossless_option(&options, end);
        if (!o) return;
        int least = INT_MAX;
        std::string best;
        for (const auto& [value, _] : o->values) {
            const int away = std::abs((value == "auto" ? 100 : option_number(value)) - wanted);
            if (away < least) least = away, best = value;
        }
        out.push_back({o->key, best});
    };
    set("_frame_gen", !on ? 0 : look.adaptive ? 2 : look.multiplier);
    if (!on) return out;
    set("_frame_gen_target", !look.adaptive ? 0 : look.target ? look.target : int(std::lround(refresh)));
    set("_frame_gen_flow", look.flow);
    return out;
}

bool Screen::fast_screen(const App& app) const { return !app.settings.low_end; }

GameView Settings::view(const Game& g, GameShape shape) const {
    const auto it = games_own.find(g.path.string());
    GameView out{Fit::Adjust, shape == GameShape::Console ? kFitSizes.fallback : kFitSizes.most};
    if (it != games_own.end() && it->second.viewed) out = it->second.view;
    if (shape == GameShape::Program) out.size = kFitSizes.most;
    return out;
}

// Changes the settings of a game, removing the entry if everything is back to default.
template <class F>
static void change_own(std::map<std::string, Settings::GameOwn>& all, const Game& g, F change) {
    Settings::GameOwn& own = all[g.path.string()];
    change(own);
    if (own.empty()) all.erase(g.path.string());
}

void Settings::set_view(const Game& g, std::optional<GameView> view) {
    if (view) view->size = std::clamp(view->size, kFitSizes.least, kFitSizes.most);
    change_own(games_own, g, [&](GameOwn& own) { own.viewed = view.has_value(), own.view = view.value_or(GameView{}); });
    save();
}

FrameGenLook Settings::lossless(const Game& g) const {
    const auto it = games_own.find(g.path.string());
    return it == games_own.end() ? FrameGenLook{} : it->second.lossless;
}
void Settings::set_lossless(const Game& g, const FrameGenLook& look) {
    change_own(games_own, g, [&](GameOwn& own) { own.lossless = look, own.lossless.dll.clear(); });
    save();
}

GameFilter Settings::filter(const Game& g) const {
    const auto it = games_own.find(g.path.string());
    return it == games_own.end() ? GameFilter{} : it->second.filter;
}

void Settings::set_filter(const Game& g, const GameFilter& filter) {
    change_own(games_own, g, [&](GameOwn& own) { own.filter = filter; });
    save();
}

bool Settings::hides_mouse(const Game& g) const {
    const auto it = games_own.find(g.path.string());
    return it != games_own.end() && it->second.hide_mouse;
}

bool Settings::cloud_save(const std::string& game) const {
    const auto it = games_own.find(game);
    return it == games_own.end() || it->second.cloud;
}

void Settings::set_cloud_save(const Game& g, bool on) {
    change_own(games_own, g, [&](GameOwn& own) { own.cloud = on; });
    save();
}

bool Settings::earns(const std::string& game, bool GameOwn::* what) const {
    const auto it = games_own.find(game);
    return it == games_own.end() ? GameOwn{}.*what : it->second.*what;
}

void Settings::set_earns(const Game& g, bool GameOwn::* what, bool on) {
    change_own(games_own, g, [&](GameOwn& own) { own.*what = on; });
    save();
}

void Settings::set_hide_mouse(const Game& g, bool hide) {
    change_own(games_own, g, [&](GameOwn& own) { own.hide_mouse = hide; });
    save();
}

bool Settings::console_body(const Game& g) const {
    const auto it = games_own.find(g.path.string());
    return it != games_own.end() && it->second.body ? *it->second.body : touch.body;
}
void Settings::set_console_body(const Game& g, bool on) {
    change_own(games_own, g, [&](GameOwn& own) { own.body = on == touch.body ? std::nullopt : std::optional(on); });
    save();
}

std::string Settings::option(const Game& g, const std::string& runner, const GameOption& o) const {
    if (const auto it = games_own.find(g.path.string()); it != games_own.end())
        if (const auto at = it->second.options.find(o.key); at != it->second.options.end()) return at->second;
    return option(runner, o);
}

void Settings::choose_option(const Game& g, const std::string& runner, const GameOption& o, const std::string& value) {
    const bool shared = value == option(runner, o);
    change_own(games_own, g, [&](GameOwn& own) { shared ? void(own.options.erase(o.key)) : void(own.options[o.key] = value); });
    save();
}

std::map<std::string, std::string> Settings::options(const Game& g, const std::string& runner) const {
    std::map<std::string, std::string> all;
    if (const auto it = core_options.find(runner); it != core_options.end()) all = it->second;
    if (const auto it = games_own.find(g.path.string()); it != games_own.end())
        for (const auto& [key, value] : it->second.options) all[key] = value;
    return all;
}

std::string Settings::option(const std::string& core, const GameOption& o) const {
    if (const auto c = core_options.find(core); c != core_options.end())
        if (const auto it = c->second.find(o.key); it != c->second.end()) return it->second;
    return o.fallback;
}

void Settings::choose_option(const std::string& core, const GameOption& o, const std::string& value) {
    auto& chosen = core_options[core];
    if (value == o.fallback) chosen.erase(o.key);
    else chosen[o.key] = value;
    if (chosen.empty()) core_options.erase(core);
    save();
}

const Mapping& Settings::mapping(const std::string& runner) const {
    const auto it = mappings.find(runner);
    return it == mappings.end() ? Mapping::standard() : it->second;
}

void Settings::controls(Input& input) const { input.order = pad_order, input.nintendo = nintendo_face; }

// Files of the profile and of the computer. A root profile uses the same one.
static fs::path config_of(bool profile) { return (profile ? profile_config_dir() : config_dir()) / "config.json"; }
static constexpr const char* kSharedByProfile[] = {"theme", "tint", "library", "adaptive_text", "text_color", "colorblind", "reduce_motion", "strong_focus", "bubble_on", "bubble_opacity", "bubble_stay", "bubble_wait",
                                                   "bubble_in_game", "language", "inputs", "sounds", "notices", "discord", "achievements", "face_buttons", "mappings", "game_panel", "stats", "party_overlay", "home_peek", "cloud_saves"};
static constexpr const char* kSharedByComputer[] = {"launchbox", "updates"};
static constexpr const char* kDeviceByProfile[] = {"low_end", "screen_keyboard", "core_options", "status"};
static constexpr const char* kDeviceByComputer[] = {"volume", "music_volume", "interface_volume", "games_volume", "steam", "steam_art", "steam_opens"};

template <class Keys>
static void copy_keys(const Json& from, Json& to, const Keys& keys) {
    for (const char* key : keys)
        if (from.has(key)) to[key] = from[key];
}

Json Settings::shared(bool alone) const {
    const Json me = read_kept(config_of(true)), j = read_kept(config_of(false));
    Json out = Json::object();
    copy_keys(me, out, kSharedByProfile), copy_keys(j, out, kSharedByComputer);
    out["look"] = me["look"].is_object() ? me["look"] : Json::object();  // Only written if it was changed.
    if (own_iidb_key) out["iidb_key"] = *own_iidb_key;
    else if (alone && !iidb_key.empty()) out["iidb_key"] = iidb_key;
    return out;
}

Json Settings::shared_device() {
    Json out = Json::object();
    copy_keys(read_kept(config_of(true)), out, kDeviceByProfile), copy_keys(read_kept(config_of(false)), out, kDeviceByComputer);
    return out;
}

void Settings::take(const Json& shared, const Json& device) {
    Json me = read_kept(config_of(true));
    copy_keys(shared, me, kSharedByProfile), copy_keys(device, me, kDeviceByProfile);
    if (shared["look"].is_object()) me["look"] = shared["look"];
    const std::string key = shared["iidb_key"].str_or("");
    const bool same = iidb_key.empty() || (own_iidb_key && iidb_key == *own_iidb_key);
    if (shared["iidb_key"].is_string()) me["own_iidb_key"] = key;
    const bool apart = profile_config_dir() != config_dir();
    Json j = apart ? read_kept(config_of(false)) : me;
    copy_keys(shared, j, kSharedByComputer), copy_keys(device, j, kDeviceByComputer);
    if (shared["iidb_key"].is_string() && same) j["iidb_key"] = key;
    if (apart) write_kept(config_of(true), me);
    write_kept(config_of(false), j);
    const bool full = fullscreen;  // The window already has it.
    load(), fullscreen = full;
}

void Settings::save() const {
    ++changes;
    const bool apart = profile_config_dir() != config_dir();
    Json me = Json::object();
    me["theme"] = dark ? "dark" : "light";
    me["tint"] = tint;
    me["screen_keyboard"] = screen_keyboard, me["adaptive_text"] = adaptive_text, me["low_end"] = low_end;
    me["home_peek"] = home_peek, me["library"] = kLibraryModes[int(library)];
    me["text_color"] = text_color, me["colorblind"] = colorblind, me["reduce_motion"] = reduce_motion, me["strong_focus"] = strong_focus;
    me["bubble_on"] = bubble_on, me["bubble_opacity"] = bubble_opacity, me["bubble_stay"] = bubble_stay, me["bubble_wait"] = bubble_wait;
    me["language"] = portuguese ? "pt" : "en";
    me["player"] = player;
    me["inputs"] = prompts, me["sounds"] = sounds;
    me["notices"] = notice_corner, me["status"] = int(status), me["refuses"] = refuses, me["bubble_in_game"] = int(in_game);
    if (!wallpaper.file.empty() || !wallpaper.mine.empty()) {
        Json media = Json::object(), paper = Json::object();
        write_media(media, Media{{}, wallpaper.motion});
        for (const char* key : {"fit", "loop", "speed"}) paper[key] = media[key];
        paper["file"] = wallpaper.file.string(), paper["veil"] = wallpaper.veil;
        paper["mine"] = Json::array();
        for (const fs::path& f : wallpaper.mine) paper["mine"].push(f.string());
        me["wallpaper"] = paper;
    }
    me["games_own"] = Json::object();
    for (const auto& [game, own] : games_own) {
        Json kept = Json::object();
        if (own.viewed) {
            Json screen = Json::object();
            for (const FitName& f : fit_names())
                if (f.fit == own.view.fit) screen["fit"] = f.id;
            screen["size"] = own.view.size;
            kept["screen"] = screen;
        }
        if (own.hide_mouse) kept["hide_mouse"] = true;
        if (!own.cloud) kept["cloud"] = false;
        if (!own.achievements) kept["achievements"] = false;
        if (own.encore) kept["encore"] = true;
        if (own.unofficial) kept["unofficial"] = true;
        if (own.body) kept["console_body"] = *own.body;
        if (const FrameGenLook& look = own.lossless; look != FrameGenLook{}) {
            Json l = Json::object();
            l["on"] = look.on, l["adaptive"] = look.adaptive, l["multiplier"] = look.multiplier, l["target"] = look.target;
            l["flow"] = look.flow, l["performance"] = look.performance, l["limit"] = look.limit, l["model"] = look.model;
            kept["lossless"] = l;
        }
        if (!own.filter.id.empty()) {
            kept["filter"] = Json::object();
            kept["filter"]["id"] = own.filter.id, kept["filter"]["strength"] = double(own.filter.strength);
        }
        if (!own.options.empty()) {
            kept["options"] = Json::object();
            for (const auto& [key, value] : own.options) kept["options"][key] = value;
        }
        me["games_own"][game] = kept;
    }
    me["core_options"] = Json::object();
    for (const auto& [core, chosen] : core_options) {
        if (chosen.empty()) continue;
        me["core_options"][core] = Json::object();
        for (const auto& [key, value] : chosen) me["core_options"][core][key] = value;
    }
    me["game_cores"] = Json::object();
    for (const auto& [game, core] : game_cores) me["game_cores"][game] = core;
    me["discord"] = discord, me["cloud_saves"] = cloud_saves;
    Json earning = Json::object();
    earning["hardcore"] = achievements.hardcore, earning["won"] = achievement_news.won;
    earning["progress"] = achievement_news.progress, earning["challenges"] = achievement_news.challenges, earning["boards"] = achievement_news.boards, earning["sound"] = achievement_news.sound;
    me["achievements"] = earning;
    me["face_buttons"] = nintendo_face ? "nintendo" : "standard";
    me["mappings"] = Json::object();
    for (const auto& [runner, m] : mappings) {
        Json buttons = Json::object();
        const Mapping& standard = Mapping::standard();
        for (int b = 0; b < int(Pad::Count); ++b)
            if (m.pad[size_t(b)] != standard.pad[size_t(b)] || m.key[size_t(b)] != standard.key[size_t(b)]) {
                Json one = Json::object();
                one["pad"] = m.pad[size_t(b)], one["key"] = m.key[size_t(b)];
                buttons[name_of(Pad(b))] = one;
            }
        if (buttons.size()) me["mappings"][runner] = buttons;
    }
    me["game_panel"] = Json::object();
    me["game_panel"]["side"] = game_panel.left ? "left" : "right";
    me["game_panel"]["blur"] = game_panel.blur;
    me["game_panel"]["opacity"] = game_panel.opacity;
    Json over = Json::object();
    over["on"] = stats.on, over["bar"] = stats.bar, over["back"] = stats.back, over["place"] = stats_place(stats.place).id;
    over["shown"] = Json::object();
    for (size_t i = 0; i < stats.shown.size(); ++i) over["shown"][name_of(Stat(i)).id] = bool(stats.shown[i]);
    me["stats"] = over;
    Json together = Json::object();
    together["on"] = party_look.on, together["signal"] = party_look.signal, together["balloons"] = party_look.balloons;
    together["key"] = party_look.key, together["equal"] = party_look.equal, together["place"] = stats_place(party_look.place).id;
    me["party_overlay"] = together;
    if (Json mine = look_json(look, defaults); mine.size()) me["look"] = mine;
    if (own_iidb_key) me["own_iidb_key"] = *own_iidb_key;
    if (apart && inside) {
        write_kept(profile_config_dir() / "config.json", me);
    }
    // A root profile also uses this file, so keep its values if another profile is active.
    Json j = apart || !inside ? read_kept(config_dir() / "config.json") : me;
    j["fullscreen"] = fullscreen;
    j["volume"] = volume;
    j["music_volume"] = music_volume, j["interface_volume"] = interface_volume, j["games_volume"] = games_volume, j["vibration"] = vibration, j["dock"] = dock, j["scale"] = scale;
    j["files_grid"] = files_grid, j["files_hidden"] = files_hidden, j["files_order"] = files_order, j["system_picker"] = system_picker;
    j["touch"] = Json::object();
    j["touch"]["show"] = name_of(touch.show), j["touch"]["body"] = touch.body, j["touch"]["opacity"] = touch.opacity, j["touch"]["size"] = touch.size;
    j["pad_order"] = Json::array();
    for (const std::string& id : pad_order) j["pad_order"].push(id);
    j["games"] = Json::array();
    j["cores"] = Json::array();
    for (const fs::path& f : game_folders) j["games"].push(f.string());
    j["pc_games"] = Json::array();
    for (const fs::path& f : pc_games) j["pc_games"].push(f.string());
    j["proton"] = proton;
    j["iidb_key"] = iidb_key;
    j["launchbox"] = launchbox;
    j["steam"] = steam, j["steam_art"] = steam_art, j["steam_opens"] = steam_opens, j["steam_folder"] = steam_folder.string();
    j["updates"] = updates;
    j["lossless_dll"] = lossless_file.string();
    for (const Core& c : cores) {
        Json one = Json::object();
        one["id"] = c.id, one["path"] = c.path.string();
        if (!c.games.empty()) one["games"] = c.games.string();
        j["cores"].push(one);
    }
    Json now = read_kept(config_dir() / "config.json");
    for (const auto& [key, value] : j.obj())
        if (!now.has(key) || !computer.has(key) || std::as_const(computer)[key].dump() != value.dump()) now[key] = value;
    if (computer.is_object())
        for (const auto& [key, value] : computer.obj())
            if (!j.has(key)) now.obj().erase(key);
    computer = std::move(j);
    write_kept(config_dir() / "config.json", now);
}

App::~App() = default;

App::App(bool visible) : guest(visible ? guest_name() : "guest4334"), switch_game(std::make_unique<SwitchGame>()), visible(visible) {
    animations.make_apart(visible);
    art.read_apart(visible);
    library.read_apart(visible);
    profiles.load();
    // Write the file, so the next start doesn't treat this as an install from before profiles.
    if (profiles.empty()) profiles.save();
    settings.load();
    steam.set(settings.steam, settings.steam_folder, settings.steam_art);  // Reads beside the rest of the start.
    settings.controls(input);
    if (const Profile* p = profiles.active()) settings.player = p->name;
    guide.load("sprites/catui_pet/guide");
    guide_run.load("sprites/catui_pet/run");
    wear_mods();
    if (visible) {
        library.patience = std::chrono::milliseconds(1500);  // the window waits for this
        mixer.open();
        mixer.set_volume(settings.volume);
        mixer.set_levels(settings.music_volume, settings.interface_volume, settings.games_volume);
    }
    steam.wait(library.patience);
    rescan();
    // load the assets into the disk cache
    if (visible)
        assets_.add([this] {
            std::error_code ec;
            for (fs::recursive_directory_iterator it(asset_path(""), ec), end; !ec && it != end; it.increment(ec))
                if (std::error_code failed; it->is_regular_file(failed)) assets_.add([file = it->path()] { read_file(file); });
        });
    library.set_media_key(settings.iidb_key), library.set_launchbox(settings.launchbox);
    updates.load();
}

bool App::plays_elsewhere(const std::string& id) const { return Hold::taken(Profiles::hold_of(id)); }

void App::use_profile(const std::string& id) {
    if (visible) playing_.take(Profiles::hold_of(id));
    cloud_saves.stop();
    profiles.use(id);
    profiles.save();
    play_log.back();
    picture_changed();
    settings.inside = true;
    settings.load();
    settings.controls(input);
    if (const Profile* p = profiles.active()) settings.player = p->name;
    wear_mods();
}

void App::take_settings(const Json& shared, const Json& device) {
    const std::string key = settings.iidb_key;
    const bool launchbox = settings.launchbox, steam_on = settings.steam, steam_art = settings.steam_art;
    settings.take(shared, device);
    settings.controls(input);
    if (const Profile* p = profiles.active()) settings.player = p->name;
    wear_mods();
    mixer.set_volume(settings.volume), mixer.set_levels(settings.music_volume, settings.interface_volume, settings.games_volume);
    if (settings.iidb_key != key) library.set_media_key(settings.iidb_key);
    if (settings.launchbox != launchbox) library.set_launchbox(settings.launchbox);
    if (settings.steam != steam_on || settings.steam_art != steam_art) follow_steam();
}

void App::wear_mods() {
    prompts.load(settings.prompts, own_mods(Mod::Buttons));
    std::map<std::string, fs::path> sounds;
    for (const SoundName& n : sound_names()) {
        fs::path file = piece_in(own_mods(Mod::Sounds), Mod::Sounds, n.id);
        if (file.empty() && !settings.sounds.empty()) file = piece_in(mod_folder(Mod::Sounds, settings.sounds), Mod::Sounds, n.id);
        if (!file.empty()) sounds[n.id] = file;
    }
    mixer.sources(std::move(sounds));
}

void App::remove_profile() {
    const Profile* me = profiles.active();
    if (!me) return;
    drop_kept_game(), closings.finish(), cloud_saves.stop();
    sign_out(), achievements.leave();
    profiles.remove(std::string(me->id));
    forget_profile_pictures(), art.forget(), play_log.forget();
    settings.inside = false, settings.load();
    wear_mods();
}

// Steam does it, after asking the player.
void App::uninstall_steam(int64_t id, const std::string& game) {
    const std::string link = "steam://uninstall/" + std::to_string(id);
    if (visible) open_in_system(link);
    else log("open %s", link.c_str());
    mixer.sfx("ok"), alert(tr("veja na steam: ", "see it on steam: ") + game);
}

void App::follow_steam() {
    // Not waited for: the first look can take a moment, and update() lists its games.
    steam.set(settings.steam, settings.steam_folder, settings.steam_art);
    if (!visible) steam.wait(library.patience);
    if (!steam.reading()) list_steam();
}

void App::list_steam() {
    library.set_steam(steam.games(), settings.steam_art), play_log.set_steam(steam.games()), library.relist();
    if (screen_) screen_->reload(*this);
}

void App::rescan() {
    protons = proton_packages();
    lossless_dll = find_lossless(settings.lossless_file, settings.game_folders);
    library.set_steam(steam.games(), settings.steam_art), play_log.set_steam(steam.games());
    library.scan(settings.game_folders, settings.cores, settings.pc_games, proton_package(protons, settings.proton), settings.game_cores);
    if (screen_) screen_->reload(*this);
}

void App::find_new_games() {
    static const bool tested = std::getenv("CATUI_LOOKS_FOR_GAMES");
    if ((!visible && !tested) || !settings.inside || open_game() || on("loading") || on("files") || screen_->outside()) return;
    if (!looking_again_) {
        if (library.folders_changed()) looking_again_ = true, library.look_again();
        return;
    }
    // Popups hold places in the list of games.
    if (screen_->busy() || screen_->goes_back() || screen_->typing() || dock.is_open() || switch_game->is_open() || picker_) return;
    std::set<fs::path> had;
    for (const std::vector<Game>* all : {&std::as_const(library).games(), &library.waiting()})
        for (const Game& g : *all) had.insert(g.path);
    if (!library.scanning()) return void(looking_again_ = false);  // Something else read them.
    if (!library.update()) return;
    looking_again_ = false, screen_->reload(*this);
    std::vector<const Game*> fresh;
    for (const std::vector<Game>* all : {&std::as_const(library).games(), &library.waiting()})
        for (const Game& g : *all)
            if (!had.count(g.path)) fresh.push_back(&g);
    if (fresh.empty()) return;
    const bool one = fresh.size() == 1;
    const std::string missing = one ? fresh[0]->missing() : "";
    notices.push(*this, NoticeKind::Download, one ? fresh[0]->name : std::to_string(fresh.size()) + tr(" jogos novos", " new games"),
                 !missing.empty() ? missing : one ? tr("entrou na biblioteca", "is in the library") : tr("entraram na biblioteca", "are in the library"));
}

void App::alert(std::string text) {
    alert_ = std::move(text);
    alert_from_ = time, alert_until_ = time + double(look.alert_time);
}

// Available on the home, and on any screen while the dock is open.
bool App::opens_player() {
    if (!settings.inside || screen_->outside()) return false;
    if (dock.is_open()) return !dock.in_settings();
    return screen_->player() && !screen_->typing() && !screen_->busy();
}

bool App::fake_party(std::string_view what) {
    const std::vector<Friend>& in = party.friends();
    auto next = [&] {
        int n = 0;
        while (party.find(made_up_friend(n).id)) ++n;
        return made_up_friend(n);
    };
    auto join = [&] {
        const Friend f = next();
        if (!party.join(f)) return false;
        player_bubble.tell(*this, {in.back(), tr("entrou na party", "joined the party"), "friend"});
        return true;
    };
    if (what == "join") {
        if (!join()) alert(tr("a party está cheia", "the party is full"));
    } else if (what == "fill") {
        while (join()) {}
    } else if (what == "leave") {
        if (in.empty()) return alert(tr("não tem ninguém na party", "nobody is in the party")), true;
        const Friend f = in.back();
        party.leave(f.id);
        player_bubble.tell(*this, {f, tr("saiu da party", "left the party"), "back"});
    } else if (what == "clear") party.clear();
    else if (what == "invite") {
        const Friend f = next();
        notices.push(*this, NoticeKind::Invite, f.name, tr("chamou você pra party", "calls you to the party"), f);
    } else if (what == "message") {
        const Friend f = in.empty() ? made_up_friend(0) : in.front();
        notices.push(*this, NoticeKind::Message, f.name, tr("bora jogar mais uma?", "one more game?"), f);
    } else if (what == "say") {
        if (in.empty()) return alert(tr("não tem ninguém na party", "nobody is in the party")), true;
        const size_t n = party.chat().size();
        const Friend f = in[n / 2 % in.size()];
        heard(f, n % 2 ? tr("só entre nós: bora?", "between us: shall we?") : tr("bora jogar mais uma?", "one more game?"), false, n % 2 ? f.id : "");
    } else if (what == "play" || what == "busy") {
        if (in.empty()) return alert(tr("não tem ninguém na party", "nobody is in the party")), true;
        if (what == "busy") {
            for (const Friend& f : in) party.find(f.id)->status = f.status == Status::Busy ? Status::Free : Status::Busy;
            return true;
        }
        size_t at = 0;
        while (at < in.size() && !in[at].playing.empty()) ++at;
        if (at == in.size()) {
            for (const Friend& f : in) party.find(f.id)->playing.clear();
            return true;
        }
        Friend& f = *party.find(in[at].id);
        f.playing = library.games().empty() ? "Super Catui World" : library.games()[(at * 5 + 2) % library.games().size()].name;
        player_bubble.tell(*this, {f, tr("abriu ", "opened ") + f.playing, "friend"});
    } else if (what == "ping") {
        if (in.empty()) return alert(tr("não tem ninguém na party", "nobody is in the party")), true;
        pretend.change_pings(in);
    } else if (what == "tags") {
        std::vector<std::string>& mine = account.tags;
        if (mine.empty()) mine = {"dev"};
        else if (mine.size() > 1) mine.clear();
        else if (mine[0] == "dev") mine = {"founder"};
        else if (mine[0] == "founder") mine = {"tester"};
        else mine = {"dev", "founder", "tester"};
    } else if (what == "people") pretend.turn(*this, !pretend.on());
    else if (what == "host") pretend.call(*this);
    else if (what == "ask") pretend.ask(*this);
    else if (what == "whisper") pretend.talk(*this);
    else if (what == "away") pretend.come_and_go(*this);
    else if (what == "change") pretend.change_game(*this);
    else return false;
    return true;
}

void App::enter_party(const std::string& code) {
    party.clear(), inviting_.clear();
    if (pretend.on()) return pretend.enter(*this, code);
    party_link.open(code, my_key());
}

bool App::called(const Friend& who) const {
    const auto it = called_.find(who.address);
    // The invite expired, so it can be sent again.
    return it != called_.end() && in_party() && time - it->second < 60;
}

void App::invite(const Friend& who) {
    called_[who.address] = time;
    if (party_open()) return friends.call(who.address, party_code());
    enter_party(), inviting_ = who.address;
}

const Image* App::picture_of(const Friend& f) {
    if (f.picture.empty()) return nullptr;
    if (const auto it = pictures_.find(f.picture); it != pictures_.end()) return &it->second;
    const std::string* pixels = friends.picture_of(f);
    if (!pixels) return nullptr;
    constexpr int side = FriendsLink::kSide;
    Image out(side, side);
    auto at = [&](size_t i) { return uint32_t(static_cast<unsigned char>((*pixels)[i])); };
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = 0xff000000u | at(i * 3) | at(i * 3 + 1) << 8 | at(i * 3 + 2) << 16;
    return &(pictures_[f.picture] = std::move(out));
}

const Friend* App::person(const std::string& key) const {
    if (const Friend* f = friends.find(key)) return f;
    const auto& in = party.friends();
    const auto it = std::find_if(in.begin(), in.end(), [&](const Friend& f) { return f.key() == key; });
    return it == in.end() ? nullptr : &*it;
}

void App::say(const std::string& text, const Friend* to) {
    if (to && friends.find(to->address)) {
        const std::string with = to->address;
        return friends.say(with, text), heard({"", settings.player}, text, true, with);
    }
    // It's added to the chat once the server has relayed it.
    if (party_link.on()) return party_link.say(text, to ? to->id : "");
    heard({"", settings.player}, text, true, to ? to->key() : "");
    if (!to) pretend.heard(*this);
}

void App::with_friends(const Friend& me) {
    if (!account.in()) return account_sync.close(), friends.on() ? friends.close() : void();
    // Tests and screenshots only connect to a server set explicitly.
    static const char* const other = std::getenv(kPartyServerVariable);
    if (!friends.on()) {
        if ((!visible && !other) || (other && !*other) || time < friends_next_) return;
        friends_next_ = time + 30;
        if (!friends.open(my_key())) return;
    }
    const Profile* mine = profiles.active();
    if (coming_picture_.empty()) friends.show(my_mark_, my_picture_), friends.tell(me, mine ? std::max(0, mine->banner) : 0, settings.refuses, account.version);
    else if (const std::string* pixels = friends.picture_of(Friend{.address = friends.address(), .picture = coming_picture_}))  // Wait for the picture, or the event would be missed.
        wear_card(Friend{.name = settings.player, .avatar = mine ? mine->avatar : Avatar{}, .xp = mine ? mine->xp : 0, .picture = coming_picture_}, 0, *pixels);
    else if (time - coming_since_ > 10) coming_picture_.clear();
    const std::vector<FriendsLink::News> news = friends.update();
    if (const auto card = friends.take_card()) {
        if (card->newer) settings.refuses = card->refuses, wear_card(*card->newer, card->banner, "");
        const int64_t rename_at = card->rename ? int64_t(std::time(nullptr)) + card->rename : 0;
        // The time is only known to the second, so ignore small differences.
        if (card->version != account.version || card->discord != account.discord || (!card->name.empty() && card->name != account.name) || std::abs(rename_at - account.rename_at) > 60 || card->tags != account.tags) {
            account.version = card->version, account.discord = card->discord, account.name = card->name.empty() ? account.name : card->name, account.rename_at = rename_at, account.tags = card->tags;
            account.save();
        }
    }
    account_sync.update(*this);
    page_share.update(*this);
    if (friends.took_over()) {
        account = {}, account.save(), alert(tr("entre de novo na sua conta", "sign in to your account again"));
    }
    for (const FriendsLink::News& n : news) {
        if (player_page.is_open() && (n.what == FriendsLink::What::Called || n.what == FriendsLink::What::Asked)) mixer.sfx("friend");
        const std::string& how = n.text;
        switch (n.what) {
            case FriendsLink::What::Said: heard(n.from, n.text, false, n.from.address); break;
            case FriendsLink::What::Called: notices.push(*this, NoticeKind::Invite, n.from.name, tr("chamou você pra party", "calls you to the party"), n.from, n.text); break;
            case FriendsLink::What::Asked: notices.push(*this, NoticeKind::Invite, n.from.name, tr("quer ser seu amigo", "wants to be your friend"), n.from, kAsksFriend); break;
            case FriendsLink::What::Befriended: player_bubble.tell(*this, {n.from, tr("agora é seu amigo", "is your friend now"), "friend"}); break;
            case FriendsLink::What::Answer:
                if (n.friends)
                    alert(how == "asked" ? tr("pedido enviado", "asked") : how == "friends" ? tr("vocês já são amigos", "you are friends already") : how == "self" ? tr("esse é você", "that is you") :
                          how == "many" ? tr("amigos demais", "too many friends") : how == "closed" ? tr("essa pessoa não aceita pedidos", "they take no requests") : tr("ninguém com esse nome", "nobody has that name"));
                else if (how == "closed") called_.erase(n.from.address), alert(n.from.name + tr(" não está recebendo convites", " is not taking invites"));
                else if (how == "away") called_.erase(n.from.address), alert(n.from.name + tr(" não está no catui agora", " is not on catui now"));
        }
    }
}

void App::set_party(const PartySetup& setup) {
    if (!leads()) return;
    party.setup = setup;  // Apply it right away, the others get it through the server.
    party_link.set(setup);
}

void App::leave_party() { end_net(), running_.reset(), ways_.clear(), party_link.leave(), pretend.leave(), party.clear(); }

// pixels is a custom picture. If it's missing and we don't have it, request it.
void App::wear_card(const Friend& card, int banner, const std::string& pixels) {
    const Profile* now = profiles.active();
    if (!now) return;
    Profile me = *now;
    me.name = settings.player = card.name, me.xp = std::max(me.xp, card.xp);
    // Custom covers only exist on this computer.
    if (me.banner != kOwnBanner || banner) me.banner = banner;
    if (pixels.empty() && !card.picture.empty() && card.picture != my_mark_) return profiles.update(me), settings.save(), coming_picture_ = card.picture, coming_since_ = time, void();
    const bool drawn = !card.picture.empty();
    me.avatar = card.avatar, me.avatar.picture = drawn;
    if (!pixels.empty()) {
        std::error_code ec;
        fs::create_directories(profile_folder(me), ec);
        save_png((profile_folder(me) / "avatar.png").string(), picture_from(pixels)), picture_changed();
    }
    coming_picture_.clear(), profiles.update(me), settings.save();
}

void App::picture_changed() { forget_profile_pictures(), my_picture_of_.reset(); }

void App::sign_in(const AccountLink::Answer& a) {
    leave_party(), friends.close(), account_sync.close(), friends_next_ = 0;
    account = a.account, account_of_ = profile_config_dir().string(), account.save();
    if (a.card && !a.made) wear_card(*a.card, a.banner, a.picture);
}

void App::sign_out() {
    if (account.in()) goodbye_.leave(account.token);
    lose_account();
}

void App::lose_account() {
    leave_party(), friends.close(), friends_next_ = time + 1;
    account = {}, account.save();
}

void App::came(const Friend& who) {
    called_.erase(who.address);
    if (!party.join(who)) return;
    party.hear({party.friends().back(), tr("entrou na party", "joined the party"), "", false, true, ""});
    player_bubble.tell(*this, {party.friends().back(), tr("entrou na party", "joined the party"), "friend"});
}

void App::chose(const Friend& who, const PartySetup& setup) {
    const bool grid = setup.mode == PartySetup::Grid && party.setup.mode != PartySetup::Grid;
    party.setup = setup;
    if (!grid && setup.game.empty()) return;
    const std::string said = grid ? tr("ligou o grid: um vê a tela do outro", "turned the grid on: you see each other's screens") : tr("escolheu ", "chose ") + setup.game;
    party.hear({who, said, "", false, true, ""}), player_bubble.tell(*this, {who, said, "friend"});
}

void App::together() {
    goodbye_.update();
    if (!settings.inside) playing_.release();
    if (!settings.inside) return friends.close(), in_party() ? leave_party() : void();
    if (const std::string of = profile_config_dir().string(); of != account_of_) account_of_ = of, account.load(), friends.close(), friends_next_ = 0, coming_picture_.clear();
    const Profile* who = profiles.active();
    const Game* g = shown_game();
    if (const std::string of = who && who->avatar.picture ? who->id : ""; of != my_picture_of_) {
        my_picture_of_ = of, my_picture_.clear();
        const Image none, &own = of.empty() ? none : profile_picture(*who);
        if (own.w == FriendsLink::kSide && own.h == FriendsLink::kSide)
            for (const Color p : own.px) my_picture_ += char(p & 255), my_picture_ += char(p >> 8 & 255), my_picture_ += char(p >> 16 & 255);
        my_mark_ = FriendsLink::mark_of(my_picture_);
    }
    Friend me{"", settings.player, who ? who->avatar : Avatar{}, who ? who->xp : 0, settings.status, g ? g->name : ""};
    // Send the picture before announcing it (with_friends).
    if (account.in()) me.picture = my_mark_;
    with_friends(me);
    if (!account.in()) me.name = guest;
    party_link.tell(me);
    const bool coming = party_link.state() == PartyLink::State::Opening;
    const bool changed = party_link.update();
    if (changed) meet(coming);
    hear_net();
    if (party_open() && !inviting_.empty()) friends.call(std::exchange(inviting_, ""), party_code());
    pretend.update(*this);
    for (const PartyLink::Words& w : party_link.take_said()) {
        const Friend* from = w.id.empty() ? nullptr : party.find(w.id);
        // The sender has already left.
        if ((!from && !w.id.empty()) || (!w.with.empty() && !party.find(w.with))) continue;
        heard(from ? *from : Friend{"", settings.player}, w.text, !from, w.with.empty() ? "" : party.find(w.with)->key());
    }
}

void App::heard(const Friend& from, const std::string& text, bool mine, const std::string& with) {
    party.hear({from, text, with, mine, false, visible ? clock_text() : "19:16"});
    if (mine) return;
    const Said& s = party.chat().back();
    player_bubble.tell(*this, {from, !s.song.empty() && s.words.empty() ? tr("mandou uma música", "sent a song") : s.words, "friend", 0, 0, true, !with.empty()});
}

// Applies the current members. coming: we just joined, so don't announce those already there.
void App::meet(bool coming) {
    auto news = [&](const Friend& f, const char* what, const char* sound) { party.hear({f, what, "", false, true, ""}), player_bubble.tell(*this, {f, what, sound}); };
    if (const PartyLink::End end = party_link.took_end(); end != PartyLink::End::None) {
        end_net(), running_.reset(), party.clear(), mixer.sfx("back");
        if (end == PartyLink::End::Spent) return alert(tr("o servidor chegou no limite de hoje, volta às ", "the server is at its limit of today, back at ") + midnight_text());
        return alert(end == PartyLink::End::NoSuch ? tr("não tem party com esse código", "no party has that code") : end == PartyLink::End::Full ? tr("a party está cheia", "the party is full") :
                     end == PartyLink::End::Often ? tr("muitas tentativas, espere um minuto", "too many tries, wait a minute") : tr("sem conexão com a party", "no connection to the party"));
    }
    if (party_link.state() != PartyLink::State::On) return;  // Keep the members until we reconnect.
    party.leader = party_link.leader();
    std::vector<Friend> now = party_link.others();
    // Profile names can be anything, so use the unique account name for people who are not friends.
    for (Friend& f : now)
        if (!f.handle.empty() && !friends.find(f.address)) f.name = handle_text(f.handle);
    if (coming && party.leader.empty() && party.setup != party_link.setup()) party_link.set(party.setup);
    else if (party.setup != party_link.setup()) {
        const auto who = std::find_if(now.begin(), now.end(), [&](const Friend& f) { return f.id == party.leader; });
        if (!coming && who != now.end()) chose(*who, party_link.setup());
        else party.setup = party_link.setup();
    }
    for (const Friend& f : std::vector<Friend>(party.friends()))
        if (std::none_of(now.begin(), now.end(), [&](const Friend& n) { return n.id == f.id; }))
            news(f, tr("saiu da party", "left the party"), "back"), party.leave(f.id);
    for (const Friend& n : now) {
        if (Friend* f = party.find(n.id)) {
            const bool opened = !n.playing.empty() && n.playing != f->playing;
            *f = n;
            if (opened) player_bubble.tell(*this, {*f, tr("abriu ", "opened ") + f->playing, "friend"});
        } else if (coming) party.join(n);
        else came(n);
    }
    for (const Friend& n : now)
        if (Friend* f = party.find(n.id)) f->seat = n.seat;
    party.mine = party_link.mine();
    if (leads()) running_.reset();
    tell_net();
}

// own: everyone plays on their own, so it can be any game (Netplay::Start::own).
static const Game* game_named(const Library& library, const std::string& name, const std::string& system, bool own) {
    const std::string key = search_key(name);
    for (const Game& g : library.games())
        if (g.system && g.system->id == system && (own || !g.emulated()) && search_key(g.name) == key) return &g;
    return nullptr;
}

void App::tell_net() {
    if (!net) return;
    std::vector<Netplay::Member> others;
    for (const Friend& f : party.friends()) others.push_back({f.id, f.seat});
    net->party(party.mine, others);
    // The host left. The new leader continues the game and the others connect to them.
    if (net->end() == Netplay::End::Gone && leads() && net->begun()) net->take_over(party_key()), net->party(party.mine, others);
}

// Direct connections over the internet reveal IP addresses, so only use them between friends and if
// the player allows it (core/direct).
void App::say_net(const std::string& line) {
    const Friend* f = line[0] == '+' ? party.find(line.substr(1)) : nullptr;
    party_link.raw(f && !f->address.empty() && friends.find(f->address) && !(settings.refuses & kNoDirect) ? line + "|far" : line);
}

void App::play_party() {
    if (!leads()) return;
    const bool own = party.setup.mode == PartySetup::Grid;
    const Game* g = game_named(library, party.setup.game, party.setup.system, own);
    if (!g || (own ? !g->missing().empty() : g->core.empty())) return mixer.sfx("back"), alert(party.setup.game.empty() ? tr("escolha um jogo primeiro", "choose a game first") : tr("você não tem esse jogo", "you do not have this game"));
    Netplay::Start start{party_key(), g->name, g->system->id, "", g->core_id, {}};
    start.own = own;
    // Reading a large one would take too long, and then the name has to be enough.
    constexpr uintmax_t kReads = 64 << 20;
    std::error_code ec;
    if (const uintmax_t size = fs::file_size(g->path, ec); !own || (!ec && size <= kReads)) start.rom = rom_mark(g->path);
    if (!own && start.rom.empty()) return mixer.sfx("back"), alert(tr("o arquivo do jogo não abriu", "the game file did not open"));
    start.options = settings.options(*g, g->core_id);
    const Game game = *g;
    if (net) net->retire();
    close_games();
    if (own) party_grid.begin(*this, std::move(start));
    else net = std::make_unique<Netplay>(std::move(start), "", [this](const std::string& line) { say_net(line); }), tell_net();
    player_page.close(*this), dock.close();
    show(make_loading(*this, game));
}

static constexpr const char* kResume = "resume.json";

void App::rest() {
    if (Screen* game = open_game(); game && game != screen_.get()) game->rest(*this);
    if (screen_) screen_->rest(*this);
    const fs::path file = config_dir() / kResume;
    const Profile* me = settings.inside ? profiles.active() : nullptr;
    if (me && screen_) {
        const Screen& now = next_ ? *next_ : *screen_;
        Json at = now.place();
        const std::string screen = at["screen"].str_or("home");
        if (screen != now.name()) at = place_with(screen, at["game"].str_or(""));
        const std::string text = Json(Json::Object{{"profile", me->id}, {"place", at}}).dump();
        write_file(file, text.data(), text.size());
    } else {
        std::error_code ec;
        fs::remove(file, ec);
    }
    finish_writes();
}

std::unique_ptr<Screen> App::resume() {
    try {
        const Json j = Json::parse(read_text(config_dir() / kResume));
        const std::string id = j["profile"].str_or("");
        const auto& all = profiles.all();
        if (std::none_of(all.begin(), all.end(), [&](const Profile& p) { return p.id == id; }) || plays_elsewhere(id)) return nullptr;
        use_profile(id);
        return make_place(*this, j["place"]);
    } catch (const std::exception&) {
        return nullptr;
    }
}

Json App::place_with(const std::string& screen, const fs::path& game) const {
    const auto it = places_.find(screen);
    Json::Object at = it == places_.end() ? Json::Object{} : it->second.obj();
    at["screen"] = screen, at["game"] = game.string();
    return Json(std::move(at));
}

std::unique_ptr<Screen> make_first(App& app) {
    std::unique_ptr<Screen> back = std::getenv("CATUI_RESUMES") ? app.resume() : nullptr;
    return back ? std::move(back) : make_boot(app);
}

std::unique_ptr<Screen> make_place(App& app, const Json& place) {
    const std::string screen = place["screen"].str_or(""), game = place["game"].str_or("");
    if (screen == "library") return make_library(app, game);
    if (screen == "achievements") return make_achievements(app, game);
    if (screen == "files") return make_files(app, place["folder"].str_or(""), game);
    if constexpr (launcher::kBuilt)
        if (screen == "apps") return make_apps(app, place["app"].str_or(""));
    return make_home(app, game, place);
}

void App::close_games() {
    kept_.reset(), net.reset();
    // This is never called from inside that screen.
    if (open_game() || on("loading")) screen_ = make_home(*this);
    keep_ = false, next_.reset(), mixer.game_stop();
    closings.finish();
}

void App::join_run() {
    if (!running_ || plays_run()) return;
    const Netplay::Start start = *running_;
    const std::string host = party.leader;
    auto no = [&](const char* why, const std::string& said) { party_link.raw("~" + host + "|can " + start.run + " 0 " + why), alert(said); };
    if (open_game() || on("loading")) return no("busy", tr("a party começou ", "the party began ") + start.game + tr(": entre por ela", ": join it there"));
    // The file name may be different, so compare the contents.
    const Game* const named = game_named(library, start.game, start.system, start.own);
    const Game* g = named && !start.rom.empty() && rom_mark(named->path) != start.rom ? nullptr : named;
    if (!g && !start.rom.empty()) {
        const size_t size = std::strtoull(start.rom.c_str(), nullptr, 16);
        std::error_code ec;
        for (const Game& one : library.games())
            if (!g && one.system && one.system->id == start.system && !one.emulated() && fs::file_size(one.path, ec) == size && rom_mark(one.path) == start.rom) g = &one;
    }
    if (start.own) {
        if (!g) g = named;  // Another version of it will do.
        if (!g || !g->missing().empty()) return no("rom", tr("você não tem ", "you do not have ") + start.game);
        const Game game = *g;
        party_grid.join(*this, start.run);
        player_page.close(*this), dock.close();
        return show(make_loading(*this, game));
    }
    if (!g) return no("rom", tr("você não tem a mesma versão de ", "you do not have the same version of ") + start.game);
    const auto core = std::find_if(settings.cores.begin(), settings.cores.end(), [&](const Core& c) { return c.id == start.core; });
    if (core == settings.cores.end()) return no("core", tr("falta o core ", "the core is missing: ") + start.core);
    Game game = *g;
    game.core = core->path, game.core_id = core->id;
    net = std::make_unique<Netplay>(start, host, [this](const std::string& line) { say_net(line); });
    tell_net();
    player_page.close(*this), dock.close();
    show(make_loading(*this, std::move(game)));
}

void App::end_net() { net.reset(); }

std::optional<int> App::way_to(const std::string& id) const {
    const auto it = ways_.find(id);
    return it == ways_.end() || it->second < 0 ? std::nullopt : std::optional<int>(it->second);
}

std::optional<int> App::ping_of(const Friend& f) const {
    if (const auto ms = pretend.ping(f.id)) return ms;
    return net ? net->ping(f.id == net->host() ? net->player() : f.seat) : std::nullopt;
}

void App::hear_net() {
    for (const std::string& line : party_link.take_raw()) {
        const size_t bar = line.find('|');
        if (bar == std::string::npos) continue;
        const std::string id = line.substr(1, bar - 1), text = line.substr(bar + 1);
        if (!party.find(id)) continue;
        if (line[0] == '%') {
            const bool direct = text[0] == '1';
            ways_[id] = direct ? std::atoi(text.c_str() + 2) : -1;
            if (net) net->way(id, direct, ways_[id]);
            party_grid.way(id, direct);
        } else if (party_grid.hear(id, text)) {
        } else if (text.rfind("start ", 0) == 0 && id == party.leader) try {
                running_ = Netplay::Start::from(Json::parse(text.substr(6)));
                if (net && net->begun() && net->start().game == running_->game && net->start().rom == running_->rom) net->follow(id, *running_), tell_net();
                else {
                    if (net) net->retire(), close_games();
                    join_run();
                }
            } catch (const std::exception& e) {
                log("netplay: %s", e.what());
            }
        else {
            if (running_ && text == "stop " + running_->run) running_.reset();
            if (net) net->hear(id, text);
        }
    }
    if (!net) return;
    for (const auto& [id, why] : net->refused())
        if (const Friend* f = party.find(id))
            alert(f->name + (why == "rom" ? tr(" não tem a mesma versão do jogo", " does not have the same version of the game") : why == "core" ? tr(" não tem o core do jogo", " does not have the core of the game") : tr(" está em outro jogo", " is in another game")));
}

void App::pick_files() {
    use_system_picker(visible && settings.system_picker);
    if (const std::string trouble = take_choosing_trouble(); !trouble.empty()) mixer.sfx("back"), alert(trouble);
    if (picker_ && (next_ || !input.dropped.empty())) end_choosing(next_ ? "" : std::exchange(input.dropped, {}));
    if (picker_ && !choosing_file()) picker_.reset(), input.clear(), spots.forget();
    if (const auto wanted = take_file_wanted()) picker_ = make_file_picker(*this, *wanted), input.clear(), spots.forget();
    if (picker_ || on("files")) return;
    if (const auto done = file_job.take())
        files_changed = true, notices.push(*this, done->failed ? NoticeKind::Alert : NoticeKind::Download, tr("arquivos", "files"), file_result_text(*done));
    if (files_changed && settings.inside && !open_game() && !on("loading")) files_changed = false, rescan();
}

void App::tick(double dt) {
    wear_look();
    time += dt;
    // Skip the first frame, which is usually slow.
    if (cover_.front && !next_) cover_.time += std::min(float(dt), 1 / 30.f);
    prompts.size(look.prompt_size);
    input.pad_areas.clear(), input.screen_pad = {};
    pick_files();
    if (next_) {
        if (const Json at = screen_ ? screen_->place() : Json(); !at.is_null() && on(at["screen"].str_or("").c_str())) places_[screen_->name()] = at;
        if (keep_) kept_ = std::move(screen_), keep_ = false;
        else screen_.reset();
        screen_ = std::move(next_);
        input.clear(), spots.forget();
        if (settings.inside == screen_->outside()) settings.wear(!screen_->outside());
    }
    closings.update();
    if (open_game() || on("loading") || *closings.left() > 0) leads_mouse() ? processors.use_all(time) : processors.give_back();
    if (launcher::take_home_press()) go_home();
    // Emulators are installed and removed while CATui is in the background.
    if (returns_ != launcher::returns() && !open_game() && !on("loading")) {
        returns_ = launcher::returns(), play_log.back();
        if (library.programs_changed()) library.relist(), screen_->reload(*this);
    }
    together(), cloud_saves.update(*this);
    if (on("profile") && !account.in()) show(make_home(*this));  // The session ended.
    input.update(dt);
    // Process the mouse first, since it can trigger actions. During a game the mouse belongs to it,
    // but the right button opens the dock if the game doesn't use it.
    const unsigned sounds = mixer.sfx_count();
    // The notifications are on top of everything, even a game.
    const bool held = notices.hold(*this, dt), leads = !held && leads_mouse();
    if (leads) spots.tick(*this);
    else if (!held && (input.clicked & 4) && !screen_->own_program()) Spots::press(*this, Act::Menu);
    for (Act a; !next_ && (a = input.next()) != Act::None;) {
        if (a >= Act::Up && a <= Act::Right && !input.from_mouse()) spots.follow_buttons();
        if (a == Act::View && !picker_ && input.using_gamepad() && party_overlay.offers(*this)) a = Act::Chat;
        if (a == Act::View && !picker_ && !player_page.is_open() && (dock.is_open() || !screen_->views())) continue;
        if (a == Act::Debug) debug_.toggle(*this);
        else if (picker_) picker_->act(*this, a);
        else if (switch_game->is_open()) switch_game->act(*this, a);
        else if (player_page.is_open()) player_page.act(*this, a);
        else if (party_overlay.typing()) party_overlay.act(*this, a);
        else if (a == Act::Chat) party_overlay.write(*this);
        else if (a == Act::Notices && opens_player()) player_page.open(*this);
        else if (dock.is_open()) dock.act(*this, a);
        else if (a == Act::PrevArea || a == Act::NextArea) {
            // Triggers switch between dock screens. During a game they belong to it.
            if (screen_->typing() || screen_->takes_areas()) screen_->act(*this, a);
            else if (!on("play") && !screen_->busy()) dock.step(*this, a == Act::NextArea ? 1 : -1);
        } else screen_->act(*this, a);
    }
    // Every press has a sound, so whatever a finger did that has one is also felt.
    if (leads && spots.touched() && mixer.sfx_count() != sounds)
        haptics::play(mixer.last_sfx() == "nav" ? haptics::Feel::Step : haptics::Feel::Press, settings.vibration);
    // Netplay games keep running while another screen is open.
    if (net && kept_ && !next_) kept_->update(*this, dt);
    if (net && !next_ && !open_game() && !on("loading")) end_net();
    party_grid.update(*this, dt), switch_game->update(dt);
    dock.update(*this, dt);
    const float floor = float(dock.is_seen() ? std::min(dock.top(), canvas.h()) : canvas.h());
    alert_floor_ = time >= alert_until_ || alert_floor_ < 0 ? floor : follow(alert_floor_, floor, dt, 14);
    proton_store.update();
    if (!proton_store.installed.empty()) {
        notices.push(*this, NoticeKind::Update, "GE-Proton", tr("instalado: ", "installed: ") + std::exchange(proton_store.installed, ""));
        rescan();
    }
    find_new_games();
    if (!open_game() && !on("loading") && !looking_again_ && library.update()) {
        screen_->reload(*this);
        const size_t n = library.games().size() + library.waiting().size();
        alert(tr("pastas lidas: ", "folders read: ") + std::to_string(n) + (n == 1 ? tr(" jogo", " game") : tr(" jogos", " games")));
    }
    if (visible && !open_game() && !on("loading") && steam.update()) list_steam();
    for (const std::string& name : std::exchange(steam.arrived, {})) {
        log("steam: %s was installed", name.c_str());
        notices.push(*this, NoticeKind::Download, "steam", name + tr(" // pronto pra jogar", " // ready to play"));
    }
    store.update();
    if (StoreItem got = std::exchange(store.installed, {}); !got.id.empty()) {
        if (got.kind == StoreItem::Core) {
            const std::string id = got.file.substr(0, got.file.size() - std::string(core_suffix()).size());
            const fs::path file = data_dir() / "cores" / got.file;
            const auto it = std::find_if(settings.cores.begin(), settings.cores.end(), [&](const Core& c) { return c.id == id; });
            if (it != settings.cores.end()) it->path = file;
            else settings.cores.push_back({id, file, "", {}});
            settings.save();
        }
        if (got.kind == StoreItem::Tool) animations.look_for_tool();
        else rescan();  // Its games are now playable.
        if (store.updated) notices.push(*this, NoticeKind::Update, tr("loja", "store"), tr("atualizado: ", "updated: ") + got.title);
        else notices.push(*this, NoticeKind::Download, tr("loja", "store"), tr("baixado: ", "downloaded: ") + got.title);
    }
    if (!store.trouble.empty()) alert(std::exchange(store.trouble, ""));
    if (visible && settings.inside && settings.updates && time >= look_next_ && !open_game()) {
        look_next_ = time + 120;
        if (std::exchange(looked_, true)) updates.peek();
        else updates.look(false);
    }
    updates.update();
    if (!updates.news.empty())
        notices.push(*this, NoticeKind::Update, "CATui " + std::exchange(updates.news, "") + (updates.ready ? tr(" pronto", " ready") : tr(" disponível", " available")),
                     // Don't promise a download, there may be no package for this platform.
                     updates.ready ? tr("clique para reiniciar", "click to restart") : tr("clique para atualizar", "click to update"), {}, kNewVersion);
    if (!updates.arrived.empty()) notices.push(*this, NoticeKind::Update, "CATui " + std::exchange(updates.arrived, ""), tr("atualizado", "updated"));
    if (settings.inside && !updates.said.empty()) alert(std::exchange(updates.said, ""));
    mods.update();
    if (const std::string id = std::exchange(mods.brought, ""); !id.empty()) {
        (mods.kind() == Mod::Buttons ? settings.prompts : settings.sounds) = id;
        settings.save(), wear_mods(), mixer.sfx("ok");
        for (const ModPack& p : mods.packs(mods.kind()))
            if (p.id == id) alert(tr("em uso: ", "in use: ") + p.name);
    }
    if (!mods.trouble.empty()) mixer.sfx("back"), alert(std::exchange(mods.trouble, ""));
    placing.update();
    if (!placing.done.empty()) {
        const Emulator* e = emulator(placing.emulator_id);
        if (e && placing.kind == Placing::Bios && chosen_bios(*e).empty() && !bioses(*e).empty()) choose_bios(*e, bioses(*e).front());
        // All required files are installed, so mention it in the same notification.
        const bool ready = e && e->needs && emulator_missing(*e).empty();
        notices.push(*this, NoticeKind::Download, e ? e->name : "",
                     tr("instalado: ", "installed: ") + std::exchange(placing.done, "") + (ready ? tr(" // pronto pra jogar", " // ready to play") : ""));
        rescan();
    }
    if (!placing.trouble.empty()) alert(std::exchange(placing.trouble, ""));
    drivers.update();
    if (!drivers.done.empty()) {
        notices.push(*this, NoticeKind::Download, tr("driver da gpu", "gpu driver"), tr("instalado: ", "installed: ") + std::exchange(drivers.done, ""));
        for (const char* core : {"eden", "armsx2"}) library.forget_options(core);
    }
    if (!drivers.trouble.empty()) mixer.sfx("back"), alert(std::exchange(drivers.trouble, ""));
    // No background work while a game is running.
    if (visible && !open_game() && !on("loading")) {
        library.fetch_media(), animations.update();
        if constexpr (launcher::kBuilt) app_art.update(settings.iidb_key);
    }
    if (settings.inside && !screen_->outside()) {
        achievements.update(library.games(), library.changes(), !open_game() && !on("loading"));
        achievements.follow(achievement_rules()), tell_achievements();
    }
    notices.update(*this, dt), player_bubble.update(*this, dt), player_page.update(*this, dt), party_overlay.update(*this, dt);
    if (visible) presence();
    debug_.update(*this);
    input.mouse.wheel = 0, input.clicked = 0;
    if (picker_) picker_->update(*this, dt);
    if (!next_) screen_->update(*this, dt);
    input.copies = screen().takes_areas();
    mixer.music(screen_->music());
    std::string of;
    const Tune* tune = nullptr;
    if (!player_page.sings(*this, tune, of)) tune = screen_->tune();
    mixer.tune(tune, of);
    input.end_frame();
}

AchievementRules App::achievement_rules(const Game* game) const {
    AchievementRules rules = settings.achievements;
    if (game) rules.encore = settings.earns(game->path.string(), &Settings::GameOwn::encore), rules.unofficial = settings.earns(game->path.string(), &Settings::GameOwn::unofficial),
              rules.on = settings.earns(game->path.string(), &Settings::GameOwn::achievements);
    static const bool tested = std::getenv("CATUI_ACHIEVEMENTS_SERVER");
    rules.hardcore &= Achievements::has_hardcore() && !net && ((visible && !scripted) || tested);
    return rules;
}

// What was earned is a notification. The rest comes out of the bubble, once the notification is gone.
void App::tell_achievements() {
    if (!achievements.trouble.empty()) mixer.sfx("back"), alert(std::exchange(achievements.trouble, ""));
    const Settings::AchievementNews& shown = settings.achievement_news;
    for (Achievements::Event& e : achievements.take_events()) {
        const std::string count = std::to_string(e.count.won) + "/" + std::to_string(e.count.of);
        switch (e.kind) {
            case Achievements::Event::Won:
                if (shown.won) notices.push_won(*this, e.what);
                break;
            case Achievements::Event::Complete:
                if (const Game* g = shown.won ? shown_game() : nullptr) notices.push(*this, NoticeKind::Mastery, g->name + (e.text.empty() ? "" : "  //  " + e.text), count + tr(" conquistas", " achievements"));
                break;
            case Achievements::Event::Started:
                if (shown.progress) player_bubble.tell(*this, News::of_game(e.count, achievements.hardcore()));
                break;
            case Achievements::Event::Progress:
                if (shown.progress) player_bubble.tell(*this, News::of_achievement(e.what, ""));
                break;
            case Achievements::Event::Challenge:
                if (shown.challenges) player_bubble.tell(*this, News::of_achievement(e.what, tr("desafio valendo", "challenge started")));
                break;
            case Achievements::Event::Board: {
                const std::string place = e.count.of ? "  //  " + std::to_string(e.count.won) + tr("º de ", " of ") + std::to_string(e.count.of) : "";
                if (shown.boards) player_bubble.tell(*this, News::of_achievement(e.what, e.text.empty() ? tr("placar valendo", "leaderboard started") : e.text + place));
                break;
            }
            case Achievements::Event::Restart:
                if (Screen* game = open_game(); game && game->session()) game->session()->reset();
                achievements.reset(), alert(tr("hardcore ligado: o jogo recomeçou", "hardcore is on: the game started over"));
                break;
            case Achievements::Event::Refused:
                alert(e.text == "core" ? tr("esse core não aceita hardcore nesse console", "this core has no hardcore for this console") : tr("sem hardcore, por causa da opção: ", "no hardcore, because of the option: ") + e.text);
                break;
            case Achievements::Event::Offline: alert(tr("sem conexão com o retroachievements", "no connection to retroachievements")); break;
            case Achievements::Event::Online: alert(tr("conquistas enviadas", "achievements sent")); break;
            case Achievements::Event::SignedOut: achievements.leave(), alert(tr("conecte o retroachievements de novo", "connect retroachievements again")); break;
        }
    }
}

// Updates the Discord activity: the current game with its image, or the menus. Nothing is sent
// without an active profile.
void App::presence() {
    const Screen* open = open_game();
    const Game* g = open ? open->open_game() : nullptr;
    const bool seen = settings.inside && settings.discord && settings.status != Status::Hidden;
    // Refresh it if the name or image of the game may have changed.
    const unsigned changes = library.changes() + library.art_changes() + art.chosen();
    const int together = in_party() ? party.count() : 0;
    if (g != presence_game_ || seen != presence_on_ || changes != presence_changes_ || together != presence_party_) {
        const int64_t now = int64_t(std::time(nullptr));
        if (g != presence_game_) presence_since_ = now;
        // public, so never use the party code
        if (together && !presence_party_) presence_party_id_ = party_key();
        presence_game_ = g, presence_on_ = seen, presence_changes_ = changes, presence_party_ = together;
        if (!started_) started_ = now;
        std::optional<Activity> a;
        if (seen) {
            const std::string system = SDL_GetPlatform(), icon = "platform_" + lower(system);  // Windows, Linux or Android.
            a = Activity{tr("nos menus", "browsing the menus"), "", "catui_logo", "CATui", icon, system, false, started_};
            if (g) {
                const auto& games = library.games();
                const auto it = std::find_if(games.begin(), games.end(), [&](const Game& one) { return one.path == g->path; });
                const Game& now_is = it == games.end() ? *g : *it;
                const std::string picture = art.web_picture(now_is);
                a = Activity{now_is.name, now_is.system ? now_is.system->name : "", picture.empty() ? "catui_logo" : picture, now_is.name,
                             icon, system, true, presence_since_};
            }
            if (together) {
                a->party = presence_party_id_, a->party_size = together, a->party_most = Party::kMost;
                if (a->state.empty()) a->state = tr("em uma party", "in a party");
            }
        }
        discord.show(std::move(a));
    }
    discord.tick(time);
}

Reading App::reading(const Sensors::Processes& game) { return visible ? sensors.read(game) : Reading::made_up(); }

const Game* App::shown_game() {
    const Screen* open = settings.status != Status::Hidden && !(settings.refuses & kNoGame) ? open_game() : nullptr;
    return open ? open->open_game() : nullptr;
}

Screen* App::open_game() {
    if (screen_ && screen_->open_game()) return screen_.get();
    return kept_ && !next_ ? kept_.get() : nullptr;
}
void App::leave_game(std::unique_ptr<Screen> next) {
    keep_ = screen_ && screen_->open_game();
    show(std::move(next));
}
void App::open_settings(std::string_view part, std::string_view option) {
    dock.close();
    on("play") ? leave_game(make_settings(*this, part, option)) : show(make_settings(*this, part, option));
}
void App::go_home() {
    if (!settings.inside || screen_->outside() || on("loading")) return;
    const bool over = player_page.is_open() || dock.is_open();
    player_page.close(*this), dock.close();
    if (on("home") && !screen_->busy()) return over ? void() : dock.open(*this);
    on("play") ? leave_game(make_home(*this)) : show(make_home(*this));
}
void App::back_to_game() {
    dock.close();
    if (kept_ && !(screen_ && screen_->open_game())) show(std::move(kept_));
}
void App::drop_kept_game() {
    if (!kept_) return;
    end_net();
    kept_.reset();
    mixer.game_stop();
}

void App::close_game_juice(Image around, Image game, Rect at, int radius) { closing_ = {std::move(around), std::move(game), at, radius, time}; }

static constexpr float kUncover = 0.45f;

void App::uncover(int lines, std::function<void(Canvas&)> front) {
    if (!look.still) cover_ = {lines, std::move(front), {}, nullptr, 0};
}

void App::draw_cover() {
    if (!cover_.front || (next_ && cover_.time <= 0)) return;
    if (cover_.time >= kUncover) return void(cover_ = {});
    if (!cover_.fine) {
        const Layout l = canvas_layout(window_w, window_h, cover_.lines);
        Canvas own;
        own.resize(l.w, l.h), cover_.front(own), cover_.small = own.image();
        constexpr int kBlock = 10;
        // same width as the canvas, or the logo jumps sideways
        Image large(int(std::lround(float(canvas.w() * l.h * kBlock) / float(canvas.h()))), l.h * kBlock);
        for (int y = 0; y < large.h; ++y)
            for (int x = 0; x < large.w; ++x) large.at(x, y) = cover_.small.at(std::min(x / kBlock, l.w - 1), y / kBlock) | 0xff000000u;
        cover_.fine = std::make_shared<const Image>(std::move(large));
    }
    const float t = cover_.time / kUncover;
    canvas.fine(cover_.fine, cover_.small, canvas.bounds(), 0, 1, 0, 0, 1 - t * t * (3 - 2 * t));
}

void App::draw_closing() {
    constexpr float kAround = 0.25f, kFly = 0.42f, kGone = 0.14f;
    const float t = float(time - closing_.from);
    if (closing_.from < 0 || look.still || t > kFly + kGone || closing_.around.w != canvas.w() || closing_.around.h != canvas.h()) {
        closing_ = {};
        return;
    }
    auto clamp01 = [](float v) { return std::clamp(v, 0.f, 1.f); };
    const float around = 1 - std::sin(1.5707963f * clamp01(t / kAround));
    if (around > 0) canvas.blend(closing_.around, 0, 0, around);
    int corners = -1;
    Rect to = screen_->landing(corners);
    if (corners < 0) corners = look.tile();
    const Rect& from = closing_.at;
    if (to.w <= 0 || to.h <= 0) to = {from.cx() - from.w * 2 / 5, from.cy() - from.h * 2 / 5, from.w * 4 / 5, from.h * 4 / 5};
    const float k = 1 - std::pow(1 - clamp01(t / kFly), 5.f);
    auto mix = [&](int a, int b) { return int(std::lround(float(a) + float(b - a) * k)); };
    const Rect r{mix(from.x, to.x), mix(from.y, to.y), std::max(2, mix(from.w, to.w)), std::max(2, mix(from.h, to.h))};
    const float alpha = 1 - clamp01((t - kFly + 0.04f) / kGone);
    canvas.picture(closing_.game, r, mix(closing_.radius, corners), 1, 0, 0, alpha);
}

// The boot is drawn at the size of its sprites, so it's not scaled.
int App::lines() const { return picker_ || screen_->lines() == Screen::kLines ? Screen::kLines * 100 / settings.scale : screen_->lines(); }

Mouse App::mouse() const {
    const Mouse& m = input.mouse;
    return {m.x / scale_, m.y / scale_, m.wheel, m.down, m.touch, m.from_x / scale_, m.from_y / scale_};
}

void App::draw(int window_w, int window_h) {
    wear_look();
    this->window_w = window_w, this->window_h = window_h;
    Layout l = canvas_layout(window_w, window_h, lines());
    canvas.resize(l.w, l.h), canvas.forget_fines();
    scale_ = l.scale;
    screen().light_backdrop(*this, canvas);
    art.update();
    canvas.backdrop = screen().backdrop() ? backdrop_of(*this) : Backdrop{};
    canvas.glass_look = {int(std::lround(look.material)), look.glass_blur, look.refraction, look.sheen, look.shadow};
    canvas.adaptive = settings.adaptive_text ? 1.f : 0.f;
    canvas.colorblind = settings.colorblind;
    spots.clear();
    canvas.maybe_same = on("play") && !dock.is_seen() && !picker_;
    player_bubble.frame();
    if (picker_) picker_->draw(*this, canvas);
    else {
        if (dock.is_seen()) dock.draw(*this, canvas);
        else screen_->draw(*this, canvas);
        draw_closing();
        if (!player_bubble.drawn()) player_bubble.draw(*this, canvas);
        player_page.draw(*this, canvas);
        switch_game->draw(*this, canvas);
    }
    notices.draw(*this, canvas);
    draw_cover();
    debug_.draw(*this, canvas);
    if (time < alert_until_) {
        int w = Canvas::text_width(alert_) + 24, up = int(ease_out(float(std::min(time - alert_from_, alert_until_ - time)) / 0.2f) * 34);
        Rect r{(canvas.w() - w) / 2, int(std::lround(alert_floor_)) - up - 4, w, 20};
        draw_panel(*this, canvas, r, true);
        canvas.text(r.x + 12, r.y + 8, alert_, theme().text);
    }
}

}  // namespace catui
