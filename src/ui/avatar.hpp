// Profile picture in pixel art: a cat face or an icon over a patterned background, or a custom 32 x
// 32 image. Always drawn at an integer scale.
#pragma once
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "core/profiles.hpp"

namespace catui {

struct Named {
    const char *pt, *en;
};
struct Swatch {
    Color color;
    const char *pt, *en;
};
// The first avatar_cats() entries are cats, the rest are icons.
const std::vector<Named>& avatar_faces();
int avatar_cats();
const std::vector<Swatch>& avatar_furs();
const std::vector<Named>& avatar_marks();
const std::vector<Swatch>& avatar_colors();
const std::vector<Named>& avatar_backs();

constexpr int kPictureSide = 32;
Image pixel_picture(const Image& photo);  // Crops the center and scales it to kPictureSide.
// Loads avatar.png and caches it. Empty if there is none.
const Image& profile_picture(const Profile& p);
Image picture_from(const std::string& pixels);  // Raw RGB pixels, as sent over the network.
void forget_profile_pictures();

// Only the face, for places too small for the frame.
void draw_head(Canvas& c, int cx, int cy, const Avatar& a);
// picture is used if a.picture is set.
void draw_avatar(Canvas& c, const Rect& r, const Avatar& a, int radius, const Image* picture = nullptr, bool rim = true);
inline void draw_avatar(Canvas& c, const Rect& r, const Profile& p, int radius) { draw_avatar(c, r, p.avatar, radius, &profile_picture(p)); }

}  // namespace catui
