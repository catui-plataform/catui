// Cover of the profile page: an illustration, a custom image, or a pixel art gradient with a
// pattern. Generated at its final size and scrolled by whole pixels to stay sharp.
#pragma once
#include <memory>
#include <vector>

#include "gfx/canvas.hpp"
#include "ui/avatar.hpp"

namespace catui {

class App;

const std::vector<Named>& profile_banners();
constexpr int kOwnBanner = -1;
Image banner_picture(const Image& photo);  // Crops the center to a cover, up to 960 pixels wide.

class BannerView {
public:
    // own is used for kOwnBanner. still disables the scrolling.
    void draw(App& app, Canvas& c, const Rect& r, int banner, float alpha = 1, const Image* own = nullptr, bool still = false, int radius = -1);
    void forget() { banner_ = -2; }

private:
    static constexpr int kDrift = 12;
    int banner_ = -2;
    bool still_ = false;
    Image wide_, window_;
    std::shared_ptr<const Image> fine_;  // Only for images, gradients are pixel art.
};

}  // namespace catui
