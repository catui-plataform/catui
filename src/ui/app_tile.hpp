// Tile of another app of the device: the art chosen by the player, the one of iiDB, or the picture
// of the app itself.
#pragma once
#include <memory>

#include "core/launcher.hpp"
#include "ui/app.hpp"

namespace catui {

class AppTile {
public:
    void forget() { w_ = 0; }  // Its art changed.
    void draw(App& app, Canvas& c, const launcher::DeviceApp& one, const Rect& r, int radius, float near);

private:
    bool wear(App& app, const launcher::DeviceApp& one, const Rect& r);  // Returns false while the pictures are being read.
    // The low resolution copies are for the canvas.
    std::shared_ptr<const Image> back_, front_;
    Image back_small_, front_small_;
    bool clear_ = false;  // The background has transparent parts.
    bool named_ = true;  // The name isn't in the pictures.
    int w_ = 0, h_ = 0;
};

}  // namespace catui
