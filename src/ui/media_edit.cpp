#include "ui/media_edit.hpp"

#include <algorithm>
#include <cmath>

#include "library/store.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
static constexpr Turn row_in(int i) { return {0.02f + 0.03f * float(i), 0.24f, 0.95f, 3}; }
static constexpr int kW = 356, kH = 196, kSide = 104;  // Same size as the game editor.
static constexpr int kMost = 20;
static constexpr int kAdds = 2;

static Rect popup_of(App& app, int cw, int ch) {
    const int w = std::min(kW, cw - 20), h = std::min((w < 300 ? kH + 70 : kH) + popup_foot(app), ch - 40);
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}
static bool narrow_of(const Rect& r) { return r.w < 300; }
static Rect stage_of(const Rect& r) { return narrow_of(r) ? Rect{r.x + 8, r.y + 8, r.w - 16, 62} : Rect{r.x + 8, r.y + 8, kSide, r.h - 16}; }
static Rect right_of(const Rect& r) {
    const Rect stage = stage_of(r);
    return narrow_of(r) ? Rect{r.x + 10, stage.bottom() + 6, r.w - 20, r.bottom() - stage.bottom() - 12}
                        : Rect{stage.right() + 10, r.y + 8, r.right() - 10 - stage.right() - 10, r.h - 14};
}
static void choose(const char* why) { choose_file(why, kSeenKinds, home_dir()); }
static Rect place_of(const Rect& body, bool files) { return files ? Rect{body.x + 10, body.y + 8, body.w - 20, body.h - 14} : right_of(body); }
static constexpr int kListTop = 16;

void MediaEdit::open(App& app, const Media& media, Detail detail, int w, int h, Done done) {
    media_ = media, detail_ = detail_shown(detail, w), cells_w_ = w, cells_h_ = h, done_ = std::move(done);
    row_ = 0, focus_ = 0, since_ = 1e9f, held_ = 0, rows_in_ = {}, preview_ = {}, waiting_file_ = false, page_ = Rows, open_ = true;
    app.input.dropped.clear();
    app.mixer.sfx("open");
}

bool MediaEdit::moves() const {
    return std::any_of(media_.files.begin(), media_.files.end(), [](const fs::path& f) { return !is_picture(f); });
}
bool MediaEdit::needs_tool(App& app) const { return moves() && !app.animations.has_tool(); }

void MediaEdit::changed(App& app) {
    if (needs_tool(app)) app.store.refresh();
    done_(media_, detail_);
}

std::string MediaEdit::value(Row row) const {
    const size_t n = media_.files.size();
    switch (row) {
        case Files:
            if (n == 0) return tr("escolher...", "choose...");
            return n == 1 ? media_.files[0].filename().string() : std::to_string(n) + tr(" arquivos", " files");
        case Fit:
            return media_.motion.fit == Motion::Fit ? tr("caber", "fit") : media_.motion.fit == Motion::Stretch ? tr("esticar", "stretch") : tr("preencher", "fill");
        case Loop: return media_.motion.loop == Motion::PingPong ? tr("vai e volta", "ping-pong") : tr("contínuo", "loop");
        case Speed: {
            char text[16];
            std::snprintf(text, sizeof text, media_.motion.speed == std::floor(media_.motion.speed) ? "%.0fx" : "%.1fx", double(media_.motion.speed));
            return text;
        }
        case Each: return std::to_string(media_.seconds) + "s";
        case Details: return detail_name(detail_);
        default: return "";
    }
}

void MediaEdit::change(App& app, int way) {
    if (quiet(row_)) return app.mixer.sfx("back");
    auto next = [way](const auto& all, auto now) {
        const int n = int(std::size(all));
        const int at = int(std::find(std::begin(all), std::end(all), now) - std::begin(all));
        return all[size_t((std::min(at, n - 1) + way + n) % n)];
    };
    switch (Row(row_)) {
        case Fit: media_.motion.fit = Motion::Filling((int(media_.motion.fit) + way + 3) % 3); break;
        case Loop: media_.motion.loop = media_.motion.loop == Motion::Forward ? Motion::PingPong : Motion::Forward; break;
        case Speed: media_.motion.speed = next(kSpeeds, media_.motion.speed); break;
        case Each: media_.seconds = next(kSlideSeconds, media_.seconds); break;
        case Details: {
            const int all = details_for(cells_w_);
            detail_ = Detail((std::min(int(detail_), all - 1) + way + all) % all);
            break;
        }
        default: return;
    }
    way_ = way, since_ = 0;
    app.mixer.sfx("nav");
    changed(app);
}

