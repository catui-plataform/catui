#include "ui/wallpaper.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "library/media.hpp"
#include "ui/app.hpp"
#include "ui/waves.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

// Gets the image, or the current frame of an animation, scaled to w x h.
bool shape(App& app, Showing& s, const Wallpaper& w, int width, int height, Color back) {
    if (w.file.empty() || width <= 0 || height <= 0) return false;
    if (is_picture(w.file)) {
        const std::shared_ptr<const Image> picture = app.art.image(w.file, kScreenPicture);
        if (!picture) return false;
        app.animations.show_still(s, picture, w.motion, width, height, back);
        return bool(s.fine);
    }
    // still until it's converted, or without ffmpeg. One from another device comes with an image (AccountSync)
    const bool gif = picture_extension(w.file.string()) == ".gif", sent = w.file.parent_path() == data_dir() / "account";
    if ((gif || sent) && app.animations.state(w.file) != Animations::Ready) {
        const std::shared_ptr<const Image> first = app.art.image(gif ? w.file : fs::path(w.file).replace_extension(".jpg"), kScreenPicture);
        if (first) app.animations.show_still(s, first, w.motion, width, height, back);
        return first && s.fine;
    }
    return app.animations.state(w.file) == Animations::Ready && app.animations.show(s, w.file, app.time, w.motion, width, height, back);
}

// Blends with the theme color by `percent`. Integer math, with red and blue in a single operation.
Image veiled(const Image& from, Color back, int percent) {
    const uint32_t k = uint32_t(percent * 256 / 100), rest = 256 - k, rb = (back & 0xff00ff) * k, g = (back & 0xff00) * k;
    Image out(from.w, from.h);
    for (size_t i = 0; i < from.px.size(); ++i) {
        const Color p = from.px[i];
        out.px[i] = 0xff000000u | (((p & 0xff00ff) * rest + rb) >> 8 & 0xff00ff) | (((p & 0xff00) * rest + g) >> 8 & 0xff00);
    }
    return out;
}


bool seen_kind(const fs::path& file) {
    std::string ext = file.extension().string();
    if (ext.size() < 2) return false;
    for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return (";" + std::string(kSeenKinds) + ";").find(";" + ext.substr(1) + ";") != std::string::npos;
}

}  // namespace

// Renders a backdrop to an image, for the transition between two of them.
static void seen(const Backdrop& b, int w, int h, Image& out) {
    out = Image(w, h);
    if (!b.on()) return;
    const Image& t = *b.picture;
    const int sx = b.shift(b.x, 1), sy = b.shift(b.y, 1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) out.at(x, y) = t.at(((x - sx) % t.w + t.w) % t.w, ((y - sy) % t.h + t.h) % t.h) | 0xff000000u;
}

Backdrop backdrop_of(App& app) {
    static Showing shown;
    static std::shared_ptr<const Image> fine;
    static Image small, before, after, mixed;
    static const Image* made_of = nullptr;
    static Color back = 0;
    static int veil = -1;
    // Start high, so it never matches the serial of the waves.
    static uint64_t serial = uint64_t(1) << 40;
    static Backdrop last;
    static fs::path was;
    static bool known = false;
    static double from = -1e9;
    const Wallpaper& w = app.settings.wallpaper;
    const Color now = app.theme().back;
    const int cw = app.canvas.w(), ch = app.canvas.h();
    const bool on = shape(app, shown, w, cw, ch, now);
    // Keep showing the waves until the wallpaper is loaded.
    const fs::path file = on ? w.file : fs::path();
    if (!known) known = true, was = file;  // No transition when the app starts.
    else if (file != was) was = file, from = app.time, seen(last, cw, ch, before);  // Do this before `small` is updated.
    Backdrop b;
    if (!on) b = wave_backdrop(app);
    else {
        if (shown.fine.get() != made_of || back != now || veil != w.veil) {
            made_of = shown.fine.get(), back = now, veil = w.veil, ++serial;
            fine = w.veil ? std::make_shared<const Image>(veiled(*shown.fine, now, w.veil)) : shown.fine;
            small = w.veil ? veiled(shown.small, now, w.veil) : shown.small;
        }
        b = {&small, serial, 0, 0, fine};
        const float pa = float(fine->w) / float(fine->h), wa = float(cw) / float(ch);
        if (pa > wa) b.u0 = (1 - wa / pa) / 2, b.u1 = 1 - b.u0;
        else b.v0 = (1 - pa / wa) / 2, b.v1 = 1 - b.v0;
    }
    last = b;
    // Transition: a circle with a soft edge that grows from the center.
    constexpr float kChange = 0.7f, kSoft = 14;
    const float t = float(app.time - from) / kChange;
    if (t >= 1 || before.w != cw || before.h != ch) return b;
    seen(b, cw, ch, after);
    mixed = Image(cw, ch);
    const float reach = std::hypot(float(cw), float(ch)) / 2 + kSoft, radius = ease_back(std::max(0.f, t), app.look.bounce) * reach;
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            const float d = std::hypot(float(x - cw / 2) + 0.5f, float(y - ch / 2) + 0.5f), k = std::clamp((radius - d) / kSoft, 0.f, 1.f);
            mixed.at(x, y) = mix(before.at(x, y), after.at(x, y), k) | 0xff000000u;
        }
    return {&mixed, ++serial, 0, 0, std::make_shared<const Image>(mixed)};
}

