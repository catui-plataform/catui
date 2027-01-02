#include "ui/game_edit.hpp"

#include <algorithm>
#include <cmath>

#include "library/library.hpp"
#include "ui/notices.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
static constexpr Turn row_in(int i) { return {0.02f + 0.03f * float(i), 0.24f, 0.95f, 3}; }
static ArtPlace place_of(int wear) { return wear == GameEdit::kDock ? ArtPlace::Dock : wear == GameEdit::kDiscord ? ArtPlace::Discord : ArtPlace::Library; }
static bool square(int wear) { return wear == GameEdit::kDock || wear == GameEdit::kDiscord; }
static bool adjusts(int wear) { return wear == GameEdit::kTile || wear == GameEdit::kLibrary || wear == GameEdit::kDock; }
static constexpr int kW = 408, kH = 218, kSide = 120, kHead = 28, kGap = 4, kPad = 8, kButton = 30, kRowHigh = 30;

// Animation after saving a crop: a flash, then the image flies to the preview. Input is not
// blocked.
static constexpr float kFade = 0.18f, kFlash = 0.2f, kFly0 = 0.22f, kFly = 0.4f, kShotEnd = kFly0 + kFly;
static float step(float t, float each, std::initializer_list<float> steps) {
    const size_t i = size_t(std::max(0.f, t) / each);
    return i < steps.size() ? *(steps.begin() + i) : 0.f;
}
static void ring(Canvas& c, const Rect& r, int radius, Color color) {
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x)
            if (on_rim(x, y, r.w, r.h, radius)) c.fill({r.x + x, r.y + y, 1, 1}, color);
}
static Rect lerp_rect(const Rect& a, const Rect& b, float k) {
    auto l = [k](int p, int q) { return int(std::lround(float(p) + float(q - p) * k)); };
    return {l(a.x, b.x), l(a.y, b.y), l(a.w, b.w), l(a.h, b.h)};
}

// Region in a file name: "Aladdin (USA).sfc" -> USA. Empty if there is none.
static std::string region_of(const std::string& file) {
    static const char* const kKnown[] = {"USA", "Europe", "Japan", "World", "Brazil", "Korea", "Asia"};
    for (size_t open = file.find('('); open != std::string::npos; open = file.find('(', open + 1)) {
        const std::string inside = file.substr(open + 1, file.find(')', open) - open - 1);
        for (const char* name : kKnown)
            if (inside.find(name) != std::string::npos) return inside.substr(0, inside.find(','));
    }
    return "";
}
static std::string size_of(const fs::path& file) {
    std::error_code e;
    const uintmax_t bytes = fs::is_regular_file(file, e) ? fs::file_size(file, e) : 0;
    if (e || !bytes) return "";
    char out[32];
    if (bytes < (1u << 20)) std::snprintf(out, sizeof out, "%ju KB", std::max<uintmax_t>(1, bytes >> 10));
    else if (bytes < (1ull << 30)) std::snprintf(out, sizeof out, bytes < (10u << 20) ? "%.1f MB" : "%.0f MB", double(bytes) / double(1 << 20));
    else std::snprintf(out, sizeof out, "%.1f GB", double(bytes) / double(1ull << 30));
    return out;
}

