// Sends our profile page to the server for our friends (core/shared_page), once the player leaves
// the page or connects after changing it. Its images are prepared one per frame, and its animations
// in a thread.
#pragma once
#include <atomic>
#include <memory>
#include <string>

#include "core/shared_page.hpp"
#include "core/worker.hpp"
#include "library/home_layout.hpp"

namespace catui {

class App;

class PageShare {
public:
    void update(App& app);  // Call once per frame.

private:
    void begin(App& app);
    void pack_films(App& app);
    // Animations of the page being prepared. Shared with the thread, which may still be working on
    // them when the page is dropped.
    struct Films {
        std::vector<std::pair<size_t, SharedPiece>> made;  // By tile. Only read once done.
        std::atomic<bool> done{false}, dropped{false};
    };
    std::shared_ptr<Films> films_;
    bool was_known_ = false, edited_ = false, due_ = false, gathering_ = false;
    size_t next_ = 0;  // Tile being prepared.
    // Attempts to send the same page. Stop after a few, in case the server refuses it.
    static constexpr int kTries = 3;
    std::string tried_;
    int tries_ = 0;
    double since_ = 0;
    HomeLayout layout_{true};
    SharedPage page_;
    Worker packer_;
};

// Image of a tile, as friends see it. Waiting while it's being loaded. now: load it immediately.
enum class PieceState { Waiting, None, Ready };
PieceState piece_of(App& app, const Tile& tile, SharedPiece& out, bool now = false);
// Adds a piece to a page and returns its hash.
std::string add_piece(SharedPage& page, SharedPiece piece);
SharedTile shared_tile(App& app, const Tile& tile);  // Without its image.

}  // namespace catui