bool draw_wallpaper(App& app, Canvas& c, const Rect& r, int radius, const Theme& th) {
    static Showing shown;
    const Wallpaper& w = app.settings.wallpaper;
    if (!shape(app, shown, w, r.w, r.h, th.back)) return false;
    c.fine(shown.fine, shown.small, r, radius, 1, 0, 0);
    if (w.veil) c.fill_round(r, see_through(th.back, float(w.veil) / 100), radius);
    return true;
}

void WallpaperPage::start(App& app) {
    const Wallpaper& w = app.settings.wallpaper;
    tab_ = Pictures, waiting_file_ = false, games_open_ = false, row_ = 0, way_ = 1, since_ = 1, opened_ = 0, row_y_ = 0, tab_x_ = 0;
    thumbs_.assign(w.mine.size(), {});
    pick_ = kWaves;
    for (size_t k = 0; k < w.mine.size(); ++k)
        if (w.mine[k] == w.file) pick_ = int(k) + kAdds;
    grid_.start(pick_), games_.keys_apart();
    uint32_t chance = 2654435761u;  // Seed for the simulated games in the preview.
    for (int& k : colors_) chance = chance * 1664525u + 1013904223u, k = int((chance >> 8) % 64);
    app.input.dropped.clear();
}

int WallpaperPage::rows(App& app) const {
    const Wallpaper& w = app.settings.wallpaper;
    return w.file.empty() ? 0 : moves(w.file) ? int(kRows) : int(Loop);
}

fs::path WallpaperPage::file_at(App& app, int i) const {
    const std::vector<fs::path>& mine = app.settings.wallpaper.mine;
    return i >= kAdds && i - kAdds < int(mine.size()) ? mine[size_t(i - kAdds)] : fs::path();
}

std::string WallpaperPage::value(App& app, Row row) const {
    const Wallpaper& w = app.settings.wallpaper;
    switch (row) {
        case Fit: return w.motion.fit == Motion::Fit ? tr("caber", "fit") : w.motion.fit == Motion::Stretch ? tr("esticar", "stretch") : tr("preencher", "fill");
        case Veil: return std::to_string(w.veil);
        case Loop: return w.motion.loop == Motion::PingPong ? tr("vai e volta", "ping-pong") : tr("contínuo", "loop");
        case Speed: {
            char text[16];
            std::snprintf(text, sizeof text, w.motion.speed == std::floor(w.motion.speed) ? "%.0fx" : "%.1fx", double(w.motion.speed));
            return text;
        }
        default: return "";
    }
}

void WallpaperPage::change(App& app, int way) {
    Wallpaper& w = app.settings.wallpaper;
    switch (Row(row_)) {
        case Fit: w.motion.fit = Motion::Filling((int(w.motion.fit) + way + 3) % 3); break;
        case Veil: {
            const int to = std::clamp(w.veil + way * Wallpaper::kVeilStep, 0, Wallpaper::kVeilMost);
            if (to == w.veil) return app.mixer.sfx("back");
            w.veil = to;
            break;
        }
        case Loop: w.motion.loop = w.motion.loop == Motion::Forward ? Motion::PingPong : Motion::Forward; break;
        case Speed: {
            const int n = int(std::size(kSpeeds)), at = int(std::find(std::begin(kSpeeds), std::end(kSpeeds), w.motion.speed) - std::begin(kSpeeds));
            w.motion.speed = kSpeeds[size_t((std::min(at, n - 1) + way + n) % n)];
            break;
        }
        default: return;
    }
    way_ = way, since_ = 0;
    app.settings.save();
    app.mixer.sfx("nav");
}

