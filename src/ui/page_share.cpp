#include "ui/page_share.hpp"

#include <algorithm>
#include <system_error>

#include "gfx/blocks.hpp"
#include "ui/app.hpp"
#include "ui/banner.hpp"
#include "ui/tiles.hpp"

namespace catui {

// Size of the images: one cell, and the gap between cells. About three times their size on the page
// of a friend, enough for a 1080p window. The server limits the total (PIECES in catui-server).
static constexpr int kCell = 104, kCellGap = 12, kCoverW = 640, kCoverH = 256;
static constexpr double kPatience = 10;
static int side_of(int cells) { return cells * (kCell + kCellGap) - kCellGap; }

static std::string stamp_of(const fs::path& file) {
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    return ec ? "" : file.string() + "@" + std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}

static fs::path file_of(App& app, const Tile& t) {
    if (t.is_media()) return t.media.files.empty() ? fs::path{} : t.media.files.front();
    return t.game < 0 ? t.art : app.library.games()[size_t(t.game)].wears(t.art);
}

SharedTile shared_tile(App& app, const Tile& t) {
    SharedTile out;
    out.x = t.at.x, out.y = t.at.y, out.w = t.at.w, out.h = t.at.h;
    if (t.is_words()) return out.kind = "words", out.words = t.words, out;
    if (t.is_divider()) return out.kind = "divider", out.upright = t.upright, out;
    out.kind = t.is_media() ? "media" : "game", out.detail = int(t.detail);
    if (t.is_media()) out.title = t.media.files.empty() ? "" : media_name(t.media.files, 0);
    else out.title = t.game < 0 ? t.path.stem().string() : app.library.games()[size_t(t.game)].name;
    return out;
}

PieceState piece_of(App& app, const Tile& t, SharedPiece& out, bool now) {
    if (!t.is_media() && !t.is_game()) return PieceState::None;
    const int w = side_of(t.at.w), h = side_of(t.at.h);
    const fs::path file = file_of(app, t);
    const Motion motion = t.is_media() ? t.media.motion : Motion{};
    if (!file.empty() && moves(file) && app.animations.state(file) != Animations::Failed && app.animations.has_tool()) {
        Showing s;
        if (app.animations.state(file) != Animations::Ready || !app.animations.show(s, file, 0, motion, w, h, app.theme().panel)) return PieceState::Waiting;
        return out = pack_blocks(s.small), PieceState::Ready;
    }
    const auto image = file.empty() ? nullptr : now ? app.art.image_now(file) : app.art.image(file);
    if (image && image->see_through()) {
        const Image inside = fit_inside(*image, w, h);
        Image whole(w, h, 0);
        for (int y = 0; y < inside.h; ++y) std::copy_n(&inside.px[size_t(y) * size_t(inside.w)], inside.w, &whole.at((w - inside.w) / 2, (h - inside.h) / 2 + y));
        return out = pack_blocks(whole, true), PieceState::Ready;
    }
    if (image && t.is_media()) {
        Showing s;
        app.animations.show_still(s, image, motion, w, h, app.theme().panel);
        return out = pack_blocks(s.small), PieceState::Ready;
    }
    if (image) return out = pack_blocks(cover_fit(*image, w, h, t.crop)), PieceState::Ready;
    if (!file.empty() && !now) return PieceState::Waiting;
    if (t.game >= 0 && !app.library.games()[size_t(t.game)].cover.empty()) return out = pack_blocks(cover_fit(app.library.games()[size_t(t.game)].cover, w, h, t.crop)), PieceState::Ready;
    return PieceState::None;
}

std::string add_piece(SharedPage& page, SharedPiece piece) {
    const std::string mark = FriendsLink::mark_of(std::to_string(piece.w) + "x" + std::to_string(piece.h) + (piece.clear ? "a" : "") + piece.data);
    return page.pieces[mark] = std::move(piece), mark;
}

// The hash is made from the files instead of their images, so nothing has to be loaded to know that
// the page hasn't changed.
void PageShare::begin(App& app) {
    due_ = false;
    const Profile* me = app.profiles.active();
    if (!me) return;
    layout_.load(app.library);
    PageLook look;
    look.load();
    page_ = {}, page_.phrase = look.phrase, page_.color = look.color, page_.song = look.song;
    const fs::path cover = me->banner == kOwnBanner ? profile_folder(*me) / "banner.png" : fs::path{};
    std::string from = "1|" + stamp_of(cover);
    bool missing = false;
    for (const Tile& t : layout_.tiles()) {
        page_.tiles.push_back(shared_tile(app, t));
        const Crop& crop = t.crop;
        const Motion& motion = t.media.motion;
        from += "|" + stamp_of(file_of(app, t)) + "," + std::to_string(crop.zoom) + "," + std::to_string(crop.x) + "," + std::to_string(crop.y) + "," + std::to_string(int(motion.fit));
        missing |= t.is_game() && t.game < 0;
    }
    page_.of = FriendsLink::mark_of(from + page_json(page_).dump());
    const std::string& sent = app.account.page;
    if (page_.of == sent || (sent.empty() && page_.empty() && cover.empty())) return;
    // The games may be on a disk that isn't connected now, so keep the page that has their images.
    if (missing && !edited_ && !sent.empty()) return;
    if (tried_ != page_.of) tried_ = page_.of, tries_ = 0;
    if (++tries_ > kTries) return;
    edited_ = false, gathering_ = true, next_ = 0, since_ = app.time;
    if (!cover.empty())
        if (const Image own = load_image(cover.string()); !own.empty()) page_.cover = add_piece(page_, pack_blocks(cover_fit(own, kCoverW, kCoverH)));
}

void PageShare::update(App& app) {
    const bool known = app.friends.known();
    if (known && !was_known_) due_ = true;
    if (!known) gathering_ = false;
    was_known_ = known;
    if (const std::string kept = app.friends.take_kept(); !kept.empty()) app.account.page = kept, app.account.save();
    if (app.on("profile")) return void((edited_ = due_ = true, gathering_ = false));
    if (!known || app.open_game()) return;
    if (due_ && !app.friends.publishing()) begin(app);
    if (!gathering_) return;
    if (next_ >= layout_.tiles().size()) return gathering_ = false, app.friends.publish(std::move(page_));
    SharedPiece piece;
    const PieceState got = piece_of(app, layout_.tiles()[next_], piece);
    if (got == PieceState::Waiting && app.time - since_ < kPatience) return;
    if (got == PieceState::Ready && piece.data.size() <= SharedPiece::kMost) page_.tiles[next_].picture = add_piece(page_, std::move(piece));
    ++next_, since_ = app.time;
}

}  // namespace catui
