// Editors for collections (ui/shelf), based on home_collection_studio.gd. The record editor is
// drawn inside the shelf's panel and changes the title, cover, color and games of each record. The
// icon editor is a popup on the home. Changes are applied immediately.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "library/home_layout.hpp"
#include "ui/add_home.hpp"
#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/game_media.hpp"
#include "ui/game_picker.hpp"
#include "ui/media_grid.hpp"
#include "ui/shelf.hpp"
#include "ui/tiles.hpp"

namespace catui {

class CollectionEdit {
public:
    using Done = std::function<void(const Collection& collection)>;
    using SetIcon = std::function<void(const std::filesystem::path& art)>;
    // disc is the selected record, or -1 to create one. panel is the shelf's panel.
    void open(App& app, const Collection& collection, int disc, const Rect& panel, Done done);
    // w and h are the size of the tile in cells.
    void open_icon(App& app, const Collection& collection, const std::filesystem::path& art, int w, int h, SetIcon set_icon);
    bool typing() const { return open_ && (page_ == Name || (page_ == Pick && picker_.typing()) || (page_ == FromGames && games_.typing())); }
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    int disc() const { return disc_; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c, int hints_right, int hints_bottom);

private:
    enum Row { Discs, Title, Cover, Vinyl, Games, Remove, kRows };
    enum Page { Rows, List, Pick, Pictures, FromGames, Name };
    enum For { ForIcon, ForCover };
    void changed(App& app);
    std::string value(App& app, Row row) const;
    Disc& now() { return collection_.discs[size_t(disc_)]; }
    const Disc& now() const { return collection_.discs[size_t(disc_)]; }
    int count() const { return int(now().games.size()); }
    // Index in the library, or -1 if it's missing.
    int game_of(App& app, const std::filesystem::path& path) const;
    int in_it(const std::filesystem::path& path) const;  // Position in the record, or -1.
    void choose(App& app, int disc);
    void add_disc(App& app);
    // Restarts the animation of the record leaving its sleeve.
    void slide_out() { record_since_ = 0, spin_speed_ = 9; }

    void act_list(App& app, Act a);
    void act_pick(App& app, Act a);
    void act_name(App& app, Act a);
    void act_pictures(App& app, Act a);
    void act_from_games(App& app, Act a);
    bool in_panel(App& app) const;
    Rect body_of(App& app) const;
    static int need(int w);
    Rect pages_of(App& app) const;
    void draw_icon_stage(App& app, Canvas& c, const Rect& stage);
    const std::filesystem::path& worn() const { return for_ == ForIcon ? icon_ : now().cover; }
    void open_pictures(App& app, For what);
    void open_name(App& app, bool fresh);  // fresh: new record, so start with an empty title.
    void wear(App& app, const std::filesystem::path& art);
    void open_pick(App& app);
    void remove(App& app, int i);
    void move(App& app, int way);

    void draw_stage(App& app, Canvas& c, const Rect& r);
    void draw_rows(App& app, Canvas& c, const Rect& r);
    void draw_strip(App& app, Canvas& c, const Rect& at);
    void draw_list(App& app, Canvas& c, const Rect& r);
    void draw_pictures(App& app, Canvas& c, const Rect& r);

    Collection collection_;
    Done done_;
    SetIcon set_icon_;
    std::filesystem::path icon_;
    // Default image first, then the current one, then those of its games.
    std::vector<std::filesystem::path> pictures_;
    For for_ = ForIcon;
    int cells_w_ = 2, cells_h_ = 2;
    Rect panel_;
    KindCards kinds_;
    TextEntry name_;
    int disc_ = 0, row_ = 0, way_ = 1;
    bool open_ = false, waiting_file_ = false, removing_ = false;
    float out_ = 0, focus_ = 0, since_ = 1e9f, held_ = 0, name_since_ = 9, strip_ = 0;
    float record_since_ = 9, spin_ = 0, spin_speed_ = 1;
    Entrance rows_in_, page_in_;
    Tiles tiles_;
    Sleeves sleeves_;
    Canvas layer_;

    Page page_ = Rows;
    int pick_ = 0;
    MediaGrid grid_;
    struct Glide {
        float dx = 0, dy = 0;  // Offset from its final position.
        float pop = 1e9f;
    };
    std::vector<Glide> at_;
    GamePicker picker_;
    GameMedia games_;
};

}  // namespace catui
