// Popup to add something to an empty cell of the home. First shows a searchable list of tile types,
// then the games (GamePicker) or the editor of the chosen type, which the home opens. Types that
// are not implemented yet are shown as coming soon.
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <tuple>
#include <vector>

#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/game_picker.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Cards for each tile type, cached by size. Also used for collections and media tiles without an
// image, and for achievements without a game.
class KindCards {
public:
    static constexpr int kCollection = 1, kMedia = 3, kAchievements = 4;
    const Image& card(App& app, int kind, int w, int h, int radius);
    const Image& glyph(int kind, int w, int h, Color ink);
    void draw(App& app, Canvas& c, int kind, const Rect& r, int radius, int lift = 0, bool named = true, float alpha = 1);

private:
    std::map<std::tuple<int, int, int, int, uint64_t>, Image> kept_;
    int look_ = -1;
};

class AddHome {
public:
    using Put = std::function<void(int game)>;
    using Widget = std::function<void(Tile::Kind kind)>;
    // page: opened from the profile page, which doesn't support interactive tiles.
    void open(App& app, Put put, Widget widget, bool page = false);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const { return open_ && (games_ ? picker_.typing() : search_.focused); }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    void draw_kinds(App& app, Canvas& c, const Rect& r);
    void draw_games(App& app, Canvas& c, const Rect& r);
    void open_games(App& app);
    void choose(App& app);
    void search_kinds(App& app);

    Put put_;
    Widget widget_;
    bool page_ = false;
    bool open_ = false, games_ = false;
    float out_ = 0;
    int kind_ = 0;
    SearchField search_;
    GamePicker picker_;
    std::vector<int> kinds_shown_;
    size_t kinds_for_ = 0;  // The list changes when the debug panel adds simulated types.
    float kinds_scroll_ = 0;
    ListRoll kinds_roll_;
    float lit_y_ = 0;
    bool lit_set_ = false;
    Entrance kinds_in_, games_in_;
    EdgeMelt melt_;
    Canvas layer_;
    KindCards cards_;
};

}  // namespace catui
