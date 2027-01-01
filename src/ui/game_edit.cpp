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
static constexpr int kW = 356, kH = 196, kSide = 104, kTabW = 26, kTabH = 22, kTabGap = 3;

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
    const int w = std::min(kW, cw - 20), h = std::min((w < 300 ? kH + 70 : kH) + popup_foot(app), ch - 40);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
static bool narrow_of(const Rect& r) { return r.w < 300; }
static Rect stage_of(const Rect& r) { return narrow_of(r) ? Rect{r.x + 8, r.y + 8, r.w - 16, 62} : Rect{r.x + 8, r.y + 8, kSide, r.h - 16}; }

static constexpr int kTitleTop = 4, kTitle = kTitleTop + 13;
static Rect area_of(const Rect& r) {
    const Rect stage = stage_of(r);
    const int top = (narrow_of(r) ? stage.bottom() + 8 : r.y + 10) + kTitle, x = narrow_of(r) ? r.x + 10 : stage.right() + 10;
    return {x, top, r.right() - 10 - x, r.bottom() - (narrow_of(r) ? 8 : 10) - top};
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
    std::vector<Row> look;
    look.push_back({"este ícone", "this icon", "", false, set_tile_ ? kTile : kLibrary});
    look.push_back({"carregamento", "loading", "", false, kLogo});
    look.push_back({"no dock", "on the dock", "", false, kDock});
    look.push_back({"no discord", "on discord", "", false, kDiscord});
    for (const SoundPlace place : {SoundPlace::Hover, SoundPlace::Opening}) {
        Row sound = place == SoundPlace::Hover ? Row{"som em foco", "hover sound", "", false} : Row{"som ao abrir", "opening sound", "", false};
        sound.sound = int(place), look.push_back(sound);
    }
    look.push_back({"nas conquistas", "in achievements", ""});
    tabs_ = {
        {"ajustes", "settings", mask::sliders,
         {{several ? "programa" : "core", several ? "program" : "core", core.empty() ? none : core, !g || (g->pc() && !several), -1, 0, g && (!g->pc() || several)},
          {"tela", "screen", tr("como no catui", "as in catui")}}},
        {"saves", "saves", mask::save,
         {{"salvar sozinho", "auto save", "5 min"}, {"saves guardados", "saves kept", "10"}}},
        {"conquistas", "achievements", mask::trophy,
         {{"conjunto", "subset", tr("principal", "main")}, {"desligar conquistas", "disable achievements", tr("não", "no")}}},
        {"aparência", "look", mask::picture, std::move(look)},
        {"sobre", "about", mask::info, about(g, path, core)},
    };
    tabs_[0].rows.insert(tabs_[0].rows.end() - 1, Row{"jogo no iidb", "game in iidb", "", !g, -1, 0, false, false, -1, true, app.settings.iidb_key.empty()});
    if (g && g->system && !g->pc()) {
        Row cloud{"save na nuvem", "cloud save", "", false};
        cloud.cloud = true, cloud.off = !app.account.in() || !app.settings.cloud_saves || std::string(g->system->id) == "ps2";
        tabs_[0].rows.insert(tabs_[0].rows.end() - 1, cloud);
    }
    if (set_detail_)
        tabs_[0].rows.insert(tabs_[0].rows.begin() + 1, Row{"detalhe", "detail", detail_name(detail_), false, -1, 0, false, true});
    tab_ = row_ = 0, mark_ = focus_ = list_scroll_ = 0, rows_in_ = {}, gallery_ = adjust_ = choosing_sound_ = sounds_ = -1, waiting_id_ = 0;
    waiting_file_ = false, small_.clear(), open_ = true;
    searching_ = false, said_ = -1;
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
    if (g && g->system) rows.push_back({"sistema", "system", g->system->tag, false, -1, rgb(g->system->color)});
    else rows.push_back({"sistema", "system", tr("desconhecido", "unknown"), false});
    const std::string region = region_of(path.filename().string()), size = size_of(path);
    rows.push_back({"região", "region", region.empty() ? "?" : region, false});
    if (g && g->pc()) rows.push_back({"roda com", "runs with", g->proton.empty() ? g->system->id : "proton", false});
    else rows.push_back({"core", "core", core.empty() ? tr("nenhum", "none") : core, false});
    rows.push_back({"tamanho", "size", size.empty() ? "?" : size, false});
    rows.push_back({"arquivo", "file", path.filename().string(), false});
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
    pick_ = it == cells_.end() ? 0 : int(it - cells_.begin()), gallery_in_ = {}, waiting_file_ = false, choosing_sound_ = -1, waiting_id_ = 0, asking_ffmpeg_ = false;
    grid_.start(pick_);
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
    heard_ = sound_at_, sound_lit_ = float(sound_at_), sound_scroll_ = float(std::max(0, sound_at_ - 2)), sounds_in_ = {};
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
        const bool importing = pick_ >= int(cells_.size());
        fill_gallery(app);
        const auto it = std::find_if(cells_.begin(), cells_.end(), [&](const Offer& o) { return was.id ? o.id == was.id : o.file == was.file; });
        pick_ = importing ? gallery_count() - 1 : it == cells_.end() ? std::min(pick_, gallery_count() - 1) : int(it - cells_.begin());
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
    tab_ = tab, row_ = std::min(row_, int(tabs_[size_t(tab)].rows.size()) - 1), rows_in_ = {};
    app.mixer.sfx("page");
}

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
        else if (a == Act::Back || a == Act::Menu || a == Act::Edit) asking_ffmpeg_ = false, gallery_in_ = {}, app.mixer.sfx("back");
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
                if (imports() && pick_ == n - 1) return waiting_file_ = true, choose_image_file(), app.mixer.sfx("open");
                // This GIF needs ffmpeg, so offer to install it first.
                if (pick_ < int(cells_.size()) && cells_[size_t(pick_)].moves &&
                    (offer_at(pick_) ? !app.animations.has_tool() : app.animations.state(cell_file(pick_)) == Animations::NoTool))
                    return asking_ffmpeg_ = true, app.mixer.sfx("open");
                return choose_cell(app);
            case Act::View:
                if ((imports() && pick_ == n - 1) || offer_at(pick_) || !adjusts(gallery_)) return;
                if (cell_file(pick_) != worn(app, gallery_)) wear(app, cell_file(pick_));
                return start_adjust(app, std::exchange(gallery_, -1));
            case Act::Back:
            case Act::Menu:
            case Act::Edit: gallery_ = -1, rows_in_ = {}, waiting_id_ = 0, app.mixer.sfx("back"); return;
            default: return;
        }
    }
    const int rows = int(tabs_[size_t(tab_)].rows.size());
    switch (a) {
        case Act::Left:
        case Act::Right:
            if (tabs_[size_t(tab_)].rows[size_t(row_)].runner) return next_runner(app, a == Act::Right ? 1 : -1);
            if (tabs_[size_t(tab_)].rows[size_t(row_)].detail) return next_detail(app, a == Act::Right ? 1 : -1);
            if (tabs_[size_t(tab_)].rows[size_t(row_)].cloud) return turn_cloud(app);
            return;
        case Act::PrevPage:
        case Act::NextPage: {
            const int to = std::clamp(tab_ + (a == Act::NextPage ? 1 : -1), 0, int(tabs_.size()) - 1);
            if (to != tab_) turn(app, to);
            return;
        }
        case Act::Up:
        case Act::Down:
            row_ = (row_ + (a == Act::Down ? 1 : rows - 1)) % rows;
            return app.mixer.sfx("nav");
        case Act::Ok: {
            const Row& row = tabs_[size_t(tab_)].rows[size_t(row_)];
            if (row.gallery >= 0) return open_gallery(app, row.gallery);
            if (row.soon) return app.mixer.sfx("back"), app.alert(tr("em breve", "coming soon"));
            if (row.cloud) return turn_cloud(app);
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
    rows_in_.update(app.look, dt), gallery_in_.update(app.look, dt), adjust_in_.update(app.look, dt);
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
    mark_ = follow(mark_, float(tab_), dt, 18), focus_ = follow(focus_, float(row_), dt, 22);
    const int rows = tabs_.empty() ? 0 : int(tabs_[size_t(tab_)].rows.size());
    const int last = std::max(0, rows - shown_rows_), lo = std::clamp(row_ + 2 - shown_rows_, 0, last), hi = std::clamp(row_ - 1, lo, last);
    list_scroll_ = follow(list_scroll_, list_roll_.to(row_ + 100 * tab_, float(std::clamp(int(std::lround(list_scroll_)), lo, hi))), dt, 18);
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
    const bool importing = gallery_ >= 0 && imports() && pick_ == gallery_count() - 1;
    std::vector<Hint> hints;
    if (adjust_ >= 0) hints = {{Act::Ok, tr("guardar", "keep")}, {Act::View, tr("tudo", "reset")}, {Act::Back, tr("voltar", "back")}};
    else if (asking_ffmpeg_ && (app.store.bringing() == kFfmpeg || app.store.queued(kFfmpeg) || app.store.wanted == kFfmpeg)) hints = {{Act::Back, tr("voltar", "back")}};
    else if (asking_ffmpeg_) hints = {{Act::Ok, tr("baixar", "download")}, {Act::Back, tr("voltar", "back")}};
    else if (searching_) hints = search_.hints(app);
    else if (sounds_ >= 0) {
        const Pick& p = picks_[size_t(sound_at_)];
        hints = {{Act::Ok, p.import ? tr("importar", "import") : p.id ? tr("baixar", "download") : tr("usar", "use")}, {Act::Back, tr("voltar", "back")}};
    } else if (gallery_ >= 0) {
        const bool offer = offer_at(pick_);
        hints = {{Act::Ok, importing ? tr("importar", "import") : offer ? tr("baixar", "download") : tr("usar", "use")}};
        if (!importing && !offer && adjusts(gallery_)) hints.push_back({Act::View, tr("ajustar", "adjust")});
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
    const Theme& t = app.theme();
    const Color danger = notice_color(NoticeKind::Alert);
    const int shown = adjust_ >= 0 ? adjust_ : gallery_;
    const bool narrow = narrow_of(r), orb = shown == kLibrary || (shown < 0 && !set_tile_), icon = square(shown);
    const Rect stage = stage_of(r);
    c.fill_round(stage, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));
    const int box = narrow ? stage.h - 12 : std::min(stage.w - 20, stage.h - 40);
    const int cw = orb || icon ? 1 : cells_w_, ch = orb || icon ? 1 : cells_h_;
    const int unit = std::max(6, (box - (std::max(cw, ch) - 1) * 2) / std::max(cw, ch));
    const int tw = cw * unit + (cw - 1) * 2, th = ch * unit + (ch - 1) * 2;
    const int lift = int(std::lround(std::sin(float(app.time) * 1.8f)));
    const int wide_top = stage.y + (stage.h - (box + 32)) / 2;
    const Rect tile = narrow ? Rect{stage.x + 6 + (box - tw) / 2, stage.y + 6 + (box - th) / 2 + lift, tw, th}
                             : Rect{stage.cx() - tw / 2, wide_top + (box - th) / 2 + lift, tw, th};
    const int radius = orb ? tile.w / 2 : icon ? app.look.dock_icon(tile.w) : std::min(app.look.tile(), unit / 3);
    const int wear = shown >= 0 ? shown : set_tile_ ? kTile : kLibrary;
    const Candidate* said = searching_ ? search_.focused() : nullptr;
    const fs::path said_box = said ? app.library.box_of(said->id) : fs::path();
    const fs::path art = !said_box.empty() ? said_box : gallery_ < 0 || pick_ >= int(cells_.size()) ? worn(app, wear) : offer_at(pick_) ? offer_at(pick_)->thumb : cell_file(pick_);
    const Crop crop = adjust_ >= 0 ? crop_ : art == worn(app, wear) ? worn_crop(app, wear) : Crop{};
    if (gallery_ == kLogo) {
        const Rect room = narrow ? Rect{stage.x + 6, stage.y + 6, box, box} : Rect{stage.x + 8, wide_top, stage.w - 16, box};
        put_logo(app, c, art, {room.x, room.y + lift, room.w, room.h});
    } else {
        preview_.draw(app, c, game_, name_, tile, radius, 1, art, crop);
        if (!orb && !icon && game_ >= 0) preview_.draw_detail(app, c, tile, radius, detail_, game_, name_);
        const auto still = art.empty() ? nullptr : app.art.image(art);
        if (!still || !still->see_through()) draw_focus(app, c, tile, radius, 1);
    }
    const int words_x = narrow ? stage.x + 6 + box + 10 : stage.x + 6, words_w = narrow ? stage.right() - 6 - words_x : stage.w - 12;
    const std::string name = ellipsis(said ? said->name : name_, words_w);
    const int name_y = narrow ? stage.y + 18 : wide_top + box + 12;
    c.text(narrow ? words_x : stage.cx() - Canvas::text_width(name) / 2, name_y, name, t.text);
    const std::string size = orb ? "" : std::to_string(cells_w_) + "x" + std::to_string(cells_h_);
    const int sw = size.empty() ? 0 : Canvas::text_width(size) + 10, chips = sw + (broken_ ? 10 + (sw ? 5 : 0) : 0);
    int cx = narrow ? words_x : stage.cx() - chips / 2;
    if (sw) c.fill_round({cx, name_y + 10, sw, 10}, t.panel_light, 4), c.text(cx + 5, name_y + 13, size, t.dim), cx += sw + 5;
    if (broken_) {
        static const char* const kBang[] = {"#", "#", "#", ".", "#"};
        c.fill_round({cx, name_y + 10, 10, 10}, danger, 5);
        c.mask(kBang, 5, cx + 4, name_y + 12, brand::ink);
    }
    tile_at_ = tile, tile_round_ = radius;
    draw_leaving(app, c);
    if (adjust_ < 0 && gallery_ < 0 && shot_.kept && shot_.time >= 0 && shot_.time < kFly0) return;
    if (adjust_ >= 0) return draw_adjust(app, c, r, float(tile.w) / float(tile.h));
    if (gallery_ >= 0 && asking_ffmpeg_) {
        const Rect area = area_of(r);
        return draw_ffmpeg(app, c, {area.x, area.y - kTitle + kTitleTop, area.w, area.bottom() - (area.y - kTitle + kTitleTop)});
    }
    if (gallery_ >= 0) return draw_gallery(app, c, r);
    if (sounds_ >= 0) return draw_sounds(app, c, r);
    if (searching_) return draw_search(app, c, r);

    const int x0 = narrow ? r.x + 10 : stage.right() + 10, x1 = r.right() - 10, keys = key_width(app, Act::PrevPage) + 3;
    const int count = int(tabs_.size()), tabs_w = count * kTabW + (count - 1) * kTabGap;
    const int row_w = keys * 2 + tabs_w, kx = x0 + (x1 - x0 - row_w) / 2;
    const int tx = kx + keys, ty = narrow ? stage.bottom() + 8 : r.y + 10;
    app.spots.turns(c, {x0 - 10, r.y, r.right() - x0 + 10, r.h});
    draw_key(app, c, Act::PrevPage, kx, ty + (kTabH - 13) / 2);
    draw_key(app, c, Act::NextPage, tx + tabs_w + 3, ty + (kTabH - 13) / 2);
    for (int i = 0; i < count; ++i) {
        const Rect tab{tx + i * (kTabW + kTabGap), ty, kTabW, kTabH};
        const bool on = i == tab_, under = !on && app.spots.add(c, tab.grown(1), nullptr, [this, i](App& app) { turn(app, i); });
        c.fill_round(tab, on ? t.panel_light : mix(t.panel, t.back, 0.25f), 5);
        c.mask(tabs_[size_t(i)].icon, 7, tab.cx() - 4, tab.y + (kTabH - 7) / 2, on || under ? t.text : t.dim);
    }
    c.fill_round({tx + int(std::lround(mark_ * float(kTabW + kTabGap))) + 5, ty + kTabH + 3, kTabW - 10, 2}, app.look.accent, 1);

    const Tab& part = tabs_[size_t(tab_)];
    const Rect list{x0, ty + kTabH + 10, x1 - x0, r.bottom() - 8 - (ty + kTabH + 10)};
    const std::string title = tr(part.pt, part.en);
    rows_in_.piece(c, {list.x, list.y - 2, list.w, 9}, kTitleIn, [&](Canvas& on) { on.text_center(list.cx(), list.y, title, t.dim); });
    const int top = list.y + 11;
    size_t most = 1;
    for (const Tab& tab : tabs_) most = std::max(most, tab.rows.size());
    constexpr int kFit = 5;
    const int pitch = std::clamp((list.bottom() - top + 3) / std::min(int(most), kFit), 14, 30);
    const int rows = int(part.rows.size());
    shown_rows_ = std::max(1, (list.bottom() - top + 3) / pitch);
    const bool scrolls = rows > shown_rows_;
    const int moved = scrolls ? int(std::lround(list_scroll_ * float(pitch))) : 0, rows_w = scrolls ? list.w - kMoreRoom : list.w;
    const Rect area{list.x - 3, top - 3, rows_w + 6, shown_rows_ * pitch + 3}, was = c.clip();
    if (scrolls) list_roll_.area(app, c, area, float(pitch), float(rows - shown_rows_), list_scroll_), melt_.keep(c, area), c.set_clip(intersect(was, area));
    static const char* const kClock[] = {".###.", "#.#.#", "#.###", "#...#", ".###."};
    for (int i = 0; i < rows; ++i) {
        const Row& row = part.rows[size_t(i)];
        const Rect at{list.x, top + i * pitch - moved, rows_w, pitch - 3};
        if (at.bottom() < area.y || at.y > area.bottom()) continue;
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& c) {
            app.spots.pick(c, at, row_, i);
            c.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
            int right = at.right() - 6, from = at.x + 9;
            if (row.soon) c.mask(kClock, 5, right - 5, at.y + (at.h - 5) / 2, mix(t.dim, app.look.accent, 0.5f)), right -= 11;
            const int s = at.h - 6, slot = s * 3 / 2;
            if (row.gallery == kLogo) put_logo(app, c, worn(app, kLogo), {at.x + 3, at.y + 3, slot, s});
            else if (row.gallery >= 0)
                put(app, c, worn(app, row.gallery), {at.x + 3 + (slot - s) / 2, at.y + 3, s, s}, row.gallery == kLibrary ? s / 2 : square(row.gallery) ? app.look.dock_icon(s) : 3, worn_crop(app, row.gallery));
            if (row.sound >= 0) c.mask(mask::speaker, 7, at.x + 3 + slot / 2 - 3, at.y + (at.h - 7) / 2, i == row_ ? t.text : t.dim);
            if (row.gallery >= 0 || row.sound >= 0) from = at.x + 3 + slot + 6;
            const int room = right - from, text_y = at.y + (at.h - 5) / 2;
            const std::string whole = tr(row.pt.c_str(), row.en.c_str());
            const int label_w = row.runner || row.detail ? room - std::min(132, room / 2) - 8 : row.value.empty() ? room : room * 3 / 5;
            const std::string label = ellipsis(whole, label_w);
            draw_fitted(app, c, from, text_y, label_w, whole, row.soon || row.off ? t.dim : t.text, i == row_ ? held_ : -1);
            if (row.runner || row.detail) {
                const int w = std::min(132, room / 2);
                draw_choice(app, c, right, at.y + at.h / 2, w, row.value, i == row_, i == row_ ? choice_since_ : 1e9f, choice_way_, row.runner && runners_ < 2,
                            i == row_ ? held_ : -1);
            } else if (row.cloud) {
                const bool is_on = app.account.in() && app.settings.cloud_saves && app.settings.cloud_save(path_.string());
                draw_switch(app, c, right, at.y + at.h / 2, is_on, i == row_ ? choice_since_ : 1e9f, row.off);
            } else if (row.tag && !row.value.empty()) {
                const std::string tag = ellipsis(row.value, std::max(16, room / 2));
                draw_tag(c, right - tag_width(tag), at.y + (at.h - 9) / 2, tag, row.tag);
            } else if (const int left = room - Canvas::text_width(label) - 8; !row.value.empty() && left >= 16) {
                const std::string v = ellipsis(row.value, left);
                c.text(right - Canvas::text_width(v), text_y, v, t.dim);
            }
        });
    }
    if (!part.rows.empty()) draw_focus(app, c, {list.x, top + int(std::lround(focus_ * float(pitch))) - moved, rows_w, pitch - 3}, 5, rows_in_.seen(row_in(row_)));
    if (!scrolls) return;
    c.set_clip(was);
    const int below = std::max(0, (rows - shown_rows_) * pitch - moved);
    melt_.draw(c, moved, below);
    draw_more_beside(app, c, list.x + rows_w, r.right(), area, moved, below);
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
    const Rect area = area_of(r);
    const Game* g = game_ < 0 ? nullptr : &app.library.games()[size_t(game_)];
    // The automatic one can be framed too.
    const fs::path chosen = adjust_ == kTile ? tile_art_ : app.art.worn(place_of(adjust_), path_), art = g ? g->wears(chosen) : worn(app, adjust_);
    const int title_x = area.x, title_y = area.y - kTitle + kTitleTop;
    adjust_in_.piece(c, {title_x - 2, title_y - 2, area.right() - title_x + 2, 9}, kTitleIn,
                     [&](Canvas& on) { on.text(title_x, title_y, app.input.touching() ? tr("arraste, ou use dois dedos", "drag, or use two fingers") : tr("enquadre a imagem", "frame the picture"), app.theme().dim); });
    const auto fine = art.empty() ? nullptr : app.art.image(art);
    const Image* whole = fine ? fine.get() : g && !g->cover.empty() ? &g->cover : nullptr;
    if (!whole || whole->empty()) return c.text_center(area.cx(), area.cy() - 2, tr("nada para ajustar", "nothing to adjust"), app.theme().dim);
    const float k = std::min(float(area.w - 8) / float(whole->w), float(area.h - 8) / float(whole->h));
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

