// Games side by side, for the library (LibraryMode) and its preview in the settings. In the accordion the
// focused game opens to show its banner and the others are strips. In the horizontal mode they are square
// covers over the colors of the focused game. It only draws the pictures, the text belongs to the screen.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/tiles.hpp"

namespace catui {

// A small landscape that stands for the picture of a game, each with its color.
Image placeholder(int which, int w, int h);

class CoverRow {
public:
    explicit CoverRow(LibraryMode mode) : mode_(mode) {}
    // games: indexes in the library, or negative for a drawing instead of a game (placeholder). No animation.
    void show(std::vector<int> games, int at);
    void focus(int to);  // Goes the short way around.
    bool step(int way);  // Returns false at an end.
    int at() const { return games_.empty() ? 0 : wrapped(to_); }
    // Follows a finger. Returns true when another game gets the focus.
    bool drag(float pixels);
    void update(double dt);
    void forget() { items_.clear(); }  // The pictures changed.
    bool rests() const { return pos_ == float(to_); }
    float open() const;  // How much of the focused game is open, from 0 to 1.
    // seen: visible area, the row fades at its sides. band: height of the focused game, inside seen.
    // gone: closing animation, from 0 to 1. pick is called for a game that is clicked.
    void draw(App& app, Canvas& c, const Rect& seen, const Rect& band, float gone = 0, const std::function<void(App&, int)>& pick = nullptr) {
        draw_row(app, c, seen, band, gone, pick), draw_focused(app, c, gone);
    }
    // The same in two parts. Once it rests the first one is always the same (see `still`), and can be kept.
    void draw_row(App& app, Canvas& c, const Rect& seen, const Rect& band, float gone, const std::function<void(App&, int)>& pick);
    void draw_focused(App& app, Canvas& c, float gone);
    bool still_row() const { return rests() && !animated_; }
    // The art of the focused game for the whole window, or its cover out of focus if it has none. w, h: size of
    // the canvas. Valid until the next call.
    Backdrop scene(App& app, int w, int h);
    bool scene_rests() const { return scene_t_ >= kSceneFade; }
    Rect place() const { return place_; }  // Of the focused game, as last drawn.
    Rect opened() const { return {place_.cx() - open_w_ / 2, place_.cy() - open_h_ / 2, open_w_, open_h_}; }  // Once it stops.
    static constexpr int kRound = 6;
    static constexpr Crop kBannerCrop{1, 0, -0.4f};

private:
    static constexpr float kSceneFade = 0.4f;
    struct Item {
        // Low resolution copies, see Canvas::fine. art: the whole cover, to cut it in the shape of a card that is opening.
        Image cover, art, wide;
        bool fine = false, banner = false;  // What they were made from.
        Rect made;
        float came = 1;  // How much of the banner came in, if the card was already open when it was read.
    };
    bool loops() const { return games_.size() >= 9; }  // With fewer there would be gaps, or the same one twice.
    int wrapped(int i) const { return (i % int(games_.size()) + int(games_.size())) % int(games_.size()); }
    bool floats() const { return mode_ == LibraryMode::Horizontal; }  // The picture of the focused one is never still.
    // after: it's at the right of the focused one.
    void draw_item(App& app, Canvas& c, int game, const Rect& r, float open, bool after, float alpha);
    void draw_opening(App& app, Canvas& c, int game, Item& item, const std::shared_ptr<const Image>& fine, const Rect& r, float open, bool after, float alpha);
    LibraryMode mode_;
    std::vector<int> games_;
    std::map<int, Item> items_;
    std::map<std::string, Showing> moving_;
    int to_ = 0;  // Not wrapped, so it knows the way.
    float pos_ = 0, held_ = 0, pitch_ = 1, since_ = 1;
    Rect place_, shut_;
    int open_w_ = 0, open_h_ = 0;
    bool animated_ = false;  // A cover that moves was drawn.
    EdgeMelt melt_;
    // scene: small is the size of the canvas, fine the sharp one.
    Image small_, was_, mixed_;
    std::shared_ptr<const Image> fine_, sharp_;
    std::string scene_of_;
    uint64_t serial_ = uint64_t(1) << 41;  // Far from those of the wallpaper.
    float scene_t_ = 1;
};

}  // namespace catui