void MediaEdit::act(App& app, Act a) {
    if (!open_ || choosing_file()) return;
    if (needs_tool(app)) {
        if (a == Act::Back) {  // Remove the animated files, which can't be played without ffmpeg.
            std::erase_if(media_.files, [](const fs::path& f) { return !is_picture(f); });
            page_ = Rows, preview_ = {}, changed(app);
            return app.mixer.sfx("back");
        }
        if (a == Act::Menu) return void(open_ = false), app.mixer.sfx("back");
        if (a == Act::Ok) bring_ffmpeg(app);
        return;
    }
    if (page_ == List) return act_list(app, a);
    if (page_ == Games) {
        const GameMedia::Went went = games_.act(app, a);
        if (went == GameMedia::Went::Back) page_ = List, pick_ = 0, preview_ = {};
        else if (went == GameMedia::Went::Chosen) {
            games_.marked();
            if (const int at = in_sequence(games_.chosen()); at >= 0) remove(app, at);
            else add(app, games_.chosen());
        }
        return;
    }
    if (a == Act::Back || a == Act::Menu) return void(open_ = false), void(waiting_file_ = false), app.mixer.sfx("back");
    switch (a) {
        case Act::Up:
        case Act::Down:
            if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, kRows - 1); to != row_) row_ = to, held_ = 0, app.mixer.sfx("nav");
            return;
        case Act::Left:
        case Act::Right: return change(app, a == Act::Right ? 1 : -1);
        case Act::Ok: return row_ == Files ? open_list(app) : change(app, 1);
        default: return;
    }
}

void MediaEdit::open_list(App& app) {
    page_ = List, pick_ = count() ? kAdds : 0, grid_.start(pick_), files_in_ = {}, preview_ = {};
    thumbs_.assign(media_.files.size(), {}), at_.assign(media_.files.size(), {});
    app.mixer.sfx("open");
}

int MediaEdit::in_sequence(const fs::path& file) const {
    const auto at = std::find(media_.files.begin(), media_.files.end(), file);
    return at == media_.files.end() ? -1 : int(at - media_.files.begin());
}

void MediaEdit::add(App& app, const fs::path& file) {
    if (count() >= kMost) return app.mixer.sfx("back"), app.alert(tr("uma mídia tem até 20 arquivos", "a media tile holds up to 20 files"));
    media_.files.push_back(file), thumbs_.emplace_back(), at_.push_back({0, float(grid_.place(0).h) / 2, 0});
    // Start converting it in the background.
    if (!is_picture(file) && !needs_tool(app)) app.animations.state(file);
    app.mixer.sfx("ok");
    changed(app);
}

void MediaEdit::take(App& app, const fs::path& file) {
    if (replacing_ >= 0 && replacing_ < count()) {
        media_.files[size_t(replacing_)] = file, thumbs_[size_t(replacing_)] = {}, at_[size_t(replacing_)].pop = 0, preview_ = {};
        app.mixer.sfx("ok");
        changed(app);
    } else add(app, file);
    replacing_ = -1;
}

void MediaEdit::remove(App& app, int i) {
    media_.files.erase(media_.files.begin() + i), thumbs_.erase(thumbs_.begin() + i), at_.erase(at_.begin() + i);
    for (int k = i; k < count(); ++k) {
        const Rect was = grid_.place(k + kAdds + 1), now = grid_.place(k + kAdds);
        at_[size_t(k)].dx += float(was.x - now.x), at_[size_t(k)].dy += float(was.y - now.y);
    }
    preview_ = {};
    app.mixer.sfx("back");
    changed(app);
}

void MediaEdit::move(App& app, int way) {
    const int one = pick_ - kAdds, other = one + way;
    if (one < 0 || other < 0 || other >= count()) return app.mixer.sfx("back");
    const Rect a = grid_.place(one + kAdds), b = grid_.place(other + kAdds);
    std::swap(media_.files[size_t(one)], media_.files[size_t(other)]), std::swap(thumbs_[size_t(one)], thumbs_[size_t(other)]);
    std::swap(at_[size_t(one)], at_[size_t(other)]);
    at_[size_t(other)].dx += float(a.x - b.x), at_[size_t(other)].dy += float(a.y - b.y);
    at_[size_t(one)].dx += float(b.x - a.x), at_[size_t(one)].dy += float(b.y - a.y);
    pick_ = other + kAdds, app.mixer.sfx("nav");
    changed(app);
}

