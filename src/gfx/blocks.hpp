// Images as BC1 blocks, for sending them to friends: half a byte per pixel, a fixed size, and a
// decoder with nothing to parse. Each 4 x 4 block has two RGB565 colors and 2 bits per pixel, always
// with four colors. With transparency, 4 bits of alpha per pixel come first.
#pragma once
#include "core/shared_page.hpp"
#include "gfx/canvas.hpp"

namespace catui {

// The sides of the image must be multiples of 4.
SharedPiece pack_blocks(const Image& image, bool clear = false);
Image unpack_blocks(const SharedPiece& piece);  // Empty if its size is wrong.

}  // namespace catui
