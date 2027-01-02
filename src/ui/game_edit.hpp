// Game editor popup for the home and the library, based on game_settings_panel.gd. Changes the
// images, logo, sounds and core of a game, its label on a tile, and the iiDB match (GameSearch).
// Images are picked from a gallery with the iiDB items first, including those that still have to be
// downloaded, and can be cropped. The preview on the left is the tile, or the picture being chosen in the shape of its place.
#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/game_search.hpp"
#include "ui/media_grid.hpp"
#include "ui/tiles.hpp"

namespace catui {

struct Game;

class GameEdit {
public:
    using SetTile = std::function<void(const std::filesystem::path&, const Crop&)>;
    using SetDetail = std::function<void(Detail)>;
    // game: index in the library, or -1 if the file is missing. w and h: size of the tile in cells.
    // set_tile: receives the image chosen for the tile, only when opened from the home. set_detail:
    // changes the label of the tile.
    void open(App& app, int game, const std::filesystem::path& path, const std::string& name, int w, int h, SetTile set_tile = {},
              const std::filesystem::path& tile_art = {}, const Crop& tile_crop = {}, Detail detail = Detail::Off, SetDetail set_detail = {});
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const { return open_ && searching_ && search_.typing(); }
    // Returns true once after an image was changed.
    bool take_changed() { return std::exchange(changed_, false); }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

    // Where an image is used: the tile, the library, the loading screen, the dock or Discord.
    // Discord only accepts images with a public URL.
    enum Wear { kTile, kLibrary, kLogo, kDock, kDiscord };
    struct Row {
        std::string pt, en, value;
        const char* const* icon = nullptr;
        bool soon = false;
        int gallery = -1;  // Wear value of the gallery to open.
        uint32_t tag = 0;  // Draws the value as a tag in this color.
        bool runner = false;
        bool detail = false;
        int sound = -1;  // SoundPlace of the list to open.
        bool iidb = false;
        bool off = false;  // Disabled. Ok explains what is missing.
        bool cloud = false, sync = false;
        enum class Earns { None, On, Encore, Unofficial, Sets } earns = Earns::None;  // of AchievementRules
        bool picture() const { return gallery >= 0; }
        bool half() const { return gallery >= 0 || sound >= 0; }  // Shares its line with the next one.
        bool opens() const { return iidb || earns == Earns::Sets; }
    };
    struct Tab {
        const char *pt, *en;
        const char* const* icon;
        std::vector<Row> rows;
    };

private:
    void draw_inside(App& app, Canvas& c, const Rect& r);
    void draw_stage(App& app, Canvas& c, const Rect& r);
    void draw_tabs(App& app, Canvas& c, const Rect& r);
    void draw_rows(App& app, Canvas& c, const Rect& r);
    void draw_light(App& app, Canvas& c, const Rect& r, int edge);
    Still::Key rest_key(App& app, const Canvas& c) const;
    void draw_row(App& app, Canvas& c, const Row& row, const Rect& at, bool on);
    void draw_header(App& app, Canvas& c, const Rect& r, const char* title, const char* about, bool import = false);
    bool footless(const App& app) const;
    int shown_wear() const;  // The place in the preview.
    void step_row(App& app, int dx, int dy);
    // Positions in the list, from its top left corner.
    std::vector<Rect> places(int w, int h) const;
    void draw_gallery(App& app, Canvas& c, const Rect& r);
    // want: aspect ratio of the area.
    void draw_adjust(App& app, Canvas& c, const Rect& r, float want);
    void draw_zoom(App& app, Canvas& c, const Rect& r);
    void start_adjust(App& app, int wear);
    void leave_adjust(App& app, bool kept);
    void draw_leaving(App& app, Canvas& c);
    void draw_shot(App& app, Canvas& c);
    void set_crop(App& app, const Crop& crop);
    void open_gallery(App& app, int wear);
    void turn(App& app, int tab);
    void next_runner(App& app, int way);
    void next_detail(App& app, int way);
    void turn_cloud(App& app);
    void sync_save(App& app);
    void name_sync(App& app);
    void turn_earns(App& app, Row::Earns what);
    void name_sets(App& app);
    void open_sounds(App& app, int place);
    void draw_sounds(App& app, Canvas& c, const Rect& r);
    void choose_cell(App& app);
    bool asking_ffmpeg_ = false;  // A GIF was selected without ffmpeg, so show the install page.
    void fill_sounds(App& app);
    void choose_sound(App& app, int k);
    void take_sound(App& app, const std::filesystem::path& file);
    void name_sounds(App& app);
    void draw_search(App& app, Canvas& c, const Rect& r);
    void name_iidb(App& app);
    void identified(App& app);
    void arrived(App& app);
    void wear(App& app, const std::filesystem::path& art);
    void take_file(App& app, const std::filesystem::path& file);
    std::filesystem::path worn(App& app, int wear) const;
    std::filesystem::path shown(App& app, int wear) const;  // The same, or the default one if none was chosen.
    Crop worn_crop(App& app, int wear) const;
    void put(App& app, Canvas& c, const std::filesystem::path& art, const Rect& at, int round, const Crop& crop = {});
    void put_logo(App& app, Canvas& c, const std::filesystem::path& logo, const Rect& at);