void MediaEdit::act_list(App& app, Act a) {
    const int all = count() + kAdds;
    switch (a) {
        case Act::Back:
        case Act::Menu: page_ = Rows, rows_in_ = {}, preview_ = {}, app.mixer.sfx("back"); return;
        case Act::Left:
        case Act::Right:
        case Act::Up:
        case Act::Down:
            if (const int to = grid_.go(a, pick_, all); to != pick_) pick_ = to, preview_ = {}, app.mixer.sfx("nav");
            return;
        case Act::PrevPage:
        case Act::NextPage: return move(app, a == Act::NextPage ? 1 : -1);
        case Act::Edit:
            if (pick_ < kAdds) return app.mixer.sfx("back");
            remove(app, pick_ - kAdds);
            pick_ = std::min(pick_, all - 2);
            return;
        case Act::Ok:
            if (pick_ == 0) {
                if (games_.open(app)) page_ = Games, preview_ = {};
                return;
            }
            replacing_ = pick_ >= kAdds ? pick_ - kAdds : -1, waiting_file_ = true, choose(tr("Mídia", "Media"));
            return app.mixer.sfx("open");
        default: return;
    }
}

void MediaEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    rows_in_.update(app.look, dt), files_in_.update(app.look, dt);
    if (!open_) return;
    since_ += float(dt), held_ += float(dt);
    focus_ = follow(focus_, float(row_), dt, 22);
    if (waiting_file_ && !choosing_file())
        if (std::string file = take_chosen_file(); waiting_file_ = false, !file.empty()) take(app, file);
    if (!app.input.dropped.empty()) replacing_ = -1, take(app, std::exchange(app.input.dropped, {}));
    for (Glide& g : at_) g.dx = follow(g.dx, 0, dt, 14), g.dy = follow(g.dy, 0, dt, 14), g.pop += float(dt);
    if (page_ == Rows) return;
    if (page_ == Games) return games_.update(app, dt);
    grid_.update(pick_, dt);
}

void MediaEdit::draw(App& app, Canvas& c) {
    if (!is_seen()) return;
    std::vector<Hint> hints;
    if (needs_tool(app)) hints = {{Act::Ok, tr("baixar", "download")}, {Act::Back, tr("voltar", "back")}};
    else if (page_ == List && pick_ >= kAdds) {
        hints = {{Act::Ok, tr("trocar", "change")}, {Act::Edit, tr("remover", "remove")}};
        if (count() > 1) hints.push_back({Act::NextPage, tr("mover", "move")});
        hints.push_back({Act::Back, tr("voltar", "back")});
    } else if (page_ == List) hints = {{Act::Ok, pick_ == 0 ? tr("dos jogos", "from the games") : tr("do computador", "from the computer")}, {Act::Back, tr("voltar", "back")}};
    else if (page_ == Games) hints = games_.hints(app, tr("pôr ou tirar", "put or take out"));
    else if (row_ != Files && !quiet(row_)) hints = {{Act::Left, tr("trocar", "change")}, {Act::Back, tr("fechar", "close")}};
    else hints = {{Act::Ok, tr("escolher", "select")}, {Act::Back, tr("fechar", "close")}};
    draw_popup(app, c, layer_, popup_of(app, c.w(), c.h()), out_, open_, std::move(hints), [&](Canvas& on, const Rect& body) {
        if (page_ != Rows && !needs_tool(app)) {
            const Rect all = place_of(body, true);
            if (page_ == List) draw_list(app, on, all);
            else games_.draw(app, on, all, [&](const fs::path& f) { const int k = in_sequence(f); return k < 0 ? std::string() : std::to_string(k + 1); },
                             std::to_string(count()) + "/" + std::to_string(kMost));
            return;
        }
        const Theme& t = app.theme();
        const Rect stage = stage_of(body);
        on.fill_round(stage, mix(t.panel, t.back, 0.35f), std::max(0, app.look.panel() - 3));
        const int box = narrow_of(body) ? stage.h - 12 : std::min(stage.w - 20, stage.h - 36);
        const int most = std::max(cells_w_, cells_h_), unit = std::max(6, (box - (most - 1) * 2) / most);
        const int tw = cells_w_ * unit + (cells_w_ - 1) * 2, th = cells_h_ * unit + (cells_h_ - 1) * 2;
        const int lift = int(std::lround(std::sin(float(app.time) * 1.8f)));
        const Rect tile = narrow_of(body) ? Rect{stage.x + 6 + (box - tw) / 2, stage.y + 6 + (box - th) / 2 + lift, tw, th}
                                          : Rect{stage.cx() - tw / 2, stage.y + (stage.h - 18 - th) / 2 + lift, tw, th};
        const int radius = std::min(app.look.tile(), unit / 3);
        if (media_.files.empty()) kinds_.draw(app, on, KindCards::kMedia, tile, radius, 0, false);
        else tiles_.draw_media(app, on, preview_, media_, tile, radius, 1, detail_);
        draw_focus(app, on, tile, radius, 1);
        const std::string size = std::to_string(cells_w_) + "x" + std::to_string(cells_h_);
        const int sw = Canvas::text_width(size) + 10, sx = narrow_of(body) ? stage.x + 6 + box + 10 : stage.cx() - sw / 2;
        const int sy = narrow_of(body) ? stage.y + 10 : stage.bottom() - 16;
        on.fill_round({sx, sy, sw, 10}, t.panel_light, 4), on.text(sx + 5, sy + 3, size, t.dim);
        const Rect right = right_of(body);
        if (needs_tool(app)) draw_ffmpeg(app, on, right);
        else draw_rows(app, on, right);
    });
}

