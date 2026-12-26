#include "ui/app_edit.hpp"

#include <algorithm>
#include <cmath>

#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
constexpr Turn row_in(int i) { return {0.02f + 0.03f * float(i), 0.24f, 0.95f, 3}; }
constexpr int kW = 356, kH = 196, kSide = 150, kListTop = 16;

Rect popup_of(App& app, int cw, int ch) {
    const int w = std::min(kW, cw - 20), h = std::min((w < 300 ? kH + 70 : kH) + popup_foot(app), ch - 40);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
bool narrow_of(const Rect& r) { return r.w < 300; }
Rect stage_of(const Rect& r) { return narrow_of(r) ? Rect{r.x + 8, r.y + 8, r.w - 16, 76} : Rect{r.x + 8, r.y + 8, kSide, r.h - 16}; }

}  // namespace

void AppEdit::open(App& app, const launcher::DeviceApp& one) {
    one_ = one, game_ = app.app_art.as_game(one);
    page_ = Rows, row_ = 0, focus_ = held_ = 0, waiting_ = 0, said_ = -1, rows_in_ = {}, open_ = true;
    art_ = app.library.art_changes(), found_ = app.app_art.changes(), arrived_ = app.art.arrived();
    tile_.forget(), own_small_ = {}, app.library.list_gallery(game_);
    app.mixer.sfx("open");
}

fs::path AppEdit::worn(App& app) const {
    return logos_ ? app.art.chosen_logo(game_.path).value_or(app.app_art.of(one_).logo) : app.art.worn(ArtPlace::Library, game_.path);
}

fs::path AppEdit::file_at(int i) const {
    if (i >= firsts()) return offers_[size_t(i - firsts())].file;
    return i == 1 ? Game::kCoverChosen : fs::path();
}

void AppEdit::fill(App&) {
    offers_ = offers_of(game_, logos_ ? ArtKind::Logo : ArtKind::Art);
    std::erase_if(offers_, [](const Offer& o) { return o.moves; });
    cells_.assign(size_t(count()), {});
}

void AppEdit::open_gallery(App& app, bool logos) {
    logos_ = logos, page_ = Gallery, waiting_ = 0, gallery_in_ = {};
    fill(app);
    const fs::path now = worn(app);
    pick_ = 0;
    for (int i = 0; i < count(); ++i)
        if (file_at(i) == now && (i < firsts() || !now.empty())) pick_ = i;
    grid_.start(pick_);
    app.mixer.sfx("open");
}

void AppEdit::refresh(App& app) {
    game_ = app.app_art.as_game(one_), tile_.forget(), changed_ = true;
    if (said_ >= 0 && !app.app_art.choosing(one_)) {
        const int64_t said = std::exchange(said_, -1);
        if (said ? game_.iidb != said : game_.chosen) app.mixer.sfx("back"), app.alert(tr("não deu para baixar: veja a internet", "it could not be downloaded: check the internet"));
        else app.mixer.sfx("nav");
    }
    if (said_ < 0) app.library.list_gallery(game_);
    if (page_ != Gallery) return;
    const int64_t focused = pick_ >= firsts() ? offers_[size_t(pick_ - firsts())].id : 0;
    fill(app);
    for (int i = 0; focused && i < int(offers_.size()); ++i)
        if (offers_[size_t(i)].id == focused) pick_ = i + firsts();
    pick_ = std::min(pick_, count() - 1);
    if (!waiting_ || app.library.downloading(game_, waiting_)) return;
    const int64_t id = std::exchange(waiting_, 0);
    if (std::any_of(offers_.begin(), offers_.end(), [&](const Offer& o) { return o.id == id && !o.file.empty(); })) app.mixer.sfx("nav");
    else app.mixer.sfx("back"), app.alert(tr("não deu para baixar: veja a internet", "it could not be downloaded: check the internet"));
}

void AppEdit::choose(App& app) {
    const fs::path file = file_at(pick_);
    // The first Ok downloads it, the next one selects it, as for games.
    if (pick_ >= firsts() && file.empty()) return waiting_ = offers_[size_t(pick_ - firsts())].id, app.library.download(game_, waiting_), app.mixer.sfx("ok");
    if (logos_) app.art.set_logo(game_.path, file);
    else app.art.set(ArtPlace::Library, game_.path, file);
    tile_.forget(), changed_ = true, page_ = Rows, rows_in_ = {};
    app.mixer.sfx("ok");
}