void GameEdit::draw_asking(App& app, Canvas& c, int right, int cy) const {
    if (game_ < 0 || !app.library.listing(app.library.games()[size_t(game_)])) return;
    const std::string what = tr("procurando no iidb...", "looking in iidb...");
    const int w = Canvas::text_width(what, Font::Thin);
    draw_loading(app, c, right - w - 10, cy, 4);
    c.text(right - w, cy - 2, what, app.theme().dim, Font::Thin);
}

void GameEdit::draw_search(App& app, Canvas& c, const Rect& r) {
    const Rect area = area_of(r);
    c.text(area.x, area.y - kTitle + kTitleTop, tr("qual jogo é este?", "which game is this?"), app.theme().dim);
    search_.draw(app, c, area, r.right() - area.right());
}

void GameEdit::draw_sounds(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Game& g = app.library.games()[size_t(game_)];
    const Rect area = area_of(r);
    const int title_y = area.y - kTitle + kTitleTop;
    sounds_in_.piece(c, {area.x - 2, title_y - 2, area.w + 2, 9}, kTitleIn, [&](Canvas& on) { on.text(area.x, title_y, tr("escolha um som", "choose a sound"), t.dim); });
    draw_asking(app, c, area.right(), title_y + 2);
    const int n = int(picks_.size()), pitch = std::clamp((area.h + 3) / 5, 16, 26);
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
            app.spots.pick(on, at, sound_at_, i);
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
    const Rect area = area_of(r);
    const int n = gallery_count(), title_y = area.y - kTitle + kTitleTop;
    const fs::path now = worn(app, gallery_);
    gallery_in_.piece(c, {area.x - 2, title_y - 2, area.w + 2, 9}, kTitleIn, [&](Canvas& on) {
        on.text(area.x, title_y, gallery_ == kLogo ? tr("escolha um logo", "choose a logo") : tr("escolha uma imagem", "choose a picture"), t.dim);
    });
    draw_asking(app, c, area.right(), title_y + 2);
    auto cell = [&](int i, const Rect& at, float) {
        if (imports() && i == n - 1) return draw_add(app, c, tiles_, at, mask::picture, tr("importar", "import"), i == pick_);
        const Offer* o = offer_at(i);
        const fs::path file = o ? o->thumb : cell_file(i);
        if (o && file.empty()) c.fill_round(at, mix(t.panel_light, t.panel, 0.35f), 4);
        else if (gallery_ == kLogo) c.fill_round(at, mix(t.panel, t.back, 0.45f), 4), put_logo(app, c, file, at.grown(-5));
        else put(app, c, file, at, 4);
        if (o) draw_download(app, c, at, app.library.downloading(app.library.games()[size_t(game_)], o->id));
        if (cells_[size_t(i)].moves) draw_tag(c, at.x + 2, at.bottom() - 11, "GIF", app.look.accent);
    };
    grid_.draw(app, c, area, n, pick_, MediaGrid::Small, 10, [this](App&, int i) { pick_ = i; }, cell,
               [&](int i) { return std::string(!offer_at(i) && !(imports() && i == n - 1) && cell_file(i) == now ? MediaGrid::kWorn : ""); });
}

}  // namespace catui