void WallpaperPage::wear(App& app, const fs::path& file) {
    if (file == app.settings.wallpaper.file) return app.mixer.sfx("back");
    if (moves(file) && app.animations.state(file) == Animations::NoTool)
        return void(asking_ffmpeg_ = file), app.mixer.sfx("open");
    wear_now(app, file);
    app.mixer.sfx("ok");
}

void WallpaperPage::wear_now(App& app, const fs::path& file) {
    app.settings.wallpaper.file = file;
    app.settings.save();
    // Load it right away.
    if (!moves(file) && !file.empty()) app.art.image_now(file, kScreenPicture);
    since_ = 0, grid_.marked();
}

void WallpaperPage::bring(App& app, const fs::path& file) {
    std::vector<fs::path>& mine = app.settings.wallpaper.mine;
    if (const auto it = std::find(mine.begin(), mine.end(), file); it != mine.end()) thumbs_.erase(thumbs_.begin() + (it - mine.begin())), mine.erase(it);
    mine.insert(mine.begin(), file), thumbs_.insert(thumbs_.begin(), MediaShown{});
    if (int(mine.size()) > Wallpaper::kMost) mine.pop_back(), thumbs_.pop_back(), app.alert(tr("cabem 24: o mais antigo saiu", "24 fit: the oldest one left"));
    pick_ = kAdds;
    if (file == app.settings.wallpaper.file) app.settings.wallpaper.file.clear();
    wear(app, file);
}

void WallpaperPage::turn(App& app, int tab) {
    tab = std::clamp(tab, 0, kTabs - 1);
    if (tab == tab_) return;
    tab_ = tab, row_ = 0, row_y_ = 0, opened_ = 0, grid_.enter(), app.mixer.sfx("page");
}

OwnPage::Went WallpaperPage::act(App& app, Act a) {
    if (choosing_file()) return Went::Stay;
    if (!asking_ffmpeg_.empty()) {
        if (a == Act::Ok) bring_ffmpeg(app);
        else if (a == Act::Back) asking_ffmpeg_.clear(), app.mixer.sfx("back");
        return Went::Stay;
    }
    if ((a == Act::PrevPage || a == Act::NextPage) && !(tab_ == Pictures && games_open_)) return turn(app, tab_ + (a == Act::NextPage ? 1 : -1)), Went::Stay;
    if (tab_ == Pictures && games_open_) {
        const GameMedia::Went went = games_.act(app, a);
        if (went == GameMedia::Went::Back) games_open_ = false, grid_.start(pick_);
        else if (went == GameMedia::Went::Chosen) games_.marked(), bring(app, games_.chosen());
        return Went::Stay;
    }
    if (a == Act::Back) return app.mixer.sfx("back"), Went::Back;
    Wallpaper& w = app.settings.wallpaper;
    if (tab_ == Adjust) {
        const int n = rows(app);
        if (!n) return Went::Stay;
        switch (a) {
            case Act::Up:
            case Act::Down:
                if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, n - 1); to != row_) row_ = to, app.mixer.sfx("nav");
                return Went::Stay;
            case Act::Left: return change(app, -1), Went::Stay;
            case Act::Right:
            case Act::Ok: return change(app, 1), Went::Stay;
            default: return Went::Stay;
        }
    }
    const int all = int(w.mine.size()) + kAdds;
    switch (a) {
        case Act::Left:
        case Act::Right:
        case Act::Up:
        case Act::Down:
            if (const int to = grid_.go(a, pick_, all); to != pick_) pick_ = to, app.mixer.sfx("nav");
            return Went::Stay;
        case Act::Ok:
            if (pick_ == kGames) return games_open_ = games_.open(app), Went::Stay;
            if (pick_ == kComputer) return waiting_file_ = true, choose_file(tr("Papel de parede", "Wallpaper"), kSeenKinds, home_dir()), app.mixer.sfx("open"), Went::Stay;
            return wear(app, file_at(app, pick_)), Went::Stay;
        case Act::Edit: {
            if (pick_ < kAdds) return app.mixer.sfx("back"), Went::Stay;
            const size_t k = size_t(pick_ - kAdds);
            if (w.mine[k] == w.file) w.file.clear(), grid_.marked();
            w.mine.erase(w.mine.begin() + long(k)), thumbs_.erase(thumbs_.begin() + long(k));
            pick_ = std::min(pick_, all - 2);
            app.settings.save();
            return app.mixer.sfx("back"), Went::Stay;
        }
        default: return Went::Stay;
    }
}