    static std::vector<Row> about(const Game* g, const std::filesystem::path& path, const std::string& core);
    std::vector<Tab> tabs_;
    int game_ = -1, cells_w_ = 1, cells_h_ = 1, tab_ = 0, row_ = 0;
    std::filesystem::path path_, tile_art_;
    Crop tile_crop_;
    std::string name_;
    SetTile set_tile_;
    SetDetail set_detail_;
    Detail detail_ = Detail::Off;
    bool broken_ = false, open_ = false, changed_ = false;
    int behind_ = 0;  // Incremented when something behind the popup changes, so it's blurred again.
    float out_ = 0;
    Entrance rows_in_;
    float choice_since_ = 1e9f;
    int choice_way_ = 1, runners_ = 0;
    float held_ = 0;
    int held_at_ = -1;
    float mark_ = 0;
    std::array<float, 4> focus_{};  // Animated place of the focus in the list.
    int focus_tab_ = -1, places_tab_ = -1;
    std::vector<Rect> places_;
    float list_scroll_ = 0;  // In rows, like list_most_.
    ListRoll list_roll_;
    int list_high_ = 1, list_step_ = 1;
    float list_most_ = 0;
    EdgeMelt melt_;
    int choosing_sound_ = -1;
    // Sound list. Empty files stand for the default, kSilence for none, and id is set for items
    // that aren't downloaded.
    struct Pick {
        std::filesystem::path file;
        int64_t id = 0;
        bool import = false;
        std::string name;
        int seconds = 0;
        const char* const* icon = nullptr;
    };
    int sounds_ = -1, sound_at_ = 0, heard_ = -1, touched_sound_ = -1;
    std::vector<Pick> picks_;
    float sound_lit_ = 0, sound_scroll_ = 0;
    ListRoll sound_roll_;
    int sounds_shown_ = 1;
    Entrance sounds_in_;
    GameSearch search_;
    bool searching_ = false;
    bool asked_sets_ = false;  // Since it opened.
    bool syncing_ = false;
    int64_t said_ = -1;  // iiDB id being applied, 0 to detect it again, or -1 if there is none.
    std::map<std::string, Showing> moving_;
    // iiDB item being downloaded. It's focused when done, and Ok selects it.
    int64_t waiting_id_ = 0;
    unsigned art_seen_ = 0;

    int gallery_ = -1, pick_ = 0;
    // The generated cover, then iiDB items in gallery order, then everything else.
    std::vector<Offer> cells_;
    void fill_gallery(App& app);
    int gallery_count() const { return int(cells_.size()); }
    const Offer* offer_at(int i) const { return i >= 0 && i < int(cells_.size()) && cells_[size_t(i)].id && cells_[size_t(i)].file.empty() ? &cells_[size_t(i)] : nullptr; }
    std::filesystem::path cell_file(int i) const { return i >= 0 && i < int(cells_.size()) ? cells_[size_t(i)].file : std::filesystem::path(); }
    std::vector<std::filesystem::path> discord_;
    bool imports() const { return gallery_ != kDiscord; }
    bool waiting_file_ = false;
    MediaGrid grid_;
    Tiles tiles_;
    // Wear value being cropped, or -1.
    int adjust_ = -1;
    Crop crop_, crop_before_;
    // One finger moves the frame and two also resize it, from where it was when they landed.
    struct Grip {
        size_t fingers = 0;
        bool holds = false;  // The first one landed on the picture.
        float x = 0, y = 0, apart = 0;  // In canvas pixels: the middle of the fingers and the distance between them.
        Crop crop;
    } grip_;
    void grip(App& app);
    float base_w_ = 1, base_h_ = 1;  // Size of the frame without zoom, relative to the picture.
    Entrance adjust_in_;
    struct Shot {
        float time = -1;
        bool kept = false;
        Rect all, part;
        int round = 0;
        Image small, cut, veil, flash;
        std::shared_ptr<const Image> fine;
        Crop framed;
    };
    Shot seen_, shot_;
    // Point into small_. Copied when the animation starts.
    const Image *seen_small_ = nullptr, *seen_veil_ = nullptr;
    Rect tile_at_;
    int tile_round_ = 0;
    std::map<std::tuple<std::string, int, int>, Image> small_;
    unsigned small_arrived_ = 0;
    void fresh_small(App& app);

    Tiles preview_;
    Canvas layer_, light_;
    Still rest_;
    Spots::Kept rest_spots_;
    bool slides_ = false;  // A text of the focused row doesn't fit, so it scrolls.
};

}  // namespace catui
