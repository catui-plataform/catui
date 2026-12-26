// Interactive 3D model of a cartridge, disc or memory card (gfx/model). It spins at 30 fps while
// focused and uses a cached image otherwise.
#pragma once
#include <string>

#include "gfx/model.hpp"

namespace catui {

// Accepts the id, tag or store name of a console: "snes", "PS2", "GameCube / Wii". Defaults to a
// memory card.
MediaShape media_shape(const std::string& console);

class MediaThing {
public:
    static constexpr float kRestYaw = -0.42f, kRestPitch = 0.26f;
    bool made() const { return !model_.layers.empty(); }
    void make(MediaShape shape, const Image& picture, Color tint, int h) { model_ = media_model(shape, picture, tint, h), still_ = now_ = {}, frame_ = -1; }
    void forget() { model_ = {}, still_ = now_ = {}, frame_ = -1; }
    void update(bool on, double dt, float spin = 0);  // spin is in radians per second.
    // widest is the maximum width when not focused.
    const Image& seen(int size, float widest, float time);
    const Image& rest(int size, float widest);
    float yaw() const { return yaw_; }
    float near() const { return near_; }

private:
    Image turned(int size, float widest, float yaw, float near, float time) const;
    Model model_;
    Image still_, now_;
    int frame_ = -1;
    float yaw_ = kRestYaw, near_ = 0;
};

}  // namespace catui