static Rect popup_of(App& app, int cw, int ch) {
    const int w = std::min(kW, cw - 20), h = std::min((w < 380 ? kH + 130 : kH) + popup_foot(app), ch - 40);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
static bool narrow_of(const Rect& r) { return r.w < 380; }
static Rect stage_of(const Rect& r) {
    return narrow_of(r) ? Rect{r.x + kPad, r.y + kPad, r.w - 2 * kPad, 2 * kButton + kGap} : Rect{r.x + kPad, r.y + kPad, std::min(kSide, r.w * 2 / 7), r.h - 2 * kPad};
}
// Everything beside the preview, or below it.
static Rect page_of(const Rect& r) {
    const Rect stage = stage_of(r);
    if (narrow_of(r)) return {stage.x, stage.bottom() + kPad, stage.w, r.bottom() - kPad - stage.bottom() - kPad};
    return {stage.right() + kPad, stage.y, r.right() - kPad - stage.right() - kPad, stage.h};
}
// Without its tabs or header.
static Rect area_of(const Rect& r) {
    const Rect page = page_of(r);
    return {page.x, page.y + kHead + kPad, page.w, page.h - kHead - kPad};
}
static const char* wear_name(int wear) {
    switch (wear) {
        case GameEdit::kLogo: return tr("carregamento", "loading");
        case GameEdit::kDock: return tr("no dock", "on the dock");
        case GameEdit::kDiscord: return tr("no discord", "on discord");
        default: return tr("este ícone", "this icon");
    }
}
static void big_button(App& app, Canvas& c, const Rect& r, const char* const* icon, std::string_view text, bool main, Act act) {
    const Theme& t = app.theme();
    const bool under = app.spots.button(c, r, act);
    c.fill_round(r, main ? app.look.accent : under ? mix(t.panel_light, t.text, 0.15f) : t.panel_light, app.look.key());
    const Color ink = main ? brand::ink : t.text;
    const int marked = icon ? 9 + (text.empty() ? 0 : 7) : 0, x = r.cx() - (marked + Canvas::text_width(text)) / 2;
    if (icon) c.mask(icon, 7, x, r.cy() - 3, ink);
    c.text(x + marked, r.cy() - 2, text, ink);
}

void GameEdit::open(App& app, int game, const std::filesystem::path& path, const std::string& name, int w, int h, SetTile set_tile,
                    const std::filesystem::path& tile_art, const Crop& tile_crop, Detail detail, SetDetail set_detail) {
    const Game* g = game < 0 ? nullptr : &app.library.games()[size_t(game)];
    game_ = game, path_ = path, name_ = name, cells_w_ = std::max(1, w), cells_h_ = std::max(1, h);
    set_tile_ = std::move(set_tile), tile_art_ = tile_art, tile_crop_ = tile_crop;
    set_detail_ = std::move(set_detail), detail_ = detail_shown(detail, cells_w_);
    const std::string core = g ? Library::runner_name(app.library.runner(*g)) : "";
    runners_ = g ? int(app.library.runners(*g).size()) : 0, choice_since_ = 1e9f;
    broken_ = !g || !g->missing().empty();
    const std::string none = tr("nenhum", "none");
    const bool several = g && g->ways.size() > 1;  // A game of Steam with more than one program.
    const bool pc = !g || (g->pc() && !several);
    std::vector<Row> own, look, earns;
    own.push_back({.pt = several ? "programa" : "core", .en = several ? "program" : "core", .value = core.empty() ? none : core, .icon = mask::chip, .soon = pc, .runner = !pc});
    if (set_detail_) own.push_back({.pt = "detalhe", .en = "detail", .value = detail_name(detail_), .icon = mask::layers, .detail = true});
    own.push_back({.pt = "jogo no iidb", .en = "game in iidb", .icon = mask::picture, .soon = !g, .iidb = true, .off = app.settings.iidb_key.empty()});
    if (g && g->system && !g->pc()) {
        own.push_back({.pt = "save na nuvem", .en = "cloud save", .icon = mask::save,
                       .off = !app.account.in() || !app.settings.cloud_saves || std::string(g->system->id) == "ps2", .cloud = true});
        own.push_back({.pt = "sincronizar save", .en = "sync save", .icon = mask::sync, .off = !app.account.in() || !app.settings.cloud_saves, .sync = true});
    }
    for (const int wear : {set_tile_ ? int(kTile) : int(kLibrary), int(kLogo), int(kDock), int(kDiscord)}) look.push_back({.gallery = wear});
    look.push_back({.pt = "som em foco", .en = "hover sound", .icon = mask::speaker, .sound = int(SoundPlace::Hover)});
    look.push_back({.pt = "som ao abrir", .en = "opening sound", .icon = mask::speaker, .sound = int(SoundPlace::Opening)});
    look.push_back({.pt = "nas conquistas", .en = "in achievements", .icon = mask::trophy, .soon = true});
    const bool earned = g && Achievements::supports(*g) && app.achievements.in();
    earns.push_back({.pt = "conquistas neste jogo", .en = "achievements in this game", .icon = mask::trophy, .off = !earned, .earns = Row::Earns::On});
    earns.push_back({.pt = "ganhar de novo (encore)", .en = "earn again (encore)", .icon = mask::undo, .off = !earned, .earns = Row::Earns::Encore});
    earns.push_back({.pt = "conquistas em teste", .en = "ones being tested", .icon = mask::wrench, .off = !earned, .earns = Row::Earns::Unofficial});
    earns.push_back({.pt = "conjuntos", .en = "subsets", .icon = mask::layers, .off = !earned, .earns = Row::Earns::Sets});
    tabs_ = {
        {"ajustes", "settings", mask::sliders, std::move(own)},
        {"aparência", "look", mask::picture, std::move(look)},
        {"conquistas", "achievements", mask::trophy, std::move(earns)},
        {"sobre", "about", mask::info, about(g, path, core)},
    };
    tab_ = row_ = 0, mark_ = list_scroll_ = 0, focus_tab_ = places_tab_ = -1, list_roll_.reset(), rows_in_ = {}, gallery_ = adjust_ = choosing_sound_ = sounds_ = -1, waiting_id_ = 0;
    waiting_file_ = false, small_.clear(), open_ = true;
    searching_ = false, said_ = -1, asked_sets_ = false, syncing_ = app.cloud_saves.syncing();
    name_sounds(app), name_iidb(app);
    discord_ = g ? web_art_of(*g) : std::vector<fs::path>{};
    if (g) app.library.list_gallery(*g);
    // Preload the current images.
    if (!tile_art_.empty()) app.art.ahead(tile_art_);
    if (const fs::path d = worn(app, kDiscord); !d.empty()) app.art.ahead(d);
    for (const ArtPlace p : {ArtPlace::Library, ArtPlace::Dock, ArtPlace::Discord})
        if (const fs::path l = app.art.worn(p, path_); !l.empty()) app.art.ahead(l);
    if (g)
        if (const fs::path l = app.art.logo(*g); !l.empty()) app.art.ahead(l);
    app.mixer.sfx("open");
}

std::vector<GameEdit::Row> GameEdit::about(const Game* g, const fs::path& path, const std::string& core) {
    std::vector<Row> rows;
    if (g && g->system) rows.push_back({.pt = "sistema", .en = "system", .value = g->system->tag, .icon = mask::pad, .tag = rgb(g->system->color)});
    else rows.push_back({.pt = "sistema", .en = "system", .value = tr("desconhecido", "unknown"), .icon = mask::pad});
    const std::string region = region_of(path.filename().string()), size = size_of(path);
    rows.push_back({.pt = "região", .en = "region", .value = region.empty() ? "?" : region, .icon = mask::info});
    if (g && g->pc()) rows.push_back({.pt = "roda com", .en = "runs with", .value = g->proton.empty() ? g->system->id : "proton", .icon = mask::chip});
    else rows.push_back({.pt = "core", .en = "core", .value = core.empty() ? tr("nenhum", "none") : core, .icon = mask::chip});
    rows.push_back({.pt = "tamanho", .en = "size", .value = size.empty() ? "?" : size, .icon = mask::save});
    rows.push_back({.pt = "arquivo", .en = "file", .value = path.filename().string(), .icon = mask::folder});
    return rows;
}

fs::path GameEdit::worn(App& app, int wear) const {
    if (wear == kLogo) return game_ < 0 ? fs::path() : app.art.logo(app.library.games()[size_t(game_)]);
    if (wear == kDiscord) {
        const fs::path chosen = app.art.worn(ArtPlace::Discord, path_);
        return !chosen.empty() || discord_.empty() ? chosen : discord_.front();
    }
    const fs::path chosen = wear == kTile ? tile_art_ : app.art.worn(place_of(wear), path_);
    return chosen == Game::kCoverChosen ? fs::path() : chosen;
}

fs::path GameEdit::shown(App& app, int wear) const {
    const fs::path now = worn(app, wear);
    if (!now.empty() || game_ < 0 || wear == kLogo || wear == kDiscord) return now;
    return app.library.games()[size_t(game_)].wears(wear == kTile ? tile_art_ : app.art.worn(place_of(wear), path_));
}

Crop GameEdit::worn_crop(App& app, int wear) const {
    if (wear == kLogo) return {};
    return wear == kTile ? tile_crop_ : app.art.crop(place_of(wear), path_);
}

void GameEdit::start_adjust(App& app, int wear) {
    adjust_ = wear, crop_ = crop_before_ = worn_crop(app, wear), adjust_in_ = {}, grip_ = {};
    app.mixer.sfx("open");
}

void GameEdit::leave_adjust(App& app, bool kept) {
    adjust_ = -1;
    if (!kept) rows_in_ = {};
    if (seen_.part.w <= 0 || !seen_small_ || !seen_veil_) return;
    shot_ = seen_, shot_.small = *seen_small_, shot_.veil = *seen_veil_, shot_.time = 0, shot_.kept = kept;
    auto shape = [](const Rect& r, int radius) {
        Canvas one;
        one.resize(r.w, r.h), one.clear(0), one.fill_round({0, 0, r.w, r.h}, brand::cream | 0xff000000u, radius);
        return one.image();
    };
    if (kept) shot_.flash = shape(shot_.part, shot_.round);
    (void)app;
}

void GameEdit::set_crop(App& app, const Crop& crop) {
    if (adjust_ == kTile && set_tile_) tile_crop_ = crop, set_tile_(tile_art_, crop);
    else app.art.set(place_of(adjust_), path_, app.art.worn(place_of(adjust_), path_), crop);
    changed_ = true, ++behind_;
}

void GameEdit::next_runner(App& app, int way) {
    if (game_ < 0) return;
    Game& g = app.library.games()[size_t(game_)];
    const std::vector<std::string> all = app.library.runners(g);
    runners_ = int(all.size());
    if (all.size() < 2)
        return app.mixer.sfx("back"), app.alert(all.empty() ? tr("nenhum core roda este jogo: baixe um na loja", "no core runs this game: get one in the store")
                                                            : tr("só este core roda este jogo: baixe outro na loja", "only this core runs this game: get another in the store"));
    const int n = int(all.size()), at = int(std::find(all.begin(), all.end(), app.library.runner(g)) - all.begin());
    const std::string& next = all[size_t(at >= n ? 0 : (at + way + n) % n)];
    if (!app.library.run_with(g, next)) return app.mixer.sfx("back");
    app.settings.game_cores[g.path.string()] = next;
    app.settings.save();
    const std::string name = Library::runner_name(next);
    for (Tab& tab : tabs_)
        for (Row& row : tab.rows)
            if (row.runner) row.value = name;
    tabs_.back().rows = about(&g, path_, name);
    broken_ = !g.missing().empty();
    choice_since_ = 0, choice_way_ = way;
    app.mixer.sfx("nav");
}

void GameEdit::next_detail(App& app, int way) {
    const int all = details_for(cells_w_);
    detail_ = Detail((std::min(int(detail_), all - 1) + way + all) % all);
    set_detail_(detail_), ++behind_;
    for (Row& row : tabs_[0].rows)
        if (row.detail) row.value = detail_name(detail_);
    choice_since_ = 0, choice_way_ = way;
    app.mixer.sfx("nav");
}

void GameEdit::turn_cloud(App& app) {
    if (!app.account.in()) return app.mixer.sfx("back"), app.alert(tr("precisa de uma conta: entre em ajustes > sistema", "it takes an account: sign in at settings > system"));
    if (!app.settings.cloud_saves) return app.mixer.sfx("back"), app.alert(tr("a nuvem está desligada em ajustes > saves", "the cloud is off in settings > saves"));
    const Game& g = app.library.games()[size_t(game_)];
    // Its memory card has the saves of all the games.
    if (std::string(g.system->id) == "ps2") return app.mixer.sfx("back"), app.alert(tr("o cartão do ps2 é de todos os jogos: vale o de ajustes > saves", "the card of the ps2 is of all the games: the one in settings > saves applies"));
    app.settings.set_cloud_save(g, !app.settings.cloud_save(g.path.string())), app.cloud_saves.look_again();
    choice_since_ = 0;
    app.mixer.sfx("nav");
}

void GameEdit::sync_save(App& app) {
    if (!app.account.in()) return app.mixer.sfx("back"), app.alert(tr("precisa de uma conta: entre em ajustes > sistema", "it takes an account: sign in at settings > system"));
    if (!app.settings.cloud_saves) return app.mixer.sfx("back"), app.alert(tr("a nuvem está desligada em ajustes > saves", "the cloud is off in settings > saves"));
    const Game& g = app.library.games()[size_t(game_)];
    if (!app.settings.cloud_save(g.path.string())) return app.mixer.sfx("back"), app.alert(tr("ligue o save na nuvem deste jogo", "turn on the cloud save of this game"));
    if (syncing_) return;
    if (!app.cloud_saves.sync(app, g))
        return app.mixer.sfx("back"), app.alert(app.open_game() ? tr("feche o jogo aberto para sincronizar", "close the open game to sync") : tr("não dá para sincronizar agora", "it can't sync now"));
    syncing_ = true, app.mixer.sfx("ok");
}

void GameEdit::name_sync(App& app) {
    const auto row = std::find_if(tabs_[0].rows.begin(), tabs_[0].rows.end(), [](const Row& r) { return r.sync; });
    if (row == tabs_[0].rows.end()) return;
    const CloudSaves::About save = app.cloud_saves.of(app, app.library.games()[size_t(game_)]);
    const bool ended = syncing_ && !app.cloud_saves.syncing();
    syncing_ = app.cloud_saves.syncing();
    row->value = syncing_ ? tr("sincronizando...", "syncing...") : save.time ? save.text + " // " + when_text(save.time) : save.text;
    if (!ended) return;
    if (!app.cloud_saves.synced()) return app.mixer.sfx("back"), app.alert(tr("não deu para sincronizar: veja a internet", "it could not sync: check the internet"));
    app.mixer.sfx("nav");
    if (save.state == CloudSave::Saved) app.alert(tr("save sincronizado", "save synced"));
    else if (save.state == CloudSave::Sending) app.alert(tr("há dois saves diferentes: abra o jogo e escolha", "there are two different saves: open the game and choose"));
    else app.alert(tr("nada na nuvem: ", "nothing in the cloud: ") + save.text);
}

// The server says which ones, by the file and by what the player chose on the site.
void GameEdit::name_sets(App& app) {
    Row& row = tabs_[2].rows.back();
    const Game* const g = row.off ? nullptr : &app.library.games()[size_t(game_)];
    if (!g) return;
    if (tab_ == 2 && !std::exchange(asked_sets_, true)) app.achievements.want(*g, true);
    const AchievementSet* const set = app.achievements.set(*g);
    row.value = app.achievements.page(*g).empty() ? tr("nenhum", "none") : !set || set->parts.empty() ? "..." : set->parts.size() == 1 ? tr("principal", "main") : tr("principal + ", "main + ") + std::to_string(set->parts.size() - 1);
}

static bool Settings::GameOwn::* own_of(GameEdit::Row::Earns what) {
    return what == GameEdit::Row::Earns::On ? &Settings::GameOwn::achievements : what == GameEdit::Row::Earns::Encore ? &Settings::GameOwn::encore : &Settings::GameOwn::unofficial;
}

void GameEdit::turn_earns(App& app, Row::Earns what) {
    const Game* const g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    if (!g || !Achievements::supports(*g)) return app.mixer.sfx("back"), app.alert(tr("esse jogo não tem conquistas aqui", "this game has no achievements here"));
    if (!app.achievements.in()) return app.mixer.sfx("back"), app.alert(tr("conecte o retroachievements em ajustes > sistema > integrações", "connect retroachievements in settings > system > integrations"));
    if (what != Row::Earns::On && !app.settings.earns(path_.string(), &Settings::GameOwn::achievements))
        return app.mixer.sfx("back"), app.alert(tr("as conquistas deste jogo estão desligadas", "the achievements of this game are off"));
    if (what == Row::Earns::Sets) {
        // Only the site can change them: it sends the chosen ones as the game opens.
        const std::string page = app.achievements.page(*g);
        if (page.empty()) return app.mixer.sfx("back"), app.alert(tr("esse jogo não tem conquistas", "this game has no achievements"));
        app.visible ? void(open_in_system(page)) : log("open %s", page.c_str());
        return app.mixer.sfx("ok"), app.alert(tr("no site, em subset configuration. os desafios vêm desligados", "on the site, in subset configuration. challenges are off at first"));
    }
    app.settings.set_earns(*g, own_of(what), !app.settings.earns(path_.string(), own_of(what)));
    if (app.open_game()) app.alert(tr("vale na próxima vez que o jogo abrir", "it applies the next time the game opens"));
    choice_since_ = 0;
    app.mixer.sfx("nav");
}

void GameEdit::fill_gallery(App& app) {
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    cells_.assign(gallery_ == kDiscord ? 0 : 1, Offer{});
    if (!g) return;
    std::vector<fs::path> listed;
    for (Offer& o : offers_of(*g, gallery_ == kLogo ? ArtKind::Logo : ArtKind::Art)) {
        app.art.ahead(o.file.empty() ? o.thumb : o.file);
        if (!o.file.empty()) listed.push_back(o.file);
        cells_.push_back(std::move(o));
    }
    for (const fs::path& p : gallery_ == kLogo ? logos_of(*g) : gallery_ == kDiscord ? discord_ : art_of(*g))
        if (std::find(listed.begin(), listed.end(), p) == listed.end()) {
            app.art.ahead(p);
            Offer own;
            own.file = p, own.moves = moves(p), cells_.push_back(std::move(own));
        }
}

void GameEdit::open_gallery(App& app, int wear) {
    gallery_ = wear;
    fill_gallery(app);
    if (cells_.empty()) return gallery_ = -1, app.mixer.sfx("back"), app.alert(tr("nenhuma imagem do iidb ou do launchbox com endereço: o discord mostra o gato",
                                                                                  "no picture of iidb or launchbox with an address: discord shows the cat"));
    const fs::path now = worn(app, wear);
    const auto it = std::find_if(cells_.begin(), cells_.end(), [&](const Offer& o) { return o.file == now && (!now.empty() || !o.id); });
    pick_ = it == cells_.end() ? 0 : int(it - cells_.begin()), waiting_file_ = false, choosing_sound_ = -1, waiting_id_ = 0, asking_ffmpeg_ = false;
    grid_.start(pick_), grid_.looks_first = true;
    app.mixer.sfx("open");
}

void GameEdit::wear(App& app, const fs::path& choice) {
    // Store the generated cover explicitly, so images downloaded later don't replace it.
    const fs::path art = choice.empty() && gallery_ != kLogo && gallery_ != kDiscord ? Game::kCoverChosen : choice;
    if (gallery_ == kTile && set_tile_) tile_art_ = art, tile_crop_ = {}, set_tile_(art, {});
    else if (gallery_ == kLogo) app.art.set_logo(path_, art);
    else app.art.set(place_of(gallery_), path_, art);
    changed_ = true, ++behind_;
}

void GameEdit::take_file(App& app, const fs::path& file) {
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    const fs::path kept = g ? import_art(*g, file, gallery_ == kLogo ? ArtKind::Logo : ArtKind::Art) : fs::path();
    if (kept.empty() || !app.art.image_now(kept)) return app.alert(tr("não deu para abrir essa imagem", "that picture could not be opened")), app.mixer.sfx("back");
    Offer own;
    own.file = kept, own.moves = moves(kept), cells_.push_back(std::move(own)), pick_ = int(cells_.size()) - 1;
    wear(app, kept);
    app.mixer.sfx("ok");
}

static fs::path sound_now(App& app, const Game& g, SoundPlace place) {
    const fs::path now = app.art.sound(place, g);
    return now.empty() && place == SoundPlace::Hover ? kSilence : now;
}

// Name on iiDB ("Stage Start"), or a numbered "iidb" or "custom".
static std::string sound_name(const Game& g, const fs::path& file, const std::vector<Offer>& offers) {
    if (file.empty()) return "catui";
    if (file == kSilence) return tr("nenhum", "none");
    int iidb = 0, own = 0;
    for (const fs::path& s : sounds_of(g)) {
        (s.parent_path() == g.media_dir() ? iidb : own) += 1;
        if (s != file) continue;
        for (const Offer& o : offers)
            if (o.file == file && !o.name.empty()) return o.name;
        return s.parent_path() == g.media_dir() ? "iidb " + std::to_string(iidb) : tr("próprio ", "custom ") + std::to_string(own);
    }
    return "?";
}

void GameEdit::name_sounds(App& app) {
    if (game_ < 0) return;
    const Game& g = app.library.games()[size_t(game_)];
    const std::vector<Offer> offers = offers_of(g, ArtKind::Sound);
    for (Tab& tab : tabs_)
        for (Row& row : tab.rows)
            if (row.sound >= 0) row.value = sound_name(g, sound_now(app, g, SoundPlace(row.sound)), offers);
}

static void play_sound(App& app, const fs::path& sound) {
    if (sound.empty()) app.mixer.bite(""), app.mixer.sfx("launch");
    else app.mixer.bite(sound == kSilence ? "" : sound.string());
}

void GameEdit::fill_sounds(App& app) {
    const Game& g = app.library.games()[size_t(game_)];
    const std::vector<Offer> offers = offers_of(g, ArtKind::Sound);
    picks_.clear();
    picks_.push_back({{}, 0, true, tr("do computador...", "from the computer..."), 0, mask::folder});
    if (sounds_ == int(SoundPlace::Opening)) picks_.push_back({{}, 0, false, "catui", 0, mask::speaker});
    std::vector<fs::path> listed;
    for (const Offer& o : offers) {
        picks_.push_back({o.file, o.file.empty() ? o.id : 0, false, o.name.empty() ? "iidb" : o.name, o.seconds, o.file.empty() ? mask::import : mask::speaker});
        if (!o.file.empty()) listed.push_back(o.file);
    }
    for (const fs::path& f : sounds_of(g))
        if (std::find(listed.begin(), listed.end(), f) == listed.end()) picks_.push_back({f, 0, false, sound_name(g, f, offers), 0, mask::speaker});
    picks_.push_back({kSilence, 0, false, tr("nenhum", "none"), 0, mask::mute});
}

void GameEdit::open_sounds(App& app, int place) {
    if (game_ < 0) return app.mixer.sfx("back");
    const Game& g = app.library.games()[size_t(game_)];
    sounds_ = place;
    fill_sounds(app);
    const fs::path now = sound_now(app, g, SoundPlace(place));
    sound_at_ = 0;
    for (size_t k = 0; k < picks_.size(); ++k)
        if (!picks_[k].import && !picks_[k].id && picks_[k].file == now) sound_at_ = int(k);
    heard_ = sound_at_, sound_lit_ = float(sound_at_), sound_scroll_ = float(std::max(0, sound_at_ - 2)), sound_roll_.reset(), sounds_in_ = {}, touched_sound_ = -1;
    app.mixer.sfx("open");
}

void GameEdit::choose_sound(App& app, int k) {
    const Game& g = app.library.games()[size_t(game_)];
    const Pick pick = picks_[size_t(k)];
    if (pick.import) {
        choosing_sound_ = sounds_, waiting_file_ = false, sounds_ = -1, rows_in_ = {};
        return choose_file("Sounds", "mp3;ogg;wav", home_dir() / "Music"), app.mixer.sfx("open");
    }
    if (pick.id) {
        if (!app.library.downloading(g, pick.id)) app.library.download(g, pick.id);
        waiting_id_ = pick.id;
        return app.mixer.sfx("ok");
    }
    app.art.set_sound(SoundPlace(sounds_), g.path, pick.file);
    name_sounds(app), sounds_ = -1, rows_in_ = {};
    app.mixer.sfx("ok");
    if (heard_ != k) play_sound(app, pick.file);
}

void GameEdit::take_sound(App& app, const fs::path& file) {
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    const fs::path kept = g ? import_art(*g, file, ArtKind::Sound) : fs::path();
    if (kept.empty()) return app.alert(tr("esse arquivo não é um som (mp3, ogg, wav)", "that file is not a sound (mp3, ogg, wav)")), app.mixer.sfx("back");
    app.art.set_sound(SoundPlace(choosing_sound_), g->path, kept);
    name_sounds(app);
    play_sound(app, kept);
}

void GameEdit::name_iidb(App& app) {
    if (game_ < 0) return;
    const Game& g = app.library.games()[size_t(game_)];
    for (Tab& tab : tabs_)
        for (Row& row : tab.rows)
            if (row.iidb) row.value = row.off ? tr("falta a chave", "needs its key") : app.library.choosing(g) ? tr("baixando...", "downloading...") : g.iidb ? g.iidb_name : tr("não achado", "not found");
}

void GameEdit::identified(App& app) {
    const Game& g = app.library.games()[size_t(game_)];
    const int64_t said = std::exchange(said_, -1);
    name_iidb(app);
    if (said ? g.iidb != said || !g.chosen : g.chosen) return app.mixer.sfx("back"), app.alert(tr("não deu para baixar: veja a internet", "it could not be downloaded: check the internet"));
    name_ = g.name, discord_ = web_art_of(g), small_.clear(), changed_ = true, ++behind_;
    name_sounds(app);
    app.library.list_gallery(g);
    app.mixer.sfx("nav");
    // iiDB has the game, but no media. Tell the player, since nothing else changes.
    if (g.chosen && web_art_of(g).empty() && logos_of(g).empty())
        app.alert(app.settings.launchbox ? tr("o iidb ainda não tem mídia dele: procurando no launchbox", "iidb has no media of it yet: looking in launchbox")
                                         : tr("o iidb ainda não tem mídia dele: ligue o launchbox nas integrações", "iidb has no media of it yet: turn on launchbox in the integrations"));
}

// Applies a finished download, or updates the open list when the gallery arrives.
void GameEdit::arrived(App& app) {
    if (game_ < 0) return;
    const Game& g = app.library.games()[size_t(game_)];
    if (said_ >= 0 && !app.library.choosing(g)) identified(app);
    else name_iidb(app);
    if (!waiting_id_ && sounds_ >= 0) {
        const Pick was = picks_[size_t(sound_at_)];
        fill_sounds(app);
        const auto it = std::find_if(picks_.begin(), picks_.end(), [&](const Pick& p) { return p.import == was.import && p.id == was.id && p.file == was.file; });
        sound_at_ = it == picks_.end() ? std::min(sound_at_, int(picks_.size()) - 1) : int(it - picks_.begin()), heard_ = sound_at_;
        return;
    }
    if (!waiting_id_ && gallery_ >= 0) {
        const Offer was = pick_ < int(cells_.size()) ? cells_[size_t(pick_)] : Offer{};
        fill_gallery(app);
        const auto it = std::find_if(cells_.begin(), cells_.end(), [&](const Offer& o) { return was.id ? o.id == was.id : o.file == was.file; });
        pick_ = it == cells_.end() ? std::min(pick_, gallery_count() - 1) : int(it - cells_.begin());
        return;
    }
    if (!waiting_id_ || app.library.downloading(g, waiting_id_)) return;
    const int64_t id = std::exchange(waiting_id_, 0);
    fs::path file;
    for (const Offer& o : offers_of(g, gallery_ == kLogo ? ArtKind::Logo : sounds_ >= 0 ? ArtKind::Sound : ArtKind::Art))
        if (o.id == id) file = o.file;
    if (file.empty()) return app.mixer.sfx("back"), app.alert(tr("não deu para baixar: veja a internet", "it could not be downloaded: check the internet"));
    // Only focus it. The player selects it with Ok after seeing or hearing it.
    if (sounds_ >= 0) {
        fill_sounds(app);
        heard_ = sound_at_, play_sound(app, file);
        return;
    }
    if (gallery_ < 0) return;
    app.art.image_now(file);
    fill_gallery(app);
    if (const auto it = std::find_if(cells_.begin(), cells_.end(), [&](const Offer& o) { return o.file == file; }); it != cells_.end()) pick_ = int(it - cells_.begin());
    app.mixer.sfx("nav");
}

void GameEdit::choose_cell(App& app) {
    if (const Offer* o = offer_at(pick_)) {
        const Game& g = app.library.games()[size_t(game_)];
        if (!app.library.downloading(g, o->id)) app.library.download(g, o->id);
        waiting_id_ = o->id;
        return app.mixer.sfx("ok");
    }
    wear(app, cell_file(pick_)), gallery_ = -1, rows_in_ = {};
    app.mixer.sfx("ok");
}

void GameEdit::turn(App& app, int tab) {
    tab_ = tab, row_ = 0, list_scroll_ = 0, list_roll_.reset(), rows_in_ = {};
    app.mixer.sfx("page");
}

std::vector<Rect> GameEdit::places(int w, int h) const {
    const std::vector<Row>& rows = tabs_[size_t(tab_)].rows;
    const bool pairs = w >= 240;
    std::vector<Rect> out;
    int y = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        const int half = (w - kGap) / 2;
        if (pairs && rows[i].half() && i + 1 < rows.size() && rows[i + 1].half()) out.push_back({0, y, half, h}), out.push_back({w - half, y, half, h}), ++i;
        else out.push_back({0, y, w, h});
        y += h + kGap;
    }
    return out;
}

