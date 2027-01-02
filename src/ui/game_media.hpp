// Picker for the media of all games, used by media tiles, the wallpaper and collections. Shows the
// games that have media (GamePicker) and then the files of one of them (MediaGrid), starting with
// the iiDB gallery. Items that aren't downloaded yet are downloaded with the first Ok and selected
// with the second.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/game_picker.hpp"
#include "ui/media_grid.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {

class GameMedia {
public:
    // Label drawn on a file, see MediaGrid.
    using Mark = std::function<std::string(const std::filesystem::path&)>;
    enum class Went { Stay, Back, Chosen };
    // Returns false and shows an alert if no game has media. to_wear: only images that can be used
    // for a game (art_of), no videos.
    bool open(App& app, bool to_wear = false);
    bool typing() const { return page_ == Games && picker_.typing(); }
    Went act(App& app, Act a);
    const std::filesystem::path& chosen() const { return chosen_; }
    void marked() { grid_.marked(); }
    void update(App& app, double dt);
    // count: text next to the name of the game. margin: distance to the edge of the panel.
    void draw(App& app, Canvas& c, const Rect& r, const Mark& mark, const std::string& count = "", MediaGrid::Size size = MediaGrid::Large, int margin = 10);
    std::vector<Hint> hints(App& app, const char* choose) const;
    void keys_apart() { picker_.apart = true; }  // See GamePicker::apart.
    void draw_keys(App& app, Canvas& c) { if (page_ == Games) picker_.draw_keys(app, c); }

private:
    enum Page { Games, Files };
    void refresh(App& app);
    void show(App& app, int game);
    void fill(const Game& g);  // Updates files_ and offers_.
    const Game* shown(App& app) const;
    void draw_files(App& app, Canvas& c, const Rect& r, const Mark& mark, const std::string& count, MediaGrid::Size size, int margin);

    std::vector<std::filesystem::path> media_of(const Game& g) const;

    Page page_ = Games;
    bool to_wear_ = false;
    GamePicker picker_;
    int cell_ = 0;
    MediaGrid grid_;
    std::string name_;
    std::filesystem::path shown_;
    unsigned changes_ = ~0u;
    // Empty for iiDB items that aren't downloaded, see offers_.
    std::vector<std::filesystem::path> files_;
    // Same size as files_. Default for files that are not from the iiDB gallery.
    std::vector<Offer> offers_;
    unsigned art_ = ~0u;
    // Only for the current game, since a library may have thousands of files.
    std::vector<MediaShown> cells_;
    std::filesystem::path chosen_;
    Entrance in_;
    Tiles tiles_;
};

}  // namespace catui
