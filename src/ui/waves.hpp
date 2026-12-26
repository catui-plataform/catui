// Default background of the screens (backdrop_of): slow waves in the colors of the theme, in pixel
// art, with every gradient dithered. The light of the focus is part of the same dithering, so it
// brightens the crests around it.
#pragma once
#include "gfx/canvas.hpp"

namespace catui {

struct Theme;
class App;

struct WaveLight {
    Color color = 0;
    float x = 0, y = 0;  // In canvas pixels.
    float amount = 0;
    double seen = -1e9;  // App::time of the last frame it was set. It fades out after that.
};

// zoom scales the waves, for previews. time is in seconds at the normal speed.
void draw_waves(Image& out, int w, int h, int cell, float zoom, const Theme& th, double time, const WaveLight& light);
Backdrop wave_backdrop(App& app);

}  // namespace catui