// Up and down go around.
void GameEdit::step_row(App& app, int dx, int dy) {
    const std::vector<Rect> at = places_tab_ == tab_ ? places_ : places(kW, 1);
    const Rect from = at[size_t(row_)];
    int to = row_;
    if (dx) {
        if (const int next = row_ + dx; next >= 0 && next < int(at.size()) && at[size_t(next)].y == from.y) to = next;
    } else {
        const int n = int(at.size());
        int next = row_;
        do next = (next + dy + n) % n;
        while (at[size_t(next)].y == from.y && next != row_);
        to = next;
        // The one in the same column, in a line of two.
        for (int i = 0; i < n; ++i)
            if (at[size_t(i)].y == at[size_t(next)].y && at[size_t(i)].x == from.x) to = i;
    }
    if (to != row_) row_ = to, app.mixer.sfx("nav");
}

int GameEdit::shown_wear() const {
    if (adjust_ >= 0) return adjust_;
    if (gallery_ >= 0) return gallery_;
    return set_tile_ ? kTile : kLibrary;
}

// With a finger, the buttons of these pages are already on the screen.
bool GameEdit::footless(const App& app) const { return app.input.touching() && (adjust_ >= 0 || (gallery_ >= 0 && !asking_ffmpeg_)); }

void GameEdit::act(App& app, Act a) {
    if (!open_) return;
    if (searching_) {
        const GameSearch::Went went = search_.act(app, a);
        if (went == GameSearch::Went::Stay) return;
        searching_ = false, rows_in_ = {};
        if (went == GameSearch::Went::Back) return;
        said_ = search_.chosen();
        app.library.choose(app.library.games()[size_t(game_)], said_);
        return name_iidb(app), app.mixer.sfx("ok");
    }
    if (sounds_ >= 0) {
        const int n = int(picks_.size());
        switch (a) {
            case Act::Up:
            case Act::Down: sound_at_ = (sound_at_ + (a == Act::Down ? 1 : n - 1)) % n; return app.mixer.sfx("nav");
            case Act::Ok: return choose_sound(app, sound_at_);
            case Act::Back:
            case Act::Menu:
            case Act::Edit: sounds_ = -1, rows_in_ = {}, waiting_id_ = 0, app.mixer.bite(""), app.mixer.sfx("back"); return;
            default: return;
        }
    }
    if (asking_ffmpeg_) {
        // Stay on this page. update() continues once it's installed.
        if (a == Act::Ok) bring_ffmpeg(app);
        else if (a == Act::Back || a == Act::Menu || a == Act::Edit) asking_ffmpeg_ = false, app.mixer.sfx("back");
        return;
    }
    // Held directions are handled in update(). A single press is one step, for scripts.
    if (adjust_ >= 0) {
        const bool held = app.input.holding(a);
        switch (a) {
            case Act::Left: if (!held) crop_.x -= 0.1f; break;
            case Act::Right: if (!held) crop_.x += 0.1f; break;
            case Act::Up: if (!held) crop_.y -= 0.1f; break;
            case Act::Down: if (!held) crop_.y += 0.1f; break;
            case Act::PrevPage: if (!held) crop_.zoom /= 1.1f; break;
            case Act::NextPage: if (!held) crop_.zoom *= 1.1f; break;
            case Act::View: crop_ = {}, app.mixer.sfx("nav"); break;
            case Act::Ok: set_crop(app, seen_.part.w > 0 ? seen_.framed : crop_), leave_adjust(app, true), app.mixer.sfx("flash"); return;
            case Act::Back:
            case Act::Menu:
            case Act::Edit: leave_adjust(app, false), app.mixer.sfx("back"); return;
            default: return;
        }
        crop_ = {std::clamp(crop_.zoom, 1.f, kMostCrop), std::clamp(crop_.x, -1.f, 1.f), std::clamp(crop_.y, -1.f, 1.f)};
        return;
    }
    if (gallery_ >= 0) {
        const int n = gallery_count();
        switch (a) {
            case Act::Left:
            case Act::Right:
            case Act::Up:
            case Act::Down:
                if (const int to = grid_.go(a, pick_, n); to != pick_) pick_ = to, app.mixer.sfx("nav");
                return;
            case Act::Ok:
                // This GIF needs ffmpeg, so offer to install it first.
                if (pick_ < int(cells_.size()) && cells_[size_t(pick_)].moves &&
                    (offer_at(pick_) ? !app.animations.has_tool() : app.animations.state(cell_file(pick_)) == Animations::NoTool))
                    return asking_ffmpeg_ = true, app.mixer.sfx("open");
                return choose_cell(app);
            case Act::View:
                if (offer_at(pick_) || !adjusts(gallery_)) return;
                if (cell_file(pick_) != worn(app, gallery_)) wear(app, cell_file(pick_));
                return start_adjust(app, std::exchange(gallery_, -1));
            case Act::Edit:
                if (imports()) waiting_file_ = true, choose_image_file(), app.mixer.sfx("open");
                return;
            case Act::Back:
            case Act::Menu: gallery_ = -1, rows_in_ = {}, waiting_id_ = 0, app.mixer.sfx("back"); return;
            default: return;
        }
    }
    switch (a) {
        case Act::Left:
        case Act::Right:
            if (tabs_[size_t(tab_)].rows[size_t(row_)].runner) return next_runner(app, a == Act::Right ? 1 : -1);
            if (tabs_[size_t(tab_)].rows[size_t(row_)].detail) return next_detail(app, a == Act::Right ? 1 : -1);
            if (tabs_[size_t(tab_)].rows[size_t(row_)].cloud) return turn_cloud(app);
            if (const Row::Earns what = tabs_[size_t(tab_)].rows[size_t(row_)].earns; what != Row::Earns::None) return turn_earns(app, what);
            return step_row(app, a == Act::Right ? 1 : -1, 0);
        case Act::PrevPage:
        case Act::NextPage: {
            const int to = std::clamp(tab_ + (a == Act::NextPage ? 1 : -1), 0, int(tabs_.size()) - 1);
            if (to != tab_) turn(app, to);
            return;
        }
        case Act::Up:
        case Act::Down:
            return step_row(app, 0, a == Act::Down ? 1 : -1);
        case Act::Ok: {
            const Row& row = tabs_[size_t(tab_)].rows[size_t(row_)];
            if (row.gallery >= 0) return open_gallery(app, row.gallery);
            if (row.soon) return app.mixer.sfx("back"), app.alert(tr("em breve", "coming soon"));
            if (row.cloud) return turn_cloud(app);
            if (row.sync) return sync_save(app);
            if (row.earns != Row::Earns::None) return turn_earns(app, row.earns);
            if (row.off) return app.mixer.sfx("back"), app.alert(tr("ponha a chave do iidb em ajustes > sistema > integrações", "put the key of iidb in settings > system > integrations"));
            if (row.runner) return next_runner(app, 1);
            if (row.detail) return next_detail(app, 1);
            if (row.sound >= 0) return open_sounds(app, row.sound);
            if (row.iidb) return searching_ = true, search_.open(app, app.library.games()[size_t(game_)]);
            return app.mixer.sfx("ok");
        }
        case Act::View: {
            const int g = tabs_[size_t(tab_)].rows[size_t(row_)].gallery;
            if (adjusts(g)) start_adjust(app, g);
            return;
        }
        case Act::Back:
        case Act::Menu:
        case Act::Edit: open_ = false, waiting_file_ = false, choosing_sound_ = -1, app.mixer.bite(""), app.mixer.sfx("back"); return;
        default: return;
    }
}

void GameEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    choice_since_ += float(dt);
    if (open_) name_sets(app), name_sync(app);
    rows_in_.update(app.look, dt), adjust_in_.update(app.look, dt);
    if (shot_.time >= 0) {
        const float was = shot_.time;
        if (shot_.kept && was < kFly0 && was + float(dt) >= kFly0) rows_in_ = {};
        if ((shot_.time += float(dt)) > kShotEnd) shot_ = {};
    }
    if (const int at = row_ + 100 * tab_ + (sounds_ >= 0 ? 10000 * (sound_at_ + 1) : 0); at != held_at_) held_at_ = at, held_ = 0;
    else held_ += float(dt);
    if (adjust_ >= 0) {  // Frame rate independent.
        const Input& in = app.input;
        const std::array<int16_t, 4> stick{in.axis(0), in.axis(1), in.axis(2), in.axis(3)};
        auto axis = [](int16_t v) { const float k = float(v) / 32767; return std::fabs(k) < 0.2f ? 0.f : (k - std::copysign(0.2f, k)) / 0.8f; };
        const float x = float(in.holding(Act::Right)) - float(in.holding(Act::Left)) + axis(stick[0]);
        const float y = float(in.holding(Act::Down)) - float(in.holding(Act::Up)) + axis(stick[1]);
        const float z = float(in.holding(Act::NextPage)) - float(in.holding(Act::PrevPage)) - axis(stick[3]);
        // Slower when zoomed in, so it feels the same.
        const float by = float(dt) * 1.3f / std::sqrt(crop_.zoom);
        crop_.x = std::clamp(crop_.x + std::clamp(x, -1.f, 1.f) * by, -1.f, 1.f), crop_.y = std::clamp(crop_.y + std::clamp(y, -1.f, 1.f) * by, -1.f, 1.f);
        crop_.zoom = std::clamp(crop_.zoom * std::exp(std::clamp(z, -1.f, 1.f) * float(dt) * 1.4f), 1.f, kMostCrop);
        grip(app);
    }
    mark_ = follow(mark_, float(tab_), dt, 18);
    if (places_tab_ == tab_ && row_ < int(places_.size())) {
        constexpr int kPeek = 20;  // Shows there is another row.
        const Rect& at = places_[size_t(row_)];
        const std::array<float, 4> to{float(at.x), float(at.y), float(at.w), float(at.h)};
        for (size_t i = 0; i < 4; ++i) focus_[i] = focus_tab_ == tab_ ? follow(focus_[i], to[i], dt, 22) : to[i];
        focus_tab_ = tab_;
        const float step = float(list_step_), least = std::clamp(float(at.bottom() + kPeek - list_high_) / step, 0.f, list_most_);
        const float most = std::clamp(float(at.y - kPeek) / step, least, std::max(least, list_most_));
        list_scroll_ = follow(list_scroll_, list_roll_.to(row_ + 100 * tab_, std::clamp(list_scroll_, least, most)), dt, 18);
    }
    if (choosing_sound_ >= 0)
        if (std::string file = take_chosen_file(); !file.empty()) take_sound(app, file), choosing_sound_ = -1;
    if (art_seen_ != app.library.art_changes()) art_seen_ = app.library.art_changes(), arrived(app);
    if (asking_ffmpeg_ && app.animations.has_tool()) asking_ffmpeg_ = false, choose_cell(app);
    if (open_ && searching_) search_.update(app, dt);
    sounds_in_.update(app.look, dt);
    if (sounds_ >= 0) {
        const int n = int(picks_.size()), end = std::max(0, n - sounds_shown_);
        const int from = std::clamp(sound_at_ + 2 - sounds_shown_, 0, end), to = std::clamp(sound_at_ - 1, from, end);
        sound_scroll_ = follow(sound_scroll_, sound_roll_.to(sound_at_, float(std::clamp(int(std::lround(sound_scroll_)), from, to))), dt, 18);
        sound_lit_ = follow(sound_lit_, float(sound_at_), dt, 22);
        if (sound_at_ != heard_ && sound_at_ < n) {
            heard_ = sound_at_;
            const Pick& p = picks_[size_t(heard_)];
            if (p.import || p.id) app.mixer.bite("");
            else play_sound(app, p.file);
        }
    }
    if (gallery_ < 0) return;
    if (waiting_file_)
        if (std::string file = take_chosen_file(); !file.empty()) waiting_file_ = false, take_file(app, file);
    if (!app.input.dropped.empty()) take_file(app, app.input.dropped), app.input.dropped.clear();
    grid_.update(pick_, dt);
}