void AppEdit::act(App& app, Act a) {
    if (!open_) return;
    if (page_ == Search) {
        const GameSearch::Went went = search_.act(app, a);
        if (went == GameSearch::Went::Stay) return;
        page_ = Rows, rows_in_ = {};
        if (went == GameSearch::Went::Back) return;
        said_ = search_.chosen();
        app.library.forget_gallery(game_), app.app_art.choose(one_, said_);
        return app.mixer.sfx("ok");
    }
    const bool back = a == Act::Back || a == Act::Menu || a == Act::Edit;
    if (page_ == Gallery) {
        if (back) return page_ = Rows, rows_in_ = {}, waiting_ = 0, app.mixer.sfx("back");
        if (a == Act::Ok) return choose(app);
        if (const int to = grid_.go(a, pick_, count()); to != pick_) pick_ = to, app.mixer.sfx("nav");
        return;
    }
    if (back) return open_ = false, app.mixer.sfx("back");
    if (a == Act::Up || a == Act::Down) {
        if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, kRows - 1); to != row_) row_ = to, held_ = 0, app.mixer.sfx("nav");
        return;
    }
    if (a != Act::Ok) return;
    if (row_ == Picture || row_ == Logo) return open_gallery(app, row_ == Logo);
    if (row_ == Details) return app.mixer.sfx("ok"), launcher::open_details(one_);
    if (!looks(app)) return app.mixer.sfx("back"), app.alert(tr("ponha a chave do iidb: ajustes > sistema > integrações", "set the key of iidb: settings > system > integrations"));
    if (said_ >= 0) return app.mixer.sfx("back");
    page_ = Search, search_.open(app, game_, true);
}

void AppEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    rows_in_.update(app.look, dt), gallery_in_.update(app.look, dt);
    if (!open_) return;
    held_ += float(dt), focus_ = follow(focus_, float(row_), dt, 22);
    if (art_ != app.library.art_changes() || found_ != app.app_art.changes()) art_ = app.library.art_changes(), found_ = app.app_art.changes(), refresh(app);
    if (page_ == Search) search_.update(app, dt);
    else if (page_ == Gallery) grid_.update(pick_, dt);
}

std::string AppEdit::value(App& app, int row) const {
    const fs::path chosen = app.art.worn(ArtPlace::Library, game_.path);
    switch (row) {
        case Picture: return chosen.empty() ? tr("automática", "automatic") : chosen == Game::kCoverChosen ? tr("a do app", "from the app") : "iidb";
        case Logo: {
            const auto logo = app.art.chosen_logo(game_.path);
            return !logo ? tr("automático", "automatic") : logo->empty() ? tr("nenhum", "none") : "iidb";
        }
        case Match: return !looks(app) ? tr("falta a chave", "needs its key") : said_ >= 0 ? tr("baixando...", "downloading...") : game_.iidb ? game_.iidb_name : tr("não achado", "not found");
        default: return tr("desinstalar, espaço, permissões", "uninstall, storage, permissions");
    }
}

void AppEdit::draw(App& app, Canvas& c) {
    if (!is_seen()) return;
    std::vector<Hint> hints;
    if (page_ == Search) hints = search_.hints(app);
    else {
        const bool offer = page_ == Gallery && pick_ >= firsts() && file_at(pick_).empty();
        hints = {{Act::Ok, offer ? tr("baixar", "download") : tr("escolher", "select")}, {Act::Back, page_ == Gallery ? tr("voltar", "back") : tr("fechar", "close")}};
    }
    draw_popup(app, c, layer_, popup_of(app, c.w(), c.h()), out_, open_, std::move(hints), [&](Canvas& on, const Rect& body) {
        const Theme& t = app.theme();
        const Rect whole{body.x + 10, body.y + 8, body.w - 20, body.h - 14};
        if (page_ == Gallery) return draw_gallery(app, on, whole);
        if (page_ == Search) return search_.on_screen(app) ? search_.draw_typing(app, on, whole) : search_.draw(app, on, whole, 10);
        const Rect stage = stage_of(body);
        on.fill_round(stage, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));
        const int w = std::min(stage.w - 16, (stage.h - 12) * 16 / 9), h = w * 9 / 16, lift = still() ? 0 : int(std::lround(std::sin(float(app.time) * 1.8f)));
        constexpr int kIcon = 26, kAbout = 10 + kIcon + 9 + 5;
        const bool told = !narrow_of(body);
        const int top = stage.cy() - (h + (told ? kAbout : 0)) / 2;
        const Rect tile{stage.cx() - w / 2, top + lift, w, h};
        tile_.draw(app, on, one_, tile, 4, 1);
        draw_focus(app, on, tile, 4);
        if (told) draw_about(app, on, {tile.x, top + h + 10, w, kAbout - 10}, kIcon);
        draw_rows(app, on, narrow_of(body) ? Rect{body.x + 10, stage.bottom() + 6, body.w - 20, body.bottom() - stage.bottom() - 12}
                                           : Rect{stage.right() + 10, body.y + 8, body.right() - 10 - stage.right() - 10, body.h - 14});
    });
}

