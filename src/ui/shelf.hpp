// Opened collection, based on home_collection_shelf.gd. Shows the records in a row, plus an empty
// one to add more. Opening a record shows its games next to it, and choosing one starts it
// (Launching). Edit opens the editor of the record (CollectionEdit). Only the lighting on a
// spinning record is animated, which is enough to make it look like it's rotating.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "library/home_layout.hpp"
#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Cached images of the records. Cleared when images finish loading or the look changes.
class Sleeves {
public:
    struct Sleeve {
        Image small, dark, mirror;  // Normal, darkened and reflected versions.
        fs::path art;  // Path of a custom cover, drawn as a fine image.
        std::shared_ptr<const Image> fine;
        bool empty = false;
    };
    // Falls back to the image of the first game.
    const Sleeve& disc(App& app, const Disc& disc, int edge);
    const Sleeve& game(App& app, int game, int edge);
    const Image& record(App& app, const Disc& disc, int radius);
    const Image& record_mirror(App& app, const Disc& disc, int radius);
    void clear() { kept_.clear(), records_.clear(); }

private:
    Sleeve& make(App& app, const std::string& key, int game, const fs::path& art, int edge);
    std::map<std::string, Sleeve> kept_;
    std::map<std::string, Image> records_;
    unsigned arrived_ = 0;
    int look_ = -1;
    void fresh(App& app);
};

// The black record uses the accent colors.
Color vinyl_frame(App& app, int vinyl, bool second);
// tint darkens it, alpha is its opacity.
void draw_sleeve(App& app, Canvas& c, const Sleeves::Sleeve& s, int vinyl, const Rect& r, float alpha, float tint, bool fine);
void draw_new_sleeve(App& app, Canvas& c, const Rect& r, float alpha);
void draw_turning(Canvas& c, const Image& record, int cx, int cy, float spin, float alpha);

class Shelf {
public:
    using Play = std::function<void(int game, const Rect& cover)>;
    using Edit = std::function<void(int disc)>;  // Index of the record, or -1 for a new one.
    // disc is the initial record. back skips the animation when returning from the editor.
    void open(App& app, const Collection& collection, Play play, Edit edit, int disc = 0, bool back = false);
    // Closes it immediately, because a game is starting.
    void dismiss() { open_ = false, out_ = 0; }
    // Hides everything except the background, while the editor is open in the same panel.
    void aside() { aside_ = true; }
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    // panel is the home's panel.
    void draw(App& app, Canvas& c, const Rect& panel, int hints_right, int hints_bottom);

private:
    struct Spring {  // Spring animation with a slight overshoot.
        float at = 0, speed = 0;
        void step(float to, float dt);
    };
    struct Tween {  // Animation with a fixed duration and easing curve.
        float from = 0, to = 0, time = 0, length = 1, delay = 0;
        int curve = 0;
        void go(float target, float seconds, float after, int how);
        void step(float dt) { time += dt; }
        float now() const;
    };
    std::vector<Hint> hints() const;
    void step(App& app, int way);
    void activate(App& app);
    void punch(float strength);
    void open_album(App& app);
    void close_album(App& app);
    int discs() const { return int(collection_.discs.size()); }
    const std::vector<int>& games() const { return games_[size_t(hero_)]; }

    Collection collection_;
    // Library indexes of the games in each record. Missing games are left out.
    std::vector<std::vector<int>> games_;
    Rect cover_;  // Position of the focused cover, for the launch animation.
    Play play_;
    Edit edit_;
    bool open_ = false, album_ = false, aside_ = false;
    int disc_ = 0, game_ = 0, hero_ = -1;  // hero_ is the open record, or -1.
    float out_ = 0, time_ = 0;
    Spring disc_row_, game_row_;
    Tween album_t_, vinyl_t_, games_t_;
    float spin_ = 0, spin_speed_ = 0, punch_ = 0, punch_since_ = 9, shine_since_ = 9, logo_since_ = 9;
    float playing_ = -1;  // Time since a game was chosen. It starts after the animation.
    Sleeves sleeves_;
    float label_since_ = 9;
    int label_was_ = -1;
    Canvas labels_;  // Drawn separately, so they can be scaled and faded.
    struct Logo {
        fs::path path;
        std::shared_ptr<const Image> image;
        Image small;
    };
    std::map<int, Logo> logos_;
};

}  // namespace catui
