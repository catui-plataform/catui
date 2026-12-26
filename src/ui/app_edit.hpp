// Editor popup of another app of the device: its picture and logo, picked from the iiDB gallery,
// which app of iiDB it is, and its page in the system. A smaller GameEdit, for something that isn't
// a game.
#pragma once
#include <string>
#include <vector>

#include "ui/app_tile.hpp"
#include "ui/game_search.hpp"
#include "ui/media_grid.hpp"

namespace catui {

class AppEdit {
public:
    void open(App& app, const launcher::DeviceApp& one);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const { return open_ && page_ == Search && search_.typing(); }
    bool take_changed() { return std::exchange(changed_, false); }  // Returns true once after its art changed.
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Page { Rows, Gallery, Search };
    enum Row { Picture, Logo, Match, Details, kRows };
    // The first cells aren't from iiDB: automatic and the picture of the app, or no logo.
    int firsts() const { return logos_ ? 1 : 2; }
    int count() const { return firsts() + int(offers_.size()); }
    void open_gallery(App& app, bool logos);
    void fill(App& app);
    void refresh(App& app);  // Something arrived from iiDB.
    void choose(App& app);
    fs::path file_at(int i) const;
    fs::path worn(App& app) const;
    bool looks(const App& app) const { return !app.settings.iidb_key.empty(); }
    std::string value(App& app, int row) const;
    void draw_rows(App& app, Canvas& c, const Rect& r);
    void draw_about(App& app, Canvas& c, const Rect& r, int side);
    void draw_gallery(App& app, Canvas& c, const Rect& r);

    launcher::DeviceApp one_;
    Game game_;
    AppTile tile_;
    Image own_small_;  // Low resolution copy of the picture of the app.
    Page page_ = Rows;
    bool open_ = false, changed_ = false, logos_ = false;
    int row_ = 0, pick_ = 0;
    float out_ = 0, focus_ = 0, held_ = 0;
    std::vector<Offer> offers_;
    std::vector<MediaShown> cells_;
    int64_t waiting_ = 0;  // iiDB item being downloaded.
    int64_t said_ = -1;  // iiDB id being applied, 0 to detect it again, or -1 if there is none.
    unsigned art_ = 0, found_ = 0, arrived_ = 0;
    GameSearch search_;
    MediaGrid grid_;
    Tiles tiles_;
    Entrance rows_in_, gallery_in_;
    Canvas layer_;
};

}  // namespace catui
