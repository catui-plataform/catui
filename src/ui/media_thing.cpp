#include "ui/media_thing.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/widgets.hpp"

namespace catui {

MediaShape media_shape(const std::string& console) {
    std::string name;
    for (unsigned char ch : console)
        if (std::isalnum(ch)) name += char(std::tolower(ch));
    static const std::pair<const char*, MediaShape> all[] = {
        {"snes", MediaShape::Snes}, {"supernintendo", MediaShape::Snes}, {"nes", MediaShape::Nes}, {"nintendinho", MediaShape::Nes}, {"gb", MediaShape::GameBoy},
        {"gameboy", MediaShape::GameBoy}, {"gba", MediaShape::Advance}, {"megadrive", MediaShape::MegaDrive}, {"md", MediaShape::MegaDrive}, {"n64", MediaShape::Nintendo64},
        {"ps1", MediaShape::Disc}, {"ps2", MediaShape::Disc}, {"psp", MediaShape::Disc}, {"dreamcast", MediaShape::Disc}, {"gamecubewii", MediaShape::Disc}, {"gamecube", MediaShape::Disc}, {"wii", MediaShape::Disc},
        {"ps3", MediaShape::BlueDisc}, {"ps4", MediaShape::BlueDisc}, {"wiiu", MediaShape::BlueDisc}};
    for (const auto& [id, shape] : all)
        if (name == id) return shape;
    return MediaShape::Card;
}

void MediaThing::update(bool on, double dt, float spin) {
    near_ = follow(near_, on ? 1.f : 0.f, dt, 14);
    if (still()) yaw_ = kRestYaw;
    else if (on) yaw_ += float(dt) * (1.1f * near_ + spin);
    else if (yaw_ != kRestYaw) {
        yaw_ = follow(std::remainder(yaw_ - kRestYaw, 6.2831853f) + kRestYaw, kRestYaw, dt, 9);
        if (std::fabs(yaw_ - kRestYaw) < 0.01f) yaw_ = kRestYaw;
    }
}

Image MediaThing::turned(int size, float widest, float yaw, float near, float time) const {
    const float fit = std::min(1.f, widest / float(model_.w)) * (1 + 0.16f * near);
    return draw_model(model_, size, fit, yaw, kRestPitch + (still() ? 0 : 0.06f * std::sin(time * 1.3f) * near), 0.05f);
}

const Image& MediaThing::rest(int size, float widest) {
    if (still_.w != size) still_ = turned(size, widest, kRestYaw, 0, 0);
    return still_;
}

const Image& MediaThing::seen(int size, float widest, float time) {
    if (yaw_ == kRestYaw && near_ < 0.01f) return rest(size, widest);
    if (const int frame = int(time * 30); frame_ != frame || now_.w != size) frame_ = frame, now_ = turned(size, widest, yaw_, near_, time);
    return now_;
}

}  // namespace catui
