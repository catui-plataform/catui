// The picture of a game, sent live to the others in a party (ui/party_grid). Only the blocks of
// 16 x 16 that changed are sent, each one on its own (DCT and a range coder, without motion). Every
// packet can be decoded without the others, so a lost one is only seen until its blocks are sent
// again, which happens to all of them every few seconds.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "gfx/canvas.hpp"

namespace catui {

inline constexpr int kLiveWide = 480, kLiveTall = 272;  // Largest picture.
inline constexpr size_t kLivePacket = 1150;  // Fits in one packet of core/direct.
// Size to send a picture at. Those of most consoles are not scaled.
Rect live_size(int w, int h);
// Scales down by averaging. stride is in pixels, bgra as in Frame.
Image live_shrink(const uint32_t* pixels, int w, int h, int stride, bool bgra);

class LiveEncoder {
public:
    // Packets with what changed. seconds: since the last call. rate: bytes per second they may take.
    // Empty if there is nothing to send, or if the last ones took too much.
    std::vector<std::string> encode(const Image& image, float aspect, double seconds, double rate);
    // The whole picture in one packet of about `most` bytes.
    std::string still(const Image& image, float aspect, size_t most);
    void refresh() { whole_ = true; }  // Sends every block again, for someone who just came.

private:
    struct Planes {
        int w = 0, h = 0;  // Multiples of 16.
        std::array<std::vector<uint8_t>, 3> px;  // Brightness, and two of color at half the size.
        int wide(int plane) const { return plane ? w / 2 : w; }
        // First pixel of a block, in one of the planes.
        size_t at(int plane, int block) const;
    };
    static void split(const Image& image, Planes& out);
    std::vector<std::string> pack(const Planes& from, const std::vector<int>& blocks, int w, int h, float aspect, int quality, size_t most);
    Planes now_, sent_;
    std::vector<uint8_t> quality_;  // Of each block, as it was last sent. 0 if it never was.
    std::vector<int> blocks_;
    int w_ = 0, h_ = 0, next_ = 0;  // next_: block to refresh.
    double left_ = 0, coarse_ = 8, turn_ = 0;
    uint16_t seq_ = 0;
    uint8_t stream_ = 0;
    bool whole_ = true;
};

class LiveDecoder {
public:
    // Returns true if a picture is ready. The packet comes from another computer and can have
    // anything in it.
    bool take(std::string_view packet);
    const Image& image() const { return image_; }
    float aspect() const { return aspect_; }
    // Part of the packets that were lost since the last call, from 0 to 1.
    float take_loss();

private:
    Image image_;
    float aspect_ = 0;
    int stream_ = -1;
    uint16_t seq_ = 0;
    unsigned came_ = 0, missed_ = 0;
};

}  // namespace catui