void WallpaperPage::update(App& app, double dt) {
    since_ += float(dt), opened_ += float(dt);
    if (tab_ == Pictures && games_open_) games_.update(app, dt);
    if (!asking_ffmpeg_.empty() && app.animations.has_tool()) wear_now(app, std::exchange(asking_ffmpeg_, {})), app.mixer.sfx("ok");
    row_y_ = follow(row_y_, float(row_), dt, 22);
    tab_x_ = follow(tab_x_, float(tab_), dt, 18);
    grid_.update(pick_, dt);
    if (waiting_file_ && !choosing_file())
        if (std::string file = take_chosen_file(); waiting_file_ = false, !file.empty()) bring(app, file);
    if (!app.input.dropped.empty()) {
        const fs::path file = std::exchange(app.input.dropped, {});
        if (seen_kind(file)) games_open_ = false, turn(app, Pictures), bring(app, file);
        else app.mixer.sfx("back"), app.alert(tr("isso não é uma imagem nem um vídeo", "this is not a picture nor a video"));
    }
}

std::vector<Hint> WallpaperPage::hints(App& app) const {
    if (!asking_ffmpeg_.empty() && (app.store.bringing() == kFfmpeg || app.store.queued(kFfmpeg) || app.store.wanted == kFfmpeg)) return {{Act::Back, tr("voltar", "back")}};
    if (!asking_ffmpeg_.empty()) return {{Act::Ok, tr("baixar", "download")}, {Act::Back, tr("voltar", "back")}};
    if (tab_ == Pictures && games_open_) return games_.hints(app, tr("usar", "wear"));
    std::vector<Hint> out;
    if (tab_ == Adjust) {
        if (rows(app)) out.push_back({Act::Left, tr("mudar", "change")});
    } else if (pick_ < kWaves) out.push_back({Act::Ok, pick_ == kGames ? tr("ver mídias", "see the media") : tr("abrir arquivo", "open a file")});
    else {
        if (file_at(app, pick_) != app.settings.wallpaper.file) out.push_back({Act::Ok, tr("usar", "wear")});
        if (pick_ >= kAdds) out.push_back({Act::Edit, tr("tirar", "take away")});
    }
    out.push_back({Act::Back, tr("voltar", "back")});
    return out;
}

void WallpaperPage::draw(App& app, Canvas& c, const Rect& r) {
    if (!asking_ffmpeg_.empty()) {
        const int w = std::min(r.w, 360);
        return draw_ffmpeg(app, c, {r.x + (r.w - w) / 2, r.y, w, r.h});
    }
    // The games and their media take the whole page.
    if (tab_ == Pictures && games_open_)
        return games_.draw(app, c, r, [&](const fs::path& f) { return std::string(f == app.settings.wallpaper.file ? MediaGrid::kWorn : ""); }, "", MediaGrid::Wide, 16);
    draw_page_tabs(app, c, {r.x, r.y, r.w, kPageTabs}, {{mask::picture, tr("imagens", "pictures")}, {mask::sliders, tr("ajustes", "adjust")}}, tab_, tab_x_);
    const Rect in{r.x, r.y + kPageTabs + 8, r.w, r.h - kPageTabs - 8};
    if (tab_ == Adjust) return draw_adjust(app, c, in);
    draw_grid(app, c, in);
}

void WallpaperPage::draw_over(App& app, Canvas& c) {
    if (tab_ == Pictures && games_open_) games_.draw_keys(app, c);
}

