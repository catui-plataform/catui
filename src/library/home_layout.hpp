// Tiles on the home: pages of 9 x 3 cells, like the Godot version. Filled automatically with every
// game until the player changes something, then stored in home.json.
#pragma once
#include <optional>
#include <array>
#include <vector>

#include "core/profiles.hpp"
#include "core/tune.hpp"
#include "library/animated.hpp"
#include "library/library.hpp"

namespace catui {

struct Cells {
    int x = 0, y = 0, w = 1, h = 1;
    bool touches(const Cells& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
    bool holds(const Cells& o) const { return o.x >= x && o.y >= y && o.x + o.w <= x + w && o.y + o.h <= y + h; }
};

// Label of a tile. Minimal only shows the icon, Detailed adds the name (and progress bars for
// slideshows). Detailed needs at least two cells, otherwise it falls back to Minimal.
enum class Detail { Off, Minimal, Detailed };
inline Detail detail_shown(Detail d, int w) { return d == Detail::Detailed && w < 2 ? Detail::Minimal : d; }
inline int details_for(int w) { return w < 2 ? 2 : 3; }

// Record colors, from collection_discs.gd, with the two gradient colors of the sleeve. The black
// record uses the accent color, the clear one is translucent.
struct Vinyl {
    const char* id;
    uint32_t record, frame_a, frame_b;  // 0xrrggbb
};
inline constexpr Vinyl kVinyls[] = {
    {"black", 0x09090b, 0, 0},           {"blue", 0x1452eb, 0x009eff, 0x0a3ddb},  {"purple", 0x5c2bb8, 0x543dd1, 0x6b299e},
    {"pink", 0xf5459e, 0xff6bb8, 0xc72985}, {"red", 0xdb212b, 0xff5454, 0xa81224},  {"orange", 0xff801a, 0xffa83d, 0xeb5c0f},
    {"yellow", 0xffcf29, 0xffe65c, 0xf29e0d}, {"green", 0x24b861, 0x52e080, 0x0f854d}, {"white", 0xedf0f7, 0xdbe6ff, 0x99addb},
    {"clear", 0xb8d6ff, 0x94d1ff, 0x5c94f5},
};
inline constexpr int kVinylCount = int(std::size(kVinyls));

// A record in a collection. The cover defaults to the one of its first game.
struct Disc {
    std::string title;
    fs::path cover;
    int vinyl = 0;
    std::vector<fs::path> games;
    bool operator==(const Disc&) const = default;
};
// Collection of records (ui/shelf, ui/collection_edit). Its icon on the home is Tile::art, or the
// cover of the first record.
struct Collection {
    std::vector<Disc> discs;
    bool operator==(const Collection&) const = default;
};

// Games that are not on this device, from the home of another one (ui/account_sync). Their path is
// kElsewhere plus game_ref, until a game with that ref is in the library.
inline constexpr const char* kElsewhere = "catui:";
std::string game_ref(const Game& game);  // Like "snes/Super Catui World (USA)", the same on any device.
std::string game_ref(const fs::path& missing);  // Without a known system it's "?".
std::string missing_name(const fs::path& missing);
int find_game(const Library& library, fs::path& path);  // By path or ref, which becomes its path. Returns -1 if it's missing.

struct Tile {
    fs::path path;
    int game = -1;  // Index in the library, or -1 if it's missing or not a game.
    int page = 0;
    Cells at;
    fs::path art;  // Chosen image (library/art), empty for the default. Each tile has its own.
    Crop crop;
    std::string name;  // Name and image of a game that is missing. Empty if unknown.
    fs::path shown;
    // Casino: slot machine (ui/casino). Words: text (ui/words). Divider: a line. Achievements: ui/achievements_tile.
    enum class Kind { Game, Media, Collection, Casino, Words, Divider, Achievements } kind = Kind::Game;
    Media media;  // Files of a media tile (ui/media_edit). Empty when just created.
    Collection collection;
    std::string words;
    bool upright = false;  // Dividers only.
    Detail detail = Detail::Detailed;
    const fs::path& picture() const { return art.empty() ? shown : art; }  // While the game is missing.
    bool is_media() const { return kind == Kind::Media; }
    bool is_collection() const { return kind == Kind::Collection; }
    bool is_game() const { return kind == Kind::Game; }
    bool is_casino() const { return kind == Kind::Casino; }
    bool is_words() const { return kind == Kind::Words; }
    bool is_divider() const { return kind == Kind::Divider; }
    bool is_achievements() const { return kind == Kind::Achievements; }
    bool big() const { return is_collection() || is_casino(); }  // At least 2x2.
};

Json tile_json(const Tile& t);

class HomeLayout {
public:
    static constexpr int kColumns = 9, kRows = 3, kMinPages = 5, kMaxPages = 8;