void GameEdit::fresh_small(App& app) {
    if (small_.size() <= 80 && small_arrived_ == app.art.arrived()) return;
    small_.clear(), small_arrived_ = app.art.arrived();
    seen_small_ = seen_veil_ = nullptr;
}

// Checkerboard behind images with transparency.
static void draw_checker(App& app, Canvas& c, const Rect& r, int radius) {
    if (r.w < 2 || r.h < 2) return;
    const Theme& t = app.theme();
    const Color light = mix(t.panel_light, t.panel, 0.2f), dark = mix(t.panel_light, t.panel, 0.6f);
    const int sq = std::max(3, std::min(r.w, r.h) / 10);
    Image squares(r.w, r.h);
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) squares.at(x, y) = ((x / sq + y / sq) & 1) ? dark : light;
    c.picture(squares, r, radius, 1, 0, 0);
}

void GameEdit::put(App& app, Canvas& c, const fs::path& art, const Rect& at, int round, const Crop& crop) {
    fresh_small(app);
    auto [it, made] = small_.try_emplace({art.string() + "|" + std::to_string(crop.zoom) + std::to_string(crop.x) + std::to_string(crop.y), at.w, at.h});
    if (made) it->second = game_picture(app, game_, name_, at.w, at.h, art, crop);
    auto fine = art.empty() ? nullptr : app.art.image(art);
    const bool clear = fine && fine->see_through();
    if (fine)
        if (auto frame = moving_frame(app, moving_, art)) fine = std::move(frame);
    // Don't crop images with transparency. Show them whole, over a checkerboard.
    if (clear) {
        draw_checker(app, c, at, round);
        const float k = std::min(float(at.w) / float(fine->w), float(at.h) / float(fine->h));
        const int w = std::max(1, int(float(fine->w) * k)), h = std::max(1, int(float(fine->h) * k));
        auto [fit, fresh] = small_.try_emplace({"fit:" + art.string(), w, h});
        if (fresh) fit->second = fit_inside(*fine, w, h);
        return c.fine_clear(fine, fit->second, {at.cx() - w / 2, at.cy() - h / 2, w, h});
    }
    if (fine) c.fine(fine, it->second, at, round, 1, 0, 0, 1, crop);
    else c.picture(it->second, at, round, 1, 0, 0);
}

void GameEdit::put_logo(App& app, Canvas& c, const fs::path& logo, const Rect& at) {
    fresh_small(app);
    const auto image = logo.empty() ? nullptr : app.art.image(logo);
    auto [it, made] = small_.try_emplace({"logo:" + logo.string(), at.w, at.h});
    if (made) {
        const Image& from = image ? *image : logo_placeholder();
        it->second = image || from.w > at.w || from.h > at.h ? fit_inside(from, at.w, at.h) : from;
    }
    const Image& p = it->second;
    const Rect to{at.cx() - p.w / 2, at.cy() - p.h / 2, p.w, p.h};
    if (image) c.fine_clear(image, p, to);
    else c.blend(p, to.x, to.y);
}

void GameEdit::draw(App& app, Canvas& c) {
    if (!is_seen() || tabs_.empty()) return;
    const Rect r = popup_of(app, c.w(), c.h());
    std::vector<Hint> hints;
    if (footless(app)) hints.clear();
    else if (adjust_ >= 0) hints = {{Act::Ok, tr("guardar", "keep")}, {Act::View, tr("resetar", "reset")}, {Act::Back, tr("voltar", "back")}};
    else if (asking_ffmpeg_ && (app.store.bringing() == kFfmpeg || app.store.queued(kFfmpeg) || app.store.wanted == kFfmpeg)) hints = {{Act::Back, tr("voltar", "back")}};
    else if (asking_ffmpeg_) hints = {{Act::Ok, tr("baixar", "download")}, {Act::Back, tr("voltar", "back")}};
    else if (searching_) hints = search_.hints(app);
    else if (sounds_ >= 0) {
        const Pick& p = picks_[size_t(sound_at_)];
        hints = {{Act::Ok, p.import ? tr("importar", "import") : p.id ? tr("baixar", "download") : tr("usar", "use")}, {Act::Back, tr("voltar", "back")}};
    } else if (gallery_ >= 0) {
        const bool offer = offer_at(pick_);
        hints = {{Act::Ok, offer ? tr("baixar", "download") : tr("usar", "use")}};
        if (!offer && adjusts(gallery_)) hints.push_back({Act::View, tr("ajustar", "adjust")});
        if (imports()) hints.push_back({Act::Edit, tr("importar", "import")});
        hints.push_back({Act::Back, tr("voltar", "back")});
    } else {
        if (tabs_[size_t(tab_)].rows[size_t(row_)].runner) hints = {{Act::Left, game_ >= 0 && app.library.games()[size_t(game_)].pc() ? tr("trocar programa", "change program") : tr("trocar core", "change core")}};
        else hints = {{Act::Ok, tr("escolher", "select")}};
        if (const int g = tabs_[size_t(tab_)].rows[size_t(row_)].gallery; adjusts(g)) hints.push_back({Act::View, tr("ajustar", "adjust")});
        hints.push_back({Act::Back, tr("fechar", "close")});
    }
    draw_popup(app, c, layer_, r, out_, open_, std::move(hints), [&](Canvas& on, const Rect& body) {
        if (searching_ && search_.on_screen(app)) return search_.draw_typing(app, on, {body.x + 10, body.y + 8, body.w - 20, body.h - 14});
        draw_inside(app, on, body), draw_shot(app, on);
    }, behind_);
}

void GameEdit::draw_inside(App& app, Canvas& c, const Rect& r) {
    const bool landing = shot_.kept && shot_.time >= 0 && shot_.time < kFly0, listed = adjust_ < 0 && gallery_ < 0 && sounds_ < 0 && !searching_ && !landing;
    const Rect page = page_of(r), area = area_of(r);
    // Before the preview, which always moves.
    if (listed)
        app.spots.still(rest_, rest_spots_, c, rest_key(app, c), [&] {
            app.spots.turns(c, page.grown(kPad));
            draw_tabs(app, c, {page.x, page.y, page.w, kHead});
            draw_rows(app, c, area);
        });
    draw_stage(app, c, r);
    draw_leaving(app, c);
    if (listed) return draw_light(app, c, area, r.right());
    if (adjust_ >= 0) return draw_adjust(app, c, r, float(tile_at_.w) / float(tile_at_.h));
    if (gallery_ >= 0) return draw_gallery(app, c, r);
    if (sounds_ >= 0) return draw_sounds(app, c, r);
    if (searching_) draw_search(app, c, r);
}

// Empty while something in the tabs or the rows moves.
Still::Key GameEdit::rest_key(App& app, const Canvas& c) const {
    const bool pressed = std::min(app.input.since(Act::PrevPage), app.input.since(Act::NextPage)) < 0.2f;
    if (!open_ || out_ < 1 || !rows_in_.done() || choice_since_ < 0.3f || std::fabs(mark_ - float(tab_)) > 0.01f || slides_ || syncing_ || !moving_.empty() || pressed) return {};
    auto hash = [](const std::string& s) { return int(std::hash<std::string>{}(s)); };
    Still::Key key{c.w(), c.h(), app.settings.dark, app.look.version, hash(app.settings.tint), portuguese(), app.input.using_gamepad(), app.input.touching(), hash(app.input.prompt(Act::PrevPage)),
                   tab_, row_, int(std::lround(list_scroll_ * float(list_step_))), behind_, int(app.art.arrived()), int(app.art.chosen())};
    for (const Row& row : tabs_[size_t(tab_)].rows) key.push_back(hash(row.value));
    return key;
}

