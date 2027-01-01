#include "ui/library_page.hpp"

#include <algorithm>
#include <cmath>

namespace catui {

static constexpr double kStay = 1.8;  // Seconds on each game of the preview.
static constexpr int kPictures = 14;
static constexpr int kSigns = int(LibraryMode::Count), kSignW = 11, kSignH = 9;
static const char* const kSign[kSigns][kSignH] = {
    {".###...###.", "#####.#####", "#####.#####", ".###...###.", "....###....", "...#####...", "...#####...", "...#####...", "....###...."},
    {"#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#", "#.#######.#"},
    {"...........", "...#####...", "...#####...", "##.#####.##", "##.#####.##", "##.#####.##", "...#####...", "...#####...", "..........."}};
static const char* const kCheck[6] = {"......#", ".....##", "#...##.", "##.##..", ".###...", "..#...."};

void LibraryPage::start(App& app) {
    at_ = int(app.settings.library), shown_ = 1, next_ = app.time + kStay, step_ = 0, walk_ = 0;
    std::vector<int> games;
    for (int i = 1; i <= kPictures; ++i) games.push_back(-i);
    pictures_.clear();
    for (CoverRow& row : rows_) row.forget(), row.show(games, 0);
}

OwnPage::Went LibraryPage::act(App& app, Act a) {
    if (a == Act::Back) return app.mixer.sfx("back"), Went::Back;
    if (a == Act::Left || a == Act::Right) turn(app, at_ + (a == Act::Left ? -1 : 1));
    if (a == Act::Ok) choose(app);
    return Went::Stay;
}

void LibraryPage::choose(App& app) {
    if (int(app.settings.library) == at_) return;
    app.settings.library = LibraryMode(at_), app.settings.save(), app.mixer.sfx("ok");
}

void LibraryPage::turn(App& app, int to) {
    to = std::clamp(to, 0, kSigns - 1);
    if (to == at_) return;
    at_ = to, shown_ = 0, next_ = app.time + kStay, app.mixer.sfx("nav");
}

void LibraryPage::update(App& app, double dt) {
    shown_ += float(dt);
    if (app.time >= next_ && !still()) next_ = app.time + kStay, ++step_, rows_[at_].step(1);
    walk_ = still() ? float(step_) : follow(walk_, float(step_), dt, 8);
    rows_[at_].update(dt);
}

std::vector<Hint> LibraryPage::hints(App&) const { return {{Act::Ok, tr("escolher", "select")}, {Act::Back, tr("voltar", "back")}}; }

void LibraryPage::draw_orbs(App& app, Canvas& c, const Rect& r) {
    // The distances of the library (kOrb, kFocusScale, kEdgeScale).
    const float pitch = float(r.h) * 0.42f;
    const int columns = int(float(r.w) / pitch / 2) + 2, from = int(std::floor(walk_));
    if (pictures_.empty())
        for (int i = 0; i < kPictures; ++i) pictures_.push_back(placeholder(i, 72, 72));
    Rect lit;
    for (int row = -2; row <= 2; ++row)
        for (int column = from - columns; column <= from + columns + 1; ++column) {
            const float x = (float(column) + float(std::abs(row) % 2) * 0.5f - walk_) * pitch, y = float(row) * pitch * 0.9f, far = std::hypot(x, y) / pitch;
            const bool focused = row == 0 && column == step_;
            const int side = int(std::lround(pitch * (0.78f - 0.05f * std::min(3.f, far) + 0.27f * std::max(0.f, 1 - far))));
            const Rect at{r.cx() + int(std::lround(x)) - side / 2, r.cy() + int(std::lround(y)) - side / 2, side, side};
            if (intersect(at, c.clip()).w <= 0) continue;
            c.picture(pictures_[size_t(((column + row * 5) % kPictures + kPictures) % kPictures)], at, side / 2, 1, 0, 0, std::max(0.45f, 1 - 0.14f * far));
            if (focused) lit = at;
        }
    if (lit.w > 0) draw_focus(app, c, lit.grown(1), lit.w / 2 + 1);
}

void LibraryPage::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const bool low = r.h < 150;
    const int high = low ? 26 : 34, gap = low ? 6 : 8, wide = (r.w - (kSigns - 1) * gap) / kSigns, round = app.look.tile();
    const Rect view{r.x, r.y, r.w, r.h - high - gap}, inside = view.grown(-1);
    c.fill_round(view, t.edge, round), c.fill_round(inside, mix(t.back, t.panel, 0.55f), std::max(0, round - 1));
    const Rect was = c.clip();
    const float in = still() ? 1 : std::clamp(shown_ / 0.25f, 0.f, 1.f), gone = (1 - in) * (1 - in);
    c.set_clip(intersect(inside, was));
    if (LibraryMode(at_) == LibraryMode::Classic) {
        melt_.keep(c, inside);
        draw_orbs(app, c, inside);
        melt_.draw(c, 99, 99, true, inside.w / 6);
    } else {
        CoverRow& row = rows_[at_];
        if (LibraryMode(at_) == LibraryMode::Horizontal) {  // The art of the game in focus, as in the library.
            Image& scene = scenes_[row.at()];
            if (scene.w != inside.w || scene.h != inside.h) scene = placeholder(row.at(), inside.w, inside.h);
            c.picture(scene, inside, std::max(0, round - 1), 1, 0, 0), c.fill_round(inside, see_through(t.back, 0.55f), std::max(0, round - 1));
        }
        const int pad = LibraryMode(at_) == LibraryMode::Horizontal ? inside.h / 5 : inside.h / 8;
        // The corners are left out, the fade would fill them.
        row.draw(app, c, {inside.x, inside.y + round, inside.w, inside.h - 2 * round}, {inside.x, inside.y + pad, inside.w, inside.h - 2 * pad}, gone);
    }
    c.set_clip(was);

    for (int i = 0; i < kSigns; ++i) {
        const Rect b{r.x + i * (wide + gap), r.bottom() - high, wide, high};
        const bool on = i == at_;
        app.spots.add(c, b, nullptr, [this, i](App& app) { turn(app, i), choose(app); });
        draw_panel(app, c, b);
        if (on) c.fill_round(b.grown(-1), see_through(t.text, 0.08f), std::max(0, app.look.panel() - 1));
        const int times = low || wide < 110 ? 1 : 2, x = b.x + 10, y = b.cy() - kSignH * times / 2;
        const Color ink = on ? app.look.accent : t.dim;
        for (int row = 0; row < kSignH; ++row)
            for (int column = 0; column < kSignW; ++column)
                if (kSign[i][row][column] == '#') c.fill({x + column * times, y + row * times, times, times}, ink);
        const bool used = i == int(app.settings.library);
        const int from = x + kSignW * times + 8, to = b.right() - 10 - (used ? 17 : 0);
        if (const char* name = library_mode_name(LibraryMode(i)); Canvas::text_width(name) <= to - from) c.text(from, b.cy() - 2, name, on ? t.text : t.dim);
        if (used) {
            const int cx = b.right() - 10 - 6, cy = b.cy();
            c.circle(cx, cy, 5, app.look.accent), c.mask(kCheck, 6, cx - 3, cy - 2, brand::ink);
        }
        if (on) draw_focus(app, c, b, app.look.panel());
    }
}

}  // namespace catui