void WallpaperPage::draw_grid(App& app, Canvas& c, const Rect& r) {
    const Wallpaper& w = app.settings.wallpaper;
    if (thumbs_.size() != w.mine.size()) thumbs_.assign(w.mine.size(), {});
    auto cell = [&](int i, const Rect& at, float near) {
        if (i < kWaves) return draw_add(app, c, tiles_, at, i == kGames ? mask::pad : mask::folder, i == kGames ? tr("jogos", "games") : tr("arquivo", "file"), i == pick_);
        if (i == kWaves) return draw_small_wall(app, c, at, app.theme());
        Media one;
        one.files = {w.mine[size_t(i - kAdds)]};
        tiles_.draw_media(app, c, thumbs_[size_t(i - kAdds)], one, at, 4, near);
    };
    grid_.draw(app, c, r, int(w.mine.size()) + kAdds, pick_, MediaGrid::Wide, 16, [this](App&, int i) { pick_ = i; }, cell,
               [&](int i) { return std::string(i >= kWaves && file_at(app, i) == w.file ? MediaGrid::kWorn : ""); });
}

void WallpaperPage::draw_adjust(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Wallpaper& w = app.settings.wallpaper;
    const int n = rows(app), row_h = n > 2 ? 19 : 24, rows_h = n ? n * (row_h + 4) - 4 : 8;
    const int hw = std::min(r.w, (r.h - rows_h - 10) * 16 / 9), hh = hw * 9 / 16;
    const Rect home{r.cx() - hw / 2, r.y + (r.h - rows_h - 10 - hh) / 2 - (since_ < 0.09f ? 2 : 0), hw, hh};
    draw_small_home(app, c, home, t, colors_);
    if (moves(w.file)) {
        const Animations::State state = app.animations.state(w.file);
        const char* what = state == Animations::NoTool    ? tr("precisa do ffmpeg", "needs ffmpeg")
                           : state == Animations::Working ? tr("preparando...", "getting ready...")
                           : state == Animations::Failed  ? tr("não deu para ler", "could not be read")
                                                          : nullptr;
        if (what) {
            const Rect tag{home.cx() - Canvas::text_width(what) / 2 - 6, home.cy() - 7, Canvas::text_width(what) + 12, 15};
            c.fill_round(tag, t.panel, app.look.key()), c.text_center(home.cx(), tag.y + 5, what, t.text);
        }
    }
    if (n) return draw_rows(app, c, {r.x, r.bottom() - rows_h, r.w, rows_h});
    c.text_center(r.cx(), r.bottom() - 7, tr("use uma imagem para ajustar", "wear a picture to adjust it"), t.dim);
}

void WallpaperPage::draw_rows(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    static const char* const kNames[kRows][2] = {{"encaixe", "fit"}, {"véu", "veil"}, {"repetição", "repeat"}, {"velocidade", "speed"}};
    static const char* const* const kIcons[kRows] = {mask::monitor, mask::layers, mask::move, mask::sliders};
    const int n = rows(app), gap = 4;
    if (!n) return;
    const int row_h = (r.h - (n - 1) * gap) / n;
    for (int i = 0; i < n; ++i) {
        const float in = std::clamp((opened_ - 0.03f * float(i)) / 0.18f, 0.f, 1.f);
        const Rect row{r.x, r.y + i * (row_h + gap) + int(std::lround((1 - ease_out(in)) * 8)), r.w, row_h};
        const bool on = i == row_;
        app.spots.pick(c, row, row_, i);
        draw_panel(app, c, row);
        const int control = i == Veil ? 24 + 8 + 76 : std::min(132, row.w - 29);
        if (i == Veil) draw_slider(app, c, row.right() - 4, row.cy(), float(app.settings.wallpaper.veil) / float(Wallpaper::kVeilMost), value(app, Veil), false);
        else draw_choice(app, c, row.right() - 4, row.cy(), control, value(app, Row(i)), on, since_, way_, false);
        const Color ink = on ? t.text : mix(t.text, t.dim, 0.4f);
        const char* name = tr(kNames[i][0], kNames[i][1]);
        c.mask(kIcons[i], 7, row.x + 9, row.cy() - 3, ink);
        if (Canvas::text_width(name) <= row.right() - 8 - control - row.x - 25) c.text(row.x + 25, row.cy() - 2, name, ink);
    }
    draw_focus(app, c, {r.x, r.y + int(std::lround(row_y_ * float(row_h + gap))), r.w, row_h}, app.look.panel());
}

}  // namespace catui