void GameEdit::draw_stage(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect s = stage_of(r);
    const int wear = shown_wear();
    const bool narrow = narrow_of(r), orb = wear == kLibrary, one = orb || square(wear), asking = gallery_ >= 0 && asking_ffmpeg_;
    const bool hearing = sounds_ >= 0, choosing = (gallery_ >= 0 || adjust_ >= 0 || hearing) && !asking;
    c.fill_round(s, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));

    const Candidate* said = searching_ ? search_.focused() : nullptr;
    const fs::path said_box = said ? app.library.box_of(said->id) : fs::path();
    const fs::path art = !said_box.empty() ? said_box : gallery_ < 0 || pick_ >= int(cells_.size()) ? worn(app, wear) : offer_at(pick_) ? offer_at(pick_)->thumb : cell_file(pick_);
    const Crop crop = adjust_ >= 0 ? crop_ : art == worn(app, wear) ? worn_crop(app, wear) : Crop{};

    const int buttons = !choosing ? 0 : hearing ? 1 : adjust_ >= 0 || adjusts(gallery_) ? 2 : 1;
    const int box = s.h - 12;  // The picture, in a narrow popup.
    const Rect side = narrow ? Rect{s.x + 6 + box + 8, s.y + 6, s.w - box - 20, box} : Rect{s.x + 6, s.y, s.w - 12, s.h};
    const int below = choosing ? 0 : 19;  // Its tags.
    const int bw = narrow ? box : s.w - 24, bh = narrow ? box : std::max(40, s.h - 2 * kPad - below - buttons * (kButton + kGap));
    const int cw = one ? 1 : cells_w_, ch = one ? 1 : cells_h_;
    const int unit = std::max(6, std::min((bw - (cw - 1) * 2) / cw, (bh - (ch - 1) * 2) / ch));
    const int tw = wear == kLogo ? bw : cw * unit + (cw - 1) * 2, th = wear == kLogo ? std::min(bh, bw * 5 / 8) : ch * unit + (ch - 1) * 2;
    const int top = narrow ? s.y + 6 + (box - th) / 2 : s.y + kPad + std::max(0, bh - th) / 2, left = narrow ? s.x + 6 + (box - tw) / 2 : s.cx() - tw / 2;
    const Rect tile{left, top + int(std::lround(std::sin(float(app.time) * 1.8f))), tw, th};
    const int radius = orb ? tile.w / 2 : one ? app.look.dock_icon(tile.w) : std::min(app.look.tile(), unit / 3);
    if (wear == kLogo) put_logo(app, c, art, tile);
    else {
        preview_.draw(app, c, game_, name_, tile, radius, 1, art, crop);
        if (wear == kTile && game_ >= 0) preview_.draw_detail(app, c, tile, radius, detail_, game_, name_);
        const auto still = art.empty() ? nullptr : app.art.image(art);
        if (!still || !still->see_through()) draw_focus(app, c, tile, radius, 1);
    }
    tile_at_ = tile, tile_round_ = radius;

    if (buttons) {
        const int high = narrow ? (side.h - kGap) / 2 : kButton, from = narrow ? side.y : s.bottom() - 6 - buttons * high - (buttons - 1) * kGap;
        const Rect first{side.x, from, side.w, high}, second = first.moved(0, high + kGap);
        if (hearing) {
            const Pick& p = picks_[size_t(sound_at_)];
            return big_button(app, c, first, nullptr, p.import ? tr("importar", "import") : p.id ? tr("baixar", "download") : tr("usar", "use"), true, Act::Ok);
        }
        const Offer* offer = adjust_ < 0 ? offer_at(pick_) : nullptr;
        const bool coming = offer && app.library.downloading(app.library.games()[size_t(game_)], offer->id);
        big_button(app, c, first, nullptr, adjust_ >= 0 ? tr("guardar", "keep") : coming ? tr("baixando...", "downloading...") : offer ? tr("baixar", "download") : tr("usar", "use"), true, Act::Ok);
        if (adjust_ >= 0) big_button(app, c, second, mask::undo, tr("resetar", "reset"), false, Act::View);
        else if (buttons > 1 && !offer) big_button(app, c, second, mask::resize, tr("ajustar", "adjust"), false, Act::View);
        return;
    }
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    const std::string system = g && g->system ? g->system->tag : "", size = orb ? "" : std::to_string(cells_w_) + "x" + std::to_string(cells_h_);
    const int gw = system.empty() ? 0 : tag_width(system) + 4, bang = broken_ ? 13 : 0;
    const int sw = size.empty() || gw + tag_width(size) + bang > side.w ? 0 : tag_width(size) + 4, all = gw + sw + bang - 4;
    const int y = narrow ? side.cy() - 4 : top + th + 10;
    int x = side.cx() - all / 2;
    if (gw) draw_tag(c, x, y, system, rgb(g->system->color)), x += gw;
    if (sw) c.fill_round({x, y, sw - 4, 9}, t.panel_light, 4), c.text_center(x + (sw - 4) / 2, y + 2, size, t.dim), x += sw;
    if (!broken_) return;
    static const char* const kBang[] = {"#", "#", "#", ".", "#"};
    c.fill_round({x, y, 9, 9}, notice_color(NoticeKind::Alert), 4);
    c.mask(kBang, 5, x + 4, y + 2, brand::ink);
}

void GameEdit::draw_tabs(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int count = int(tabs_.size()), left = key_width(app, Act::PrevPage) + 4, right = key_width(app, Act::NextPage) + 4;
    const int w = (r.w - left - right - (count - 1) * 3) / count, x0 = r.x + left;
    draw_key(app, c, Act::PrevPage, r.x, r.cy() - 6);
    draw_key(app, c, Act::NextPage, r.right() - right + 4, r.cy() - 6);
    for (int i = 0; i < count; ++i) {
        const Rect at{x0 + i * (w + 3), r.y, w, r.h};
        const bool on = i == tab_, under = !on && app.spots.add(c, at.grown(1), nullptr, [this, i](App& app) { turn(app, i); });
        c.fill_round(at, on ? t.panel_light : mix(t.panel, t.back, 0.25f), 5);
        c.mask(tabs_[size_t(i)].icon, 7, at.cx() - 4, at.cy() - 4, on || under ? t.text : t.dim);
    }
    c.fill_round({x0 + int(std::lround(mark_ * float(w + 3))) + 6, r.bottom() - 4, w - 12, 2}, app.look.accent, 1);
}

void GameEdit::draw_rows(App& app, Canvas& c, const Rect& r) {
    const std::vector<Row>& rows = tabs_[size_t(tab_)].rows;
    // As tall as the lines of this part allow.
    const int lines = places(r.w, 1).back().y / (1 + kGap) + 1, fits = std::max(3, std::min(lines, (r.h + kGap) / (kRowHigh + kGap))), high = std::min(36, (r.h + kGap) / fits - kGap);
    int w = r.w;
    places_ = places(w, high);
    const int all = places_.back().bottom();
    const bool scrolls = all > r.h;
    if (scrolls) w -= kMoreRoom, places_ = places(w, high);
    places_tab_ = tab_, list_high_ = r.h, list_step_ = high + kGap, list_most_ = float(std::max(0, all - r.h)) / float(list_step_);
    const int moved = scrolls ? int(std::lround(list_scroll_ * float(list_step_))) : 0;
    const Rect area{r.x - 3, r.y - 3, w + 6, r.h + 6}, was = c.clip();
    if (scrolls) list_roll_.area(app, c, area, float(list_step_), list_most_, list_scroll_), melt_.keep(c, area), c.set_clip(intersect(was, area));
    for (int i = 0; i < int(rows.size()); ++i) {
        const Rect at = places_[size_t(i)].moved(r.x, r.y - moved);
        if (at.bottom() < area.y || at.y > area.bottom()) continue;
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            app.spots.pick(on, at, row_, i);
            draw_row(app, on, rows[size_t(i)], at, i == row_);
        });
    }
    if (!scrolls) return;
    c.set_clip(was);
    melt_.draw(c, moved, std::max(0, all - r.h - moved));
}

// What always moves: the focus and the arrows of the list.
void GameEdit::draw_light(App& app, Canvas& c, const Rect& r, int edge) {
    const int all = places_.back().bottom(), w = places_.back().right(), moved = list_most_ > 0 ? int(std::lround(list_scroll_ * float(list_step_))) : 0, below = std::max(0, all - r.h - moved);
    const Rect to = places_[size_t(row_)].moved(r.x, r.y - moved), area{r.x - 3, r.y - 3, w + 6, r.h + 6}, was = c.clip();
    Rect now = to;
    if (focus_tab_ == tab_) now = Rect{int(std::lround(focus_[0])), int(std::lround(focus_[1])), int(std::lround(focus_[2])), int(std::lround(focus_[3]))}.moved(r.x, r.y - moved);
    if (list_most_ > 0) melt_.keep(c, area), c.set_clip(intersect(was, area));
    const float seen = rows_in_.seen(row_in(row_));
    if (now.w == to.w && now.h == to.h) draw_focus(app, c, now, 5, seen);
    else draw_focus_gliding(app, c, light_, now, to, 5, seen);
    if (list_most_ <= 0) return;
    c.set_clip(was);
    melt_.draw(c, moved, below);
    draw_more_beside(app, c, r.x + w, edge, area, moved, below);
}

