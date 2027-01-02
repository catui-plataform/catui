// Searchable list of games, used everywhere a game has to be chosen. Follows changes in the library
// and keeps the focus on the same game.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {

class GamePicker {
public:
    using Only = std::function<bool(const Game&)>;  // Filters the list. Empty to show all games.
    // Text drawn next to a game, may be empty.
    using Mark = std::function<std::string(const Game&)>;
    enum class Went { Stay, Back, Chosen };
    void open(App& app, Only only = {});
    void refresh(App& app);  // Called automatically when the library changes.
    void enter() { in_ = {}; }  // Restarts the opening animation, keeping the state.
    // True if the filter leaves no games, regardless of the search.
    bool empty() const { return games_.empty(); }
    int chosen() const;  // Index in the library, or -1.
    void marked() { put_ = 0; }
    bool typing() const { return search_.focused; }
    bool on_screen(const App& app) const { return search_.on_screen(app); }
    Went act(App& app, Act a);
    void update(App& app, double dt);
    std::vector<Hint> hints(App& app, const char* choose) const;
    // For a page where the on-screen keyboard has no room: it goes in a popup over everything (draw_keys).
    bool apart = false;
    void draw_keys(App& app, Canvas& c);
    // margin: distance to the edge of the panel.
    void draw(App& app, Canvas& c, const Rect& r, const Mark& mark = {}, int margin = 10);

private:
    void filter();

    Only only_;
    SearchField search_;
    std::vector<int> games_, found_;
    std::vector<std::string> keys_;  // Normalized names of games_, used for searching.
    std::filesystem::path focused_;
    unsigned changes_ = 0;
    int pick_ = 0;
    float scroll_ = 0, lit_ = 0, held_ = 0, put_ = 1e9f;
    ListRoll roll_;
    std::vector<float> near_;
    Rect rows_;
    Entrance in_;
    Tiles tiles_;
    EdgeMelt melt_;
    float keys_out_ = 0;
    Canvas keys_layer_;
};

}  // namespace catui