    // page: layout of the profile page (page.json), a single page that starts empty.
    explicit HomeLayout(bool page = false) : page_(page) {}
    void load(const Library& library);
    void save() const;
    static fs::path file(bool page);  // home.json or page.json of the profile.
    static unsigned changes();  // Incremented when any of the two is saved.

    bool many() const { return !page_; }
    const std::vector<Tile>& tiles() const { return tiles_; }
    int pages() const;
    int at(int page, int x, int y) const;  // Returns -1 if the cell is empty.
    int find(const fs::path& game) const;

    // These return false if there is no room, without changing anything.
    bool put(const Library& library, int game, int page, int x, int y);
    bool put_media(const Media& media, int page, int x, int y);
    // Needs a free 2x2 area around the cell. Nothing else is moved.
    bool put_collection(const Collection& collection, int page, int x, int y);
    bool put_casino(int page, int x, int y);
    bool put_words(int page, int x, int y);
    bool put_divider(int page, int x, int y);
    bool put_achievements(int page, int x, int y);
    bool turn(int tile);  // Rotates a divider, keeping its length if possible.
    void set_words(int tile, const std::string& words) { tiles_[size_t(tile)].words = words; }
    void set_media(int tile, const Media& media) { tiles_[size_t(tile)].media = media; }
    void set_collection(int tile, const Collection& collection) { tiles_[size_t(tile)].collection = collection; }
    void set_detail(int tile, Detail d) { tiles_[size_t(tile)].detail = d; }
    void remove(int tile) { tiles_.erase(tiles_.begin() + tile), emptied_ = tiles_.empty(); }
    void set_art(int tile, const fs::path& art, const Crop& crop = {}) { tiles_[size_t(tile)].art = art, tiles_[size_t(tile)].crop = crop; }
    // Tiles in the way swap places or move to the nearest free space.
    bool move(int tile, int dx, int dy);
    bool to_page(int tile, int way);
    // Sizes a tile can have, and the place it would take with one of them in the free space around it. Nothing if it
    // doesn't fit. `before` is its position when editing started.
    std::vector<std::array<int, 2>> sizes(int tile) const;
    std::optional<Cells> fitting(int tile, std::array<int, 2> size, const std::vector<Tile>& before) const;
    bool resize_to(int tile, std::array<int, 2> size, const std::vector<Tile>& before);

private:
    bool place(int tile, const Cells& at);
    bool put_big(Tile t, int page, int x, int y);
    // Checks if the cells are inside the page and free, ignoring tile `but`.
    bool free(int page, const Cells& at, int but) const;
    bool nearest(int page, Cells& cells) const;
    std::vector<Tile> tiles_;
    bool page_;
    bool emptied_ = false;  // By the player. The home of a new profile is empty too.
};

// Extra data of the profile page: song, status text and its color, an id from tints() or empty for
// the theme color.
struct PageLook {
    static constexpr int kPhrase = 60;
    std::string phrase, color;
    Tune song;
    // The page came from the account like this, so it was already sent to the friends.
    bool sent = false;
    void load();
    void save() const;
};

}  // namespace catui