void GameEdit::draw_row(App& app, Canvas& c, const Row& row, const Rect& at, bool on) {
    static const char* const kClock[] = {".###.", "#.#.#", "#.###", "#...#", ".###."};
    const Theme& t = app.theme();
    const bool off = row.off || (row.earns > Row::Earns::On && !app.settings.earns(path_.string(), &Settings::GameOwn::achievements));
    const bool choice = !row.soon && (row.runner || row.detail), tight = at.w < 230;
    const int mid = at.cy();
    c.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
    int from = at.x + 38, right = at.right() - (row.half() ? 4 : 9);
    if (row.picture()) {
        const int side = at.h - 8, edge = (at.h - side) / 2;
        const Rect box{at.x + edge, at.y + edge, side, side};
        if (row.gallery == kLogo) put_logo(app, c, worn(app, kLogo), box);
        else put(app, c, shown(app, row.gallery), box, row.gallery == kLibrary ? box.w / 2 : square(row.gallery) ? app.look.dock_icon(box.w) : 4, worn_crop(app, row.gallery));
        from = box.right() + 6;
    } else if (tight && !row.half()) from = at.x + 9;
    else if (row.icon) draw_mask(c, row.icon, at.x + 19, mid, 2, on ? t.text : t.dim);

    const float since = on ? choice_since_ : 1e9f;
    bool valued = !row.value.empty();
    if (row.soon) c.mask(kClock, 5, right - 5, mid - 2, mix(t.dim, app.look.accent, 0.5f)), right -= 13;
    else if (choice) {
        // Without room for the value between its buttons, it goes below the name.
        const int w = tight ? 64 : std::min(150, at.w * 3 / 5);
        draw_choice(app, c, at.right() - 4, mid, w, tight ? "" : row.value, on, since, choice_way_, row.runner && runners_ < 2, on ? held_ : -1, at.h - 8);
        right = at.right() - 4 - w - 6, valued = tight;
    } else if (row.cloud) {
        draw_switch(app, c, right, mid, app.account.in() && app.settings.cloud_saves && app.settings.cloud_save(path_.string()), since, row.off, 14), right -= 34;
    } else if (row.earns != Row::Earns::None && row.earns != Row::Earns::Sets) {
        draw_switch(app, c, right, mid, !row.off && app.settings.earns(path_.string(), own_of(row.earns)), since, off, 14), right -= 34;
    } else if (row.tag && valued) {
        const std::string tag = ellipsis(row.value, (right - from) / 2);
        draw_tag(c, right - tag_width(tag), mid - 4, tag, row.tag), right -= tag_width(tag) + 8, valued = false;
    } else if (row.sync && !row.off) {
        constexpr int kNow = 46;
        if (syncing_) draw_loading(app, c, right - kNow / 2, mid, 6);
        else draw_button(app, c, {right - kNow, mid - 9, kNow, 18}, tr("agora", "now"), on);
        right -= kNow + 8;
    } else if (row.opens()) c.text(right - 5, mid - 2, ">", t.dim), right -= 12;

    const std::string name = row.picture() ? wear_name(row.gallery) : tr(row.pt.c_str(), row.en.c_str());
    const int room = right - from;
    const Font font = Canvas::text_width(name) <= room || Canvas::text_width(name, Font::Thin) > room ? Font::Small : Font::Thin;
    const std::initializer_list<int> overs = {Canvas::text_width(name, font) - room, valued ? Canvas::text_width(row.value, Font::Thin) - room : 0};
    if (on) slides_ = std::max(overs.begin()[0], overs.begin()[1]) > 0;
    draw_fitted(app, c, from, valued ? mid - 8 : mid - 2, room, name, row.soon || off ? t.dim : t.text, on ? fitted_turn(held_, overs, 0) : -1, font);
    if (valued) draw_fitted(app, c, from, mid + 3, room, row.value, t.dim, on ? fitted_turn(held_, overs, 1) : -1, Font::Thin);
}

// Takes the place of the tabs in the pages of a row.
void GameEdit::draw_header(App& app, Canvas& c, const Rect& r, const char* title, const char* about, bool import) {
    const Theme& t = app.theme();
    big_button(app, c, {r.x, r.y, r.h, r.h}, nullptr, "<", false, Act::Back);
    int right = r.right();
    if (import) {
        const std::string word = r.w < 260 ? "" : tr("importar", "import");
        const int w = word.empty() ? r.h : Canvas::text_width(word) + 36;
        big_button(app, c, {right - w, r.y, w, r.h}, mask::import, word, false, Act::Edit), right -= w + 8;
    }
    const int x = r.x + r.h + 10, room = right - x;
    c.text(x, r.cy() - 8, ellipsis(title, room), t.text);
    const bool looking = (gallery_ >= 0 || sounds_ >= 0) && game_ >= 0 && app.library.listing(app.library.games()[size_t(game_)]);
    if (looking) draw_loading(app, c, x + 4, r.cy() + 5, 4);
    const int from = looking ? 12 : 0;
    c.text(x + from, r.cy() + 3, ellipsis(looking ? tr("procurando no iidb...", "looking in iidb...") : about, room - from, Font::Thin), t.dim, Font::Thin);
}

void GameEdit::grip(App& app) {
    const std::vector<Finger>& on = app.input.fingers;
    const Rect& all = seen_.all;
    const size_t n = std::min<size_t>(2, on.size());
    if (!n || all.w < 1 || all.h < 1) return void(grip_ = {});
    const float scale = float(app.window_h) / float(app.canvas.h()), last = float(n - 1);
    const float x = (on[0].x + on[n - 1].x) / 2 / scale, y = (on[0].y + on[n - 1].y) / 2 / scale;
    const float apart = std::max(8.f, std::hypot(on[0].x - on[n - 1].x, on[0].y - on[n - 1].y) / scale * last);
    if (n != grip_.fingers) {
        const bool holds = grip_.fingers ? grip_.holds : x >= float(all.x) && y >= float(all.y) && x < float(all.right()) && y < float(all.bottom());
        grip_ = {n, holds, x, y, apart, crop_};
    }
    if (!grip_.holds) return;
    // The frame follows the fingers, so it grows when they move apart.
    const Crop& was = grip_.crop;
    crop_.zoom = std::clamp(n > 1 ? was.zoom * grip_.apart / apart : was.zoom, 1.f, kMostCrop);
    auto moved = [](float base, float before, float now, float from, float by) {
        const float half = (1 - base / before) / 2, middle = 0.5f + half * from + by, room = (1 - base / now) / 2;
        return room > 0.0005f ? std::clamp((middle - 0.5f) / room, -1.f, 1.f) : 0.f;
    };
    crop_.x = moved(base_w_, was.zoom, crop_.zoom, was.x, (x - grip_.x) / float(all.w));
    crop_.y = moved(base_h_, was.zoom, crop_.zoom, was.y, (y - grip_.y) / float(all.h));
}

void GameEdit::draw_adjust(App& app, Canvas& c, const Rect& r, float want) {
    const Rect page = page_of(r), under = area_of(r), bar{under.x, under.bottom() - kHead, under.w, kHead}, area{under.x, under.y, under.w, under.h - kHead - 6};
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    // The automatic one can be framed too.
    const fs::path art = shown(app, adjust_);
    draw_header(app, c, {page.x, page.y, page.w, kHead}, tr("ajustar imagem", "adjust picture"),
                app.input.touching() ? tr("arraste, ou use dois dedos", "drag, or use two fingers") : tr("mova e aproxime a imagem", "move and zoom the picture"));
    const auto fine = art.empty() ? nullptr : app.art.image(art);
    const Image* whole = fine ? fine.get() : g && !g->cover.empty() ? &g->cover : nullptr;
    if (!whole || whole->empty()) return c.text_center(area.cx(), area.cy() - 2, tr("nada para ajustar", "nothing to adjust"), app.theme().dim);
    const float k = std::min(float(area.w) / float(whole->w), float(area.h) / float(whole->h));
    const int pw = std::max(4, int(float(whole->w) * k)), ph = std::max(4, int(float(whole->h) * k));
    const Rect all{area.cx() - pw / 2, area.cy() - ph / 2, pw, ph};
    auto [it, made] = small_.try_emplace({"all:" + art.string(), pw, ph});
    if (made) it->second = cover_fit(*whole, pw, ph);
    const Image& small = it->second;
    float u0, v0, u1, v1;
    const float have = float(whole->w) / float(whole->h);
    base_w_ = std::min(1.f, want / have), base_h_ = std::min(1.f, have / want);
    crop_part(crop_, want, have, u0, v0, u1, v1);
    const Rect part{all.x + int(std::lround(u0 * float(pw))), all.y + int(std::lround(v0 * float(ph))), std::max(2, int(std::lround((u1 - u0) * float(pw)))),
                    std::max(2, int(std::lround((v1 - v0) * float(ph))))};
    Image& cut = seen_.cut;
    cut = Image(part.w, part.h);
    for (int y = 0; y < part.h; ++y)
        for (int x = 0; x < part.w; ++x) cut.at(x, y) = small.at(std::min(pw - 1, part.x - all.x + x), std::min(ph - 1, part.y - all.y + y));
    // Round the crop to whole pixels, or the image would shift below the frame.
    const float w = float(part.w) / float(pw), h = float(part.h) / float(ph);
    const Crop framed{std::clamp(1 / std::max(w, h), 1.f, kMostCrop),
                      w < 0.999f ? 2 * float(part.x - all.x) / float(pw) / (1 - w) - 1 : 0, h < 0.999f ? 2 * float(part.y - all.y) / float(ph) / (1 - h) - 1 : 0};
    const int round = adjust_ == kLibrary ? std::min(part.w, part.h) / 2
                      : adjust_ == kDock  ? app.look.dock_icon(std::min(part.w, part.h))
                                          : std::min(app.look.tile(), std::min(part.w, part.h) / 4);
    // The layer may be translucent during the opening animation, so draw a layer of the panel color
    // instead of using alpha.
    auto [veil, fresh] = small_.try_emplace({"veil", pw, ph + int(app.theme().panel % 997)});
    if (fresh) {
        Canvas one;
        one.resize(pw, ph), one.clear(0), one.fill_round({0, 0, pw, ph}, (app.theme().panel & 0xffffffu) | 0xb4000000u, 3);
        veil->second = one.image();
    }
    seen_.all = all, seen_.part = part, seen_.round = round, seen_.fine = fine, seen_.framed = framed, seen_small_ = &small, seen_veil_ = &veil->second;
    adjust_in_.piece(c, area, kTitleIn, [&](Canvas& on) {
        if (fine) on.fine(fine, small, all, 3, 1, 0, 0), on.blend(veil->second, all.x, all.y), on.fine(fine, cut, part, round, 1, 0, 0, 1, framed);
        else on.picture(small, all, 3, 1, 0, 0), on.blend(veil->second, all.x, all.y), on.picture(cut, part, round, 1, 0, 0);
        draw_focus(app, on, part, round, 1);
    });
    app.spots.drag(c, all, [this, w, h](App& app, float x, float y) {
        if (app.input.mouse.touch) return;  // See grip().
        if (w < 0.999f) crop_.x = std::clamp((x - w / 2) / (1 - w) * 2 - 1, -1.f, 1.f);
        if (h < 0.999f) crop_.y = std::clamp((y - h / 2) / (1 - h) * 2 - 1, -1.f, 1.f);
    });
    app.spots.wheel(c, c.bounds(), Act::NextPage, Act::PrevPage);
    draw_zoom(app, c, bar);
}

