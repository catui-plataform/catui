// Profile page of a friend, inside the player page: their cover, cat, phrase and level, and the
// tiles they arranged. Drawn from what the server sent (core/shared_page), and only for display.
#pragma once
#include <map>
#include <memory>
#include <string>

#include "gfx/blocks.hpp"
#include "ui/banner.hpp"
#include "ui/profile_edit.hpp"
#include "ui/tiles.hpp"

namespace catui {

class FriendPage {
public:
    void open() { since_ = 0; }
    void update(double dt) { since_ += float(dt); }
    // Returns the cover, for what is drawn over it.
    Rect draw(App& app, Canvas& c, const Rect& r, const Friend& f);

private:
    void draw_head(App& app, Canvas& c, const Rect& cover, const Friend& f, const SharedPage* page);
    void draw_tile(App& app, Canvas& c, const SharedPage& page, const SharedTile& t, const Rect& r, int radius);
    std::shared_ptr<const Image> image(const SharedPage& page, const std::string& mark);
    std::string of_;  // Address and hash of the page the images belong to.
    std::map<std::string, std::shared_ptr<const Image>> images_;
    // Animations of the page, by hash. small: the frame at the size of its tile.
    struct Playing {
        Film film;
        std::shared_ptr<const Image> frame;
        Image small;
    };
    std::map<std::string, Playing> films_;
    Playing* playing(App& app, const SharedPage& page, const SharedTile& t, const Rect& r);
    BannerView cover_;
    bool own_cover_ = false;
    PageColor color_;
    Tiles tiles_;
    Canvas layer_;
    float since_ = 9;
};

}  // namespace catui
