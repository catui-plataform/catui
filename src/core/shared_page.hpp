// Profile page of a player as their friends see it (src/index.js of catui-server). It has everything needed
// to draw it, so it looks right without having the same games.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "core/tune.hpp"

namespace catui {

// Image as compressed blocks (gfx/blocks.hpp). Never an image file, see FriendsLink::kSide.
struct SharedPiece {
    // Limit of the server (PIECE), enough for the largest tile with transparency.
    static constexpr size_t kMost = 120 * 1024;
    int w = 0, h = 0;
    bool clear = false;  // Has transparency.
    std::string data;
    // Only for an animation (pack_film): number of frames, and ms of each one.
    static constexpr int kMostFrames = 120;
    static constexpr size_t kMostFilm = 512 * 1024, kMostFilms = 1500 * 1024;  // One, and all of a page.
    int frames = 0, every = 0;
};

struct SharedTile {
    std::string kind;  // game, media, words or divider.
    int x = 0, y = 0, w = 1, h = 1;
    std::string title, words;
    bool upright = false;
    int detail = 0;
    std::string picture;  // Hash of its piece. Empty if there is none.
    std::string film = "";  // Hash of its animation, if it moves. The picture is its first frame.
};

struct SharedPage {
    std::string of;  // Hash of the page.
    std::string phrase, color;
    std::string cover;  // Hash of a custom cover. Empty for one of the included ones.
    std::vector<SharedTile> tiles;
    Tune song;  // Sent as its code.
    // By hash. Those of a friend arrive one by one after the page.
    std::map<std::string, SharedPiece> pieces;
    bool empty() const { return phrase.empty() && color.empty() && cover.empty() && tiles.empty() && song.empty(); }
};

Json page_json(const SharedPage& page);  // Without its pieces.
SharedPage page_from(const Json& j);

}  // namespace catui