void GameEdit::draw_zoom(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int side = r.w < 260 ? r.h : 38;
    const Rect less{r.x, r.y, side, r.h}, more{r.right() - side, r.y, side, r.h}, box{less.right() + 6, r.y, r.w - 2 * side - 12, r.h};
    big_button(app, c, less, nullptr, "", false, Act::PrevPage), big_button(app, c, more, nullptr, "", false, Act::NextPage);
    c.fill({less.cx() - 5, less.cy() - 1, 10, 2}, t.text);
    c.fill({more.cx() - 5, more.cy() - 1, 10, 2}, t.text), c.fill({more.cx() - 1, more.cy() - 5, 2, 10}, t.text);
    c.fill_round(box, mix(t.panel, t.back, 0.2f), 5);
    // Each doubling takes the same distance.
    constexpr int kEnd = 14;
    const Rect line{box.x + kEnd, box.cy() - 4, box.w - 2 * kEnd, 8};
    const int filled = int(std::lround(std::log(crop_.zoom) / std::log(kMostCrop) * float(line.w)));
    c.fill_round(line, t.panel_light, 4);
    if (filled > 8) c.fill_round({line.x, line.y, filled, line.h}, app.look.accent, 4);
    c.circle(line.x + filled, line.cy(), 7, t.text);
    app.spots.drag(c, box, [this, wide = float(box.w)](App&, float x, float) {
        crop_.zoom = std::pow(kMostCrop, std::clamp((x * wide - float(kEnd)) / (wide - 2 * float(kEnd)), 0.f, 1.f));
    });
}

void GameEdit::draw_leaving(App& app, Canvas& c) {
    const Shot& s = shot_;
    const float time = s.kept ? s.time - kFly0 : s.time;
    if (s.time < 0 || time >= kFade) return;
    const float k = ease_out(std::max(0.f, time) / kFade), alpha = 1 - k, size = 1 - 0.04f * k;
    auto smaller = [&](const Rect& r) {
        const float cx = float(s.all.x) + float(s.all.w) / 2, cy = float(s.all.y) + float(s.all.h) / 2;
        const int x = int(std::lround(cx + (float(r.x) - cx) * size)), y = int(std::lround(cy + (float(r.y) - cy) * size));
        return Rect{x, y, std::max(2, int(std::lround(float(r.w) * size))), std::max(2, int(std::lround(float(r.h) * size)))};
    };
    const Rect all = smaller(s.all), part = smaller(s.part);
    if (s.fine) c.fine(s.fine, s.small, all, 3, 1, 0, 0, alpha);
    else c.picture(s.small, all, 3, 1, 0, 0, alpha);
    c.blend(s.veil, all, alpha);
    if (s.kept) return;
    if (s.fine) c.fine(s.fine, s.cut, part, s.round, 1, 0, 0, alpha, s.framed);
    else c.picture(s.cut, part, s.round, 1, 0, 0, alpha);
    (void)app;
}

void GameEdit::draw_shot(App& app, Canvas& c) {
    const Shot& s = shot_;
    const float flying = s.time - kFly0;
    if (s.time < 0 || !s.kept || flying >= kFly) return;
    const float f = std::clamp(flying / kFly, 0.f, 1.f), k = 1 - std::pow(1 - f, 5.f);
    const Rect r = lerp_rect(s.part, tile_at_, k);
    const int radius = int(std::lround(float(s.round) + float(tile_round_ - s.round) * k));
    // Turn into the preview while landing, ending with the exact same image. A cross-fade would
    // look washed out.
    const float near = std::clamp((k - 0.5f) / 0.5f, 0.f, 1.f);
    float zoom = 1, dx = 0, dy = 0;
    tile_float(app, r, 1, zoom, dx, dy);
    zoom = 1 + (zoom - 1) * near, dx *= near, dy *= near;
    if (k < 0.5f) c.fill_round(r.grown(1), brand::cream | 0xff000000u, radius + 1);
    if (s.fine) c.fine(s.fine, s.cut, r, radius, zoom, dx, dy, 1, s.framed);
    else c.picture(s.cut, r, radius, zoom, dx, dy);
    if (near > 0) draw_focus(app, c, r, radius, near);
    if (s.time < 0.08f) c.fill_round(r, brand::cream | 0xff000000u, radius);
    else if (const float a = step(s.time - 0.08f, 0.04f, {0.75f, 0.5f, 0.3f, 0.12f}); a > 0) c.blend(s.flash, r, a);
    if (s.time < kFlash) {
        const int d = 1 + 2 * int(s.time / 0.04f);
        ring(c, s.part.grown(d), s.round + d, mix(app.theme().panel, brand::cream, step(s.time, 0.04f, {1, 0.8f, 0.55f, 0.3f, 0.12f})));
    }
}

void GameEdit::draw_search(App& app, Canvas& c, const Rect& r) {
    const Rect page = page_of(r);
    draw_header(app, c, {page.x, page.y, page.w, kHead}, tr("qual jogo é este?", "which game is this?"), tr("jogo no iidb", "game in iidb"));
    search_.draw(app, c, area_of(r), kPad);
}

void GameEdit::draw_sounds(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Game& g = app.library.games()[size_t(game_)];
    const Rect area = area_of(r), page = page_of(r);
    draw_header(app, c, {page.x, page.y, page.w, kHead}, sounds_ == int(SoundPlace::Hover) ? tr("som em foco", "hover sound") : tr("som ao abrir", "opening sound"), app.input.touching() ? tr("toque e ouça, toque de novo e use", "touch to hear, again to use") : tr("escolha um som", "choose a sound"));
    const int n = int(picks_.size()), pitch = std::clamp((area.h + 3) / std::max(3, (area.h + 3) / (kButton + 3)), 16, 46);
    sounds_shown_ = std::max(1, (area.h + 3) / pitch);
    const bool scrolls = n > sounds_shown_;
    const int moved = scrolls ? int(std::lround(sound_scroll_ * float(pitch))) : 0, w = area.w - (scrolls ? kMoreRoom : 0);
    const Rect seen{area.x - 3, area.y - 3, w + 6, sounds_shown_ * pitch + 3}, was = c.clip();
    if (scrolls) sound_roll_.area(app, c, seen, float(pitch), float(n - sounds_shown_), sound_scroll_), melt_.keep(c, seen);
    c.set_clip(intersect(was, seen));
    const fs::path now = sound_now(app, g, SoundPlace(sounds_));
    for (int i = 0; i < n; ++i) {
        const Pick& p = picks_[size_t(i)];
        const Rect at{area.x, area.y + i * pitch - moved, w, pitch - 3};
        if (at.bottom() < seen.y || at.y > seen.bottom()) continue;
        sounds_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            const bool on_it = i == sound_at_;
            // A finger hears a sound first, and the next touch on it is Ok. One to download is heard when it arrives.
            app.spots.add(on, at, [this, i](App& app) {
                if (sound_at_ != i) sound_at_ = i, app.mixer.sfx("nav");
            }, [this, i, at_once = p.import || p.id](App& app) {
                const bool heard = std::exchange(touched_sound_, i) == i;
                if (!app.input.mouse.touch || heard || at_once) return Spots::press(app, Act::Ok);
                if (heard_ == i) play_sound(app, picks_[size_t(i)].file);
            });
            if (!p.import && !p.id && p.file == now) on.fill_round(at.grown(2), app.look.accent, 7);
            on.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
            const Rect box{at.x + 5, at.y + (at.h - 12) / 2, 13, 12};
            on.fill_round(box, t.panel_light, 3);
            if (p.icon) on.mask(p.icon, 7, box.x + 2, box.y + 3, p.id ? app.look.accent : on_it ? t.text : t.dim);
            int right = at.right() - 8;
            const int text_y = at.y + (at.h - 5) / 2;
            if (p.id && app.library.downloading(g, p.id)) draw_loading(app, on, right - 4, at.cy(), 4), right -= 14;
            else if (p.seconds > 0) {
                const std::string length = std::to_string(p.seconds) + "s";
                on.text(right - Canvas::text_width(length), text_y, length, t.dim), right -= Canvas::text_width(length) + 8;
            }
            const int from = box.right() + 7;
            draw_fitted(app, on, from, text_y, right - from, p.name, t.text, on_it ? held_ : -1);
        });
    }
    if (n) draw_focus(app, c, {area.x, area.y + int(std::lround(sound_lit_ * float(pitch))) - moved, w, pitch - 3}, 5, sounds_in_.seen(row_in(sound_at_)));
    c.set_clip(was);
    if (!scrolls) return;
    const int below = std::max(0, (n - sounds_shown_) * pitch - moved);
    melt_.draw(c, moved, below);
    draw_more_beside(app, c, area.x + w, r.right(), seen, moved, below);
}

void GameEdit::draw_gallery(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect area = area_of(r), page = page_of(r);
    const int n = gallery_count();
    const fs::path now = worn(app, gallery_);
    draw_header(app, c, {page.x, page.y, page.w, kHead}, wear_name(gallery_), gallery_ == kLogo ? tr("escolha um logo", "choose a logo") : tr("escolha uma imagem", "choose a picture"), imports() && !asking_ffmpeg_);
    if (asking_ffmpeg_) return draw_ffmpeg(app, c, area);
    auto cell = [&](int i, const Rect& at, float) {
        const Offer* o = offer_at(i);
        const fs::path file = o ? o->thumb : cell_file(i);
        if (o && file.empty()) c.fill_round(at, mix(t.panel_light, t.panel, 0.35f), 4);
        else if (gallery_ == kLogo) c.fill_round(at, mix(t.panel, t.back, 0.45f), 4), put_logo(app, c, file, at.grown(-5));
        else put(app, c, file, at, 4);
        // In the corner, or it would hide the picture.
        if (o) draw_download(app, c, {at.right() - 22, at.y, 22, 22}, app.library.downloading(app.library.games()[size_t(game_)], o->id));
        if (cells_[size_t(i)].moves) draw_tag(c, at.x + 2, at.bottom() - 11, "GIF", app.look.accent);
    };
    grid_.draw(app, c, area, n, pick_, MediaGrid::Large, kPad, [this](App&, int i) { pick_ = i; }, cell,
               [&](int i) { return std::string(!offer_at(i) && cell_file(i) == now ? MediaGrid::kWorn : ""); });
}

}  // namespace catui
