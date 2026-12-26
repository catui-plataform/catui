// Small software-rendered 3D models of memory cards, discs and cartridges. A model is a stack of
// flat layers, each with an image and a thickness. One ray per pixel goes through the layers from
// front to back, stopping at solid ones and tinted by translucent ones. The shapes are generated in
// media_shapes (gfx/model.cpp).
#pragma once
#include <vector>

#include "gfx/canvas.hpp"

namespace catui {

struct Model {
    struct Layer {
        enum Kind { Solid, Clear, Mirror } kind = Solid;
        float back = 0, front = 0;
        Image color;  // Same size as the model. Transparent pixels are empty.
        // Height map used for lighting, like grooves or rounded edges. Empty if flat.
        std::vector<float> relief;
        float shine = 0.4f;
        float body = 0.4f;
        // Surface slope, calculated from the relief and edges (finish).
        std::vector<float> lean_x, lean_y;
        Rect full;
    };
    int w = 0, h = 0;
    std::vector<Layer> layers;
    void finish();
};

enum class MediaShape { Card, Disc, BlueDisc, Snes, Nes, GameBoy, Advance, MegaDrive, Nintendo64 };
// Creates the model for a type of media, h pixels tall, with an image on its label. tint is the
// shell color of translucent ones (Card, Advance).
Model media_model(MediaShape shape, const Image& picture, Color tint, int h);
Color tint_of(const Image& picture);

// Renders the model in a square of `size` pixels. Angles are in radians.
Image draw_model(const Model& m, int size, float scale, float yaw, float pitch, float roll = 0);

}  // namespace catui
