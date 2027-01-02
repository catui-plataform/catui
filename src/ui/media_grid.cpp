#include "ui/media_grid.hpp"

#include <algorithm>
#include <cmath>

namespace catui {

static constexpr int kGap = 6, kLeast[] = {94, 56, 46};

void MediaGrid::light(int pick) { x_ = float(pick % columns_), y_ = float(pick / columns_); }

void MediaGrid::start(int pick) { light(pick), roll_.reset(), in_ = 0, put_ = 1e9f, scroll_ = std::max(0.f, y_ - 1); }

int MediaGrid::go(Act a, int pick, int n) const {
    const int column = pick % columns_, line = pick / columns_;
    switch (a) {
        case Act::Left: return column ? pick - 1 : pick;
        case Act::Right: return column < columns_ - 1 && pick + 1 < n ? pick + 1 : pick;
        case Act::Up: return line ? pick - columns_ : pick;
        case Act::Down: return line < (n - 1) / columns_ ? std::min(pick + columns_, n - 1) : pick;
        default: return pick;
    }
}

void MediaGrid::update(int pick, double dt) {
    in_ += float(dt), put_ += float(dt);
    if (pick >= 0) x_ = follow(x_, float(pick % columns_), dt, 24), y_ = follow(y_, float(pick / columns_), dt, 24);
    const float line = float(std::max(0, pick) / columns_);
    const float to = roll_.to(pick, std::clamp(scroll_, line - float(seen_ - 1), line));
    scrolls_ = std::fabs(scroll_ - to) > 0.004f;
    scroll_ = scrolls_ ? follow(scroll_, to, dt, 16) : to;
}

bool MediaGrid::rests() const { return in_ > 0.6f && put_ > 0.4f && !scrolls_; }

void MediaGrid::draw_light(App& app, Canvas& c, const Rect& r) {
    const Rect at{r.x + int(std::lround(x_ * float(step_x_))), r.y + int(std::lround((y_ - scroll_) * float(step_y_))), step_x_ - kGap, step_y_ - kGap};
    const Rect was = c.clip(), area = r.grown(4);
    EdgeMelt melt;
    melt.keep(c, area);
    c.set_clip(intersect(was, area));
    draw_focus(app, c, at, 4);
    c.set_clip(was);
    melt.draw(c, above_, below_);
}

void MediaGrid::draw(App& app, Canvas& c, const Rect& r, int n, int pick, Size size, int margin, const Point& point, const Cell& cell, const Mark& mark, bool lit, std::optional<Act> held) {
    const Theme& t = app.theme();
    // Make room for the scroll arrow if the panel is too narrow.
    const int spare = margin < 16 ? kMoreRoom : 0;
    const int columns = std::max(2, (r.w - spare + kGap) / (kLeast[size] + kGap)), lines = (n + columns - 1) / columns;
    int w = 0, h = 0;
    auto fit = [&](int room) { w = (room - (columns - 1) * kGap) / columns, h = size == Wide ? w * 9 / 16 : w; };
    fit(r.w);
    if (lines * (h + kGap) - kGap > r.h) fit(r.w - spare);
    const int step_x = step_x_ = w + kGap, step_y = step_y_ = h + kGap;
    if (columns != columns_) columns_ = columns, light(std::max(0, pick)), scroll_ = std::max(0.f, y_ - 1);
    seen_ = std::max(1, (r.h + kGap) / step_y);
    const int above = above_ = int(std::lround(scroll_ * float(step_y))), below = below_ = std::max(0, lines * step_y - kGap - r.h - above);
    const Rect area = r.grown(4), was = c.clip();
    roll_.area(app, c, area, float(step_y), float(lines * step_y - kGap - r.h) / float(step_y), scroll_);
    melt_.keep(c, area);
    c.set_clip(intersect(was, area));
    for (int i = std::max(0, int(scroll_) - 1) * columns; i < n; ++i) {
        const float in = std::clamp((in_ - 0.04f - 0.02f * float(std::min(i, 12))) / 0.2f, 0.f, 1.f);
        const Rect place{r.x + i % columns * step_x, r.y + i / columns * step_y - above, w, h}, at = place.moved(0, int(std::lround((1 - ease_out(in)) * 8)));
        if (place.bottom() < area.y) continue;
        if (place.y > area.bottom()) break;
        const std::string m = mark ? mark(i) : "";
        if (!m.empty()) c.fill_round(at.grown(2), app.look.accent, 6), c.fill_round(at, t.panel, 4);
        cell(i, at, i == pick ? 1.f : 0.f);
        app.spots.add(c, place, [point, i, pick](App& app) {
            if (i != pick) point(app, i), app.mixer.sfx("nav");
        }, !looks_first ? Spots::Do() : [on = i == pick](App& app) {
            if (on || !app.input.mouse.touch) Spots::press(app, Act::Ok);
        });
        if (held) app.spots.right([held](App& app) { Spots::press(app, *held); });
        if (m.empty()) continue;
        const int mw = m == kWorn ? 10 : Canvas::text_width(m) + 6;
        const int drop = int(std::lround((1 - ease_back(std::min(1.f, put_ / 0.3f), app.look.bounce)) * 10));
        const Rect tag{at.right() - 2 - mw, at.y + 2 - (i == pick ? drop : 0), mw, m == kWorn ? 10 : 11};
        c.fill_round(tag, app.look.accent, 4);
        if (m != kWorn) c.text(tag.x + 3, tag.y + 3, m, brand::ink);
        else c.fill({tag.x + 2, tag.y + 5, 2, 2}, brand::ink), c.fill({tag.x + 4, tag.y + 6, 2, 2}, brand::ink), c.fill({tag.x + 6, tag.y + 3, 2, 3}, brand::ink);
    }
    c.set_clip(was);
    melt_.draw(c, above, below);
    if (lit && pick >= 0 && n) draw_light(app, c, r);
    draw_more_beside(app, c, r.x + columns * step_x - kGap, r.right() + margin, r, above, below);
}

void draw_add(App& app, Canvas& c, Tiles& tiles, const Rect& at, const char* const* icon, const char* word, bool focused) {
    const Color ink = focused ? app.theme().text : app.theme().dim;
    tiles.draw_empty(app, c, at, 4);
    c.fill({at.cx() - 4, at.cy() - 8, 9, 2}, ink), c.fill({at.cx() - 1, at.cy() - 11, 2, 9}, ink);
    c.mask(icon, 7, at.cx() - 4, at.cy() + 1, ink);
    c.text(at.cx() - Canvas::text_width(word, Font::Thin) / 2, at.bottom() - 10, word, ink, Font::Thin);
}

}  // namespace catui
