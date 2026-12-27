// Images as BC1 blocks, for sending them to friends: half a byte per pixel, a fixed size, and a
// decoder with nothing to parse. Each 4 x 4 block has two RGB565 colors and 2 bits per pixel, always
// with four colors. With transparency, 4 bits of alpha per pixel come first.
#pragma once
#include <functional>
#include <memory>
#include <vector>

#include "core/shared_page.hpp"
#include "gfx/canvas.hpp"

namespace catui {

// The sides of the image must be multiples of 4.
SharedPiece pack_blocks(const Image& image, bool clear = false);
Image unpack_blocks(const SharedPiece& piece);  // Empty if its size is wrong.

// An animation as blocks. Each frame has one bit per block, followed by the blocks that changed.
// frame gives an image of w x h. tolerance: average squared difference that is not worth sending a
// block again. Returns a piece without data if it would take more than `most` bytes.
SharedPiece pack_film(int w, int h, bool clear, int frames, int every, const std::function<Image(int)>& frame, float tolerance, size_t most);

// Plays what pack_film made. Checks all of it first, since it comes from another computer.
class Film {
public:
    explicit Film(const SharedPiece& piece);
    bool empty() const { return starts_.empty(); }
    bool clear() const { return clear_; }  // Has transparency.
    // Frame at `time`, in a loop. The same pointer until it changes.
    std::shared_ptr<const Image> at(double time);

private:
    std::string data_;
    bool clear_ = false;
    int w_ = 0, h_ = 0, every_ = 1, now_ = -1;
    std::vector<size_t> starts_;
    Image image_;
    std::shared_ptr<const Image> shown_;
};

}  // namespace catui