void MediaEdit::draw_rows(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    rows_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) { on.text(r.x + 2, r.y, tr("mídia", "media"), t.text, Font::Big); });
    const int top = r.y + 16, pitch = std::max(14, (r.bottom() - top + 3) / kRows);
    static const char* const kNames[][2] = {{"arquivos", "files"}, {"encaixe", "fit"},   {"repetição", "repeat"},
                                            {"velocidade", "speed"}, {"cada um", "each"}, {"detalhe", "detail"}};
    for (int i = 0; i < kRows; ++i) {
        const Rect at{r.x, top + i * pitch, r.w, pitch - 3};
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            app.spots.pick(on, at, row_, i, [this](App&) { held_ = 0; });
            const int mid = at.y + at.h / 2, text_y = at.y + (at.h - 5) / 2;
            on.fill_round(at, mix(t.panel, t.back, 0.2f), 5);
            const char* name = tr(kNames[i][0], kNames[i][1]);
            const int room = at.w - 15, label_w = std::min(Canvas::text_width(name), room / 2), right = at.right() - 6, w = std::min(118, room - label_w - 8);
            draw_fitted(app, on, at.x + 9, text_y, label_w, name, quiet(i) ? t.dim : t.text);
            if (i == Files) {
                const std::string v = value(Files);
                draw_fitted(app, on, right - std::min(w, Canvas::text_width(v)), text_y, w, v, media_.files.empty() ? app.look.accent : t.dim, i == row_ ? held_ : -1);
            }
            else draw_choice(app, on, right, mid, w, value(Row(i)), i == row_, i == row_ ? since_ : 1e9f, way_, quiet(i));
        });
    }
    draw_focus(app, c, {r.x, top + int(std::lround(focus_ * float(pitch))), r.w, pitch - 3}, 5, rows_in_.seen(row_in(row_)));
}

void MediaEdit::draw_list(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int n = count();
    files_in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) {
        on.text(r.x + 2, r.y, tr("arquivos", "files"), t.text, Font::Big);
        const std::string most = std::to_string(n) + "/" + std::to_string(kMost);
        on.text(r.right() - 2 - Canvas::text_width(most), r.y + 3, most, t.dim);
    });
    auto cell = [&](int i, const Rect& place, float near) {
        if (i < kAdds) return draw_add(app, c, tiles_, place, i == 0 ? mask::pad : mask::folder, i == 0 ? tr("jogos", "games") : tr("arquivo", "file"), i == pick_);
        const int k = i - kAdds;
        const Glide& g = at_[size_t(k)];
        const float pop = 1 + 0.2f * std::max(0.f, 1 - g.pop / 0.4f);
        const int s = int(std::lround(float(place.w) * pop));
        const Rect at{place.x + int(std::lround(g.dx)) + (place.w - s) / 2, place.y + int(std::lround(g.dy)) + (place.h - s) / 2, s, s};
        Media alone = media_;
        alone.files = {media_.files[size_t(k)]}, alone.motion.fit = Motion::Fill;
        tiles_.draw_media(app, c, thumbs_[size_t(k)], alone, at, 4, near);
        const std::string number = std::to_string(k + 1);
        c.fill_round({at.x + 2, at.y + 2, Canvas::text_width(number) + 5, 10}, see_through(brand::ink, 0.7f), 3);
        c.text(at.x + 5, at.y + 5, number, brand::cream);
    };
    grid_.draw(app, c, {r.x, r.y + kListTop, r.w, r.h - kListTop}, n + kAdds, pick_, MediaGrid::Large, 10, [this](App&, int i) { pick_ = i, preview_ = {}; }, cell);
}

}  // namespace catui
