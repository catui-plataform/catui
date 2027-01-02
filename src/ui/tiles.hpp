// Drawing code shared by the screens that show games: background, tiles, and the launch animation.
#pragma once
#include <map>
#include <tuple>

#include "library/home_layout.hpp"
#include "ui/entrance.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Background and main panel, lit by the color of the focused game. Cached.
class Room {
public:
    void update(App& app, const Game* chosen, double dt);
    // x is the position of the light over a wallpaper. Without one, the light is in the waves.
    Still::Key key(App& app, const Canvas& c, const Rect& panel, int x) const;
    // paneled: false if the screen draws its own panels.
    void draw(App& app, Canvas& c, const Rect& panel, int x, Entrance& entrance, bool paneled = true);
    // Puts the light in the waves, around `focus`.
    void light_waves(App& app, const Rect& focus, const Entrance& entrance) const;
    float amount = 1;  // Of light, from 0 to 1.

private:
    Color light() const { return 0xff000000u | uint32_t(light_[0]) | uint32_t(light_[1]) << 8 | uint32_t(light_[2]) << 16; }
    float strength(const App& app, const Entrance& entrance) const;
    float light_[3] = {-1};
    Still back_;
};

// State of a media tile. Holds the current and the previous slide.
struct MediaShown {
    Showing slide[2];
    // so ArtBook can't drop them while a popup covers the tile
    struct Held {
        fs::path file;
        std::shared_ptr<const Image> image;
    } held[2];
    // File we last looked up, and the game it belongs to, or -1 if it's one of the player's own
    // files.
    fs::path owner_of;
    int owner = -1;
};

class Tiles {
public:
    static constexpr int kRim = 8;  // Padding for the shadow.
    static constexpr int kNoMark = -2;  // draw_detail: no image yet, like in an empty collection.
    void clear() { art_.clear(); }
    // game: index in the library, or -1 if its file is missing. near: focus animation, from 0 to 1.
    // art: chosen image, empty for the default. crop: visible part of the image.
    void draw(App& app, Canvas& c, int game, const std::string& name, const Rect& r, int radius, float near, const fs::path& art = {}, const Crop& crop = {});
    // Makes the images `draw` and `draw_detail` will need, without waiting for them.
    static void prepare(App& app, int game, const Rect& r, const fs::path& art, const Crop& crop);
    void draw_empty(App& app, Canvas& c, const Rect& r, int radius);
    // Draws an image, animation or slideshow. Shows a loading ring while it's being prepared, or a
    // play icon if it can't be played.
    void draw_media(App& app, Canvas& c, MediaShown& s, const Media& m, const Rect& r, int radius, float near, Detail detail = Detail::Off);
    // Draws the label of a tile. game selects the icon: the image used in the library, -1 for the
    // player's own files, or kNoMark. art replaces it. For slideshows, n is the number of files, k
    // the current one and gone its progress. Falls back to Minimal or nothing if the tile is too
    // small. picture is the image of `art` when it isn't a file.
    void draw_detail(App& app, Canvas& c, const Rect& r, int radius, Detail d, int game, const std::string& name, int n = 1, int k = 0, float gone = 0,
                     const fs::path& art = {}, const std::shared_ptr<const Image>& picture = nullptr);
    // Image received from a friend, already with the shape of the tile. mark identifies it. clear:
    // it has transparency.
    void draw_received(App& app, Canvas& c, const std::string& mark, const std::shared_ptr<const Image>& image, bool clear, const Rect& r, int radius);
    // A frame of an animation received from a friend. small: the same at the size of r.
    void draw_moving(App& app, Canvas& c, const std::shared_ptr<const Image>& frame, const Image& small, const Rect& r, int radius);

private:
    template <class Make>
    const Image& kept(App& app, int what, const Rect& r, int round, Make make, const std::string& art = {});
    // Draws images with transparency without a frame. They are blended into the canvas instead of
    // using a fine image, because the glass and blur effects can't see through fine images.
    void draw_bare(App& app, Canvas& c, int game, const fs::path& art, const Image& image, const Rect& r, float near);
    std::map<std::tuple<int, int, int, int, std::string>, Image> art_;
    bool dark_ = true;
    int look_ = 0;
    unsigned arrived_ = 0;
    // Animated images currently in use. bare_ has the ones with transparency.
    std::map<std::string, Showing> moving_, bare_;
};
// Current frame of an animated image, stored in `kept`. Returns nullptr if it's a still image or
// the frames aren't ready, in which case the first frame should be used.
std::shared_ptr<const Image> moving_frame(App& app, std::map<std::string, Showing>& kept, const fs::path& art);
bool moves(const fs::path& file);
// What is shown while the picture of a game is read (ArtBook::awaits).
Color quiet_color(const Theme& t);
// Image for a game, scaled to fill the area: the chosen one, the default one, the cover, or a cat
// in the color of the console.
Image game_picture(App& app, int game, const std::string& name, int w, int h, const fs::path& art = {}, const Crop& crop = {});
void draw_divider(App& app, Canvas& c, const Rect& r, bool upright);
const char* detail_name(Detail d);
// Zoom and floating motion of a focused tile.
void tile_float(App& app, const Rect& r, float near, float& zoom, float& dx, float& dy);
const Image& logo_placeholder();
void come_closer(std::vector<float>& near, int focus, double dt);
bool only_focus_moves(const std::vector<float>& near, int focus);

void draw_no_games(App& app, Canvas& c, const Rect& panel);

// Launch animation, based on play_game_launch_juice: the image of the game flies to the center of
// the screen, where the loading screen takes over.
class Launching {
public:
    // from: position and corner radius on the screen. art: chosen image. Shows an alert if the game
    // can't be started.
    void start(App& app, const Game* game, const Rect& from, int radius, const fs::path& art = {}, const Crop& crop = {});
    // Skips the animation, for places without a suitable image.
    // sure: closes the game that is open without asking (SwitchGame).
    static void go(App& app, const Game* game, bool sure = false);
    void update(App& app, double dt);
    bool running() const { return time_ >= 0; }
    float time() const { return float(time_); }
    // Call it after drawing the screen, since it keeps a copy for the loading screen.
    void draw(App& app, Canvas& c) const;

private:
    Rect now(float& scale) const;
    double time_ = -1;
    Game game_;
    Image picture_;
    std::shared_ptr<const Image> fine_;
    Crop crop_;
    Rect from_, to_;
    int radius_ = 0;
    mutable Canvas::Kept under_;
    // The loading screen already took the image, but this screen draws one more frame.
    bool handed_ = false;
};

// Loading card, based on game_load.gd. The logo fills up from the left with the progress. It's
// shown by the loading screen first and then on top of the game (`Play`).
class LoadCard {
public:
    // handed: the image of the game was animated here, so skip the opening animation.
    // picture is used if the game has no logo.
    LoadCard(App& app, const Game& game, bool handed, const fs::path& picture = {});
    // progress goes from 0 to 1 and is smoothed.
    void update(double dt, float progress, float speed = 10);
    // out is the closing animation, from 0 to 1.
    void draw(App& app, Canvas& c, const std::string& status, float out) const;
    static Rect logo_box(const Canvas& c);

private:
    Image logo_, ghost_;  // ghost_ is the part that hasn't been filled yet.
    std::shared_ptr<const Image> fine_logo_, fine_ghost_;
    mutable Canvas layer_;
    float shown_ = 0.04f, time_ = 0;
    bool handed_;
};
// loaded is the time the card has been visible.
std::unique_ptr<Screen> make_play(App& app, const Game& game, std::unique_ptr<Session> session, LoadCard card, const std::string& back_to, double loaded);

}  // namespace catui