// The app itself, whatever it wears.
void AppEdit::draw_about(App& app, Canvas& c, const Rect& r, int side) {
    const Theme& t = app.theme();
    int x = r.x;
    if (const auto own = one_.picture.empty() ? nullptr : app.art.image(one_.picture)) {
        if (own_small_.empty()) own_small_ = own->w > own->h ? cover_fit(*own, side * 16 / 9, side) : fit_inside(*own, side, side);
        c.fine_clear(own, own_small_, {r.x, r.y, own_small_.w, own_small_.h}), x += own_small_.w + 7;
    }
    draw_fitted(app, c, x, r.y + 6, r.right() - x, one_.name, t.text, held_);
    draw_fitted(app, c, x, r.y + 16, r.right() - x, one_.version, t.dim, held_, Font::Thin);
    draw_fitted(app, c, r.x, r.y + side + 9, r.w, one_.id.substr(0, one_.id.find('/')), t.dim, held_, Font::Thin);
}

void AppEdit::draw_rows(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    rows_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) { draw_fitted(app, on, r.x + 2, r.y, r.w - 4, one_.name, t.text, held_, Font::Big); });
    static const struct {
        const char *pt, *en;
        const char* const* icon;
    } kNames[] = {{"imagem", "picture", mask::picture}, {"logo", "logo", mask::layers}, {"app no iidb", "app in iidb", mask::plug}, {"detalhes no android", "details in android", mask::wrench}};
    const int top = r.y + 18, pitch = (r.bottom() - top + 3) / kRows;
    for (int i = 0; i < kRows; ++i) {
        const Rect at{r.x, top + i * pitch, r.w, pitch - 3};
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            app.spots.pick(on, at, row_, i, [this](App&) { held_ = 0; });
            on.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
            const int x = at.x + 30, y = at.cy() - 8, room = at.right() - 8 - x;
            draw_mask(on, kNames[i].icon, at.x + 15, at.cy(), 1, i == row_ ? app.look.accent : t.dim);
            draw_fitted(app, on, x, y, room, tr(kNames[i].pt, kNames[i].en), t.text, i == row_ ? held_ : -1);
            draw_fitted(app, on, x, y + 11, room, value(app, i), t.dim, i == row_ ? held_ : -1, Font::Thin);
        });
    }
    draw_focus(app, c, {r.x, top + int(std::lround(focus_ * float(pitch))), r.w, pitch - 3}, 5, rows_in_.seen(row_in(row_)));
}

void AppEdit::draw_gallery(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    gallery_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) {
        on.text(r.x + 2, r.y + 2, logos_ ? tr("escolha um logo", "choose a logo") : tr("escolha uma imagem", "choose a picture"), t.dim);
    });
    const Color plain = mix(t.panel_light, t.panel, 0.35f);
    auto cell = [&](int i, const Rect& at, float near) {
        const auto picture = [&](const fs::path& file) {
            Media alone;
            alone.files = {file};
            tiles_.draw_media(app, c, cells_[size_t(i)], alone, at, 4, near);
        };
        if (i < firsts()) {
            c.fill_round(at, plain, 4);
            if (i == 1 && !one_.picture.empty()) return picture(one_.picture);
            const char* word = logos_ ? tr("nenhum", "none") : tr("automática", "automatic");
            return c.text(at.cx() - Canvas::text_width(word, Font::Thin) / 2, at.cy() - 2, word, near > 0 ? t.text : t.dim, Font::Thin);
        }
        const Offer& o = offers_[size_t(i - firsts())];
        c.fill_round(at, plain, 4);
        if (const fs::path& file = o.file.empty() ? o.thumb : o.file; !file.empty()) picture(file);
        if (o.file.empty()) draw_download(app, c, at, app.library.downloading(game_, o.id));
    };
    const fs::path now = worn(app);
    grid_.draw(app, c, {r.x, r.y + kListTop, r.w, r.h - kListTop}, count(), pick_, MediaGrid::Wide, 10, [this](App&, int i) { pick_ = i; }, cell, [&](int i) {
        const fs::path file = file_at(i);
        return std::string(file == now && (i < firsts() || !file.empty()) ? MediaGrid::kWorn : "");
    });
}

}  // namespace catui
