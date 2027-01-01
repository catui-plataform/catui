#include "ui/achievements_tile.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "ui/widgets.hpp"

namespace catui {

bool AchievementsTile::update(App& app) {
    const std::array now{app.achievements.changes(), app.achievements.badges(), app.library.changes(), app.play_log.changes(), app.art.arrived()};
    if (now == seen_) return false;
    seen_ = now, game_ = -1;
    const std::vector<Game>& games = app.library.games();
    std::pair<int64_t, bool> best{};
    for (int i = 0; i < int(games.size()); ++i) {
        const auto count = app.achievements.count(games[size_t(i)]);
        if (!count) continue;
        const std::pair is{app.play_log.of(games[size_t(i)]).last, count->won > 0};
        if (game_ < 0 || is > best) game_ = i, best = is;
    }
    if (game_ >= 0) app.achievements.want(games[size_t(game_)]);
    return true;
}

const Game* AchievementsTile::game(App& app) const { return game_ < 0 || game_ >= int(app.library.games().size()) ? nullptr : &app.library.games()[size_t(game_)]; }

bool AchievementsTile::draw(App& app, Canvas& c, const Rect& r, int radius) const {
    const Game* g = game(app);
    const auto count = g ? app.achievements.count(*g) : std::nullopt;
    if (!count) return false;
    const Theme& t = app.theme();
    draw_panel(app, c, r, false, radius);
    const std::string number = std::to_string(count->won) + "/" + std::to_string(count->of);
    const int pad = std::max(4, r.h > 90 ? 9 : r.h / 8), width = Canvas::text_width(number);
    const Rect in = r.grown(-pad);
    const float full = float(count->won) / float(count->of);
    const AchievementSet* set = app.achievements.set(*g);

    // The last ones of the list that were earned, then the next ones to earn.
    std::vector<const Achievement*> order;
    if (set) {
        for (auto it = set->all.rbegin(); it != set->all.rend(); ++it)
            if (it->won) order.push_back(&*it);
        for (const Achievement& a : set->all)
            if (!a.won) order.push_back(&a);
    }
    if (in.w < 80) {  // A picture over the number, or only what fits.
        constexpr int kNumber = 5 + 4 + 3;
        const bool told = width <= r.w - 6 && in.h >= kNumber;
        int side = std::min(in.w, told ? in.h - kNumber - 4 : in.h);
        if (side < 7) side = 0;
        int y = r.cy() - (side + (told ? kNumber + (side ? 4 : 0) : 0)) / 2;
        if (side >= 12 && !order.empty()) draw_badge(app, c, {r.cx() - side / 2, y, side, side}, *order.front());
        else if (side) c.mask(mask::trophy, 7, r.cx() - 3, y + side / 2 - 3, trophy_color(app));
        if (!told) return true;
        y += side ? side + 4 : 0;
        c.text_center(r.cx(), y, number, t.text);
        draw_bar(app, c, {in.x, y + 9, in.w, 3}, full, trophy_color(app));
        return true;
    }
    c.text(in.x, in.y, ellipsis(g->name, in.w - width - 8), t.text);
    c.text(in.right() - width, in.y, number, trophy_color(app));
    draw_bar(app, c, {in.x, in.y + 9, in.w, 3}, full, trophy_color(app));
    const Rect grid{in.x, in.y + 17, in.w, in.bottom() - in.y - 17};
    constexpr int kGap = 4;
    if (grid.h < 10) return true;
    // As many whole ones as fit, reaching both sides.
    const int rows = std::max(1, (grid.h + kGap) / (26 + kGap)), side = (grid.h + kGap) / rows - kGap;
    const int columns = std::max(1, (grid.w + kGap) / (side + kGap));
    const float apart = columns > 1 ? float(grid.w - side) / float(columns - 1) : 0;
    for (int i = 0; i < std::min(int(order.size()), rows * columns); ++i)
        draw_badge(app, c, {grid.x + int(std::lround(apart * float(i % columns))), grid.y + i / columns * (side + kGap), side, side}, *order[size_t(i)]);
    return true;
}

}  // namespace catui
