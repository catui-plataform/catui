#include "ui/friend_page.hpp"

#include <algorithm>
#include <cmath>

#include "gfx/blocks.hpp"
#include "ui/badge.hpp"
#include "ui/player_bubble.hpp"
#include "ui/tune_edit.hpp"
#include "ui/words.hpp"

namespace catui {

static constexpr int kEdge = 6, kFace = 64, kSmallFace = 40, kNarrow = 240, kHeadRoom = 46, kGap = 4, kAround = 8;
static constexpr int kColumns = HomeLayout::kColumns, kRows = HomeLayout::kRows;

std::shared_ptr<const Image> FriendPage::image(const SharedPage& page, const std::string& mark) {
    if (const auto it = images_.find(mark); it != images_.end()) return it->second;
    const auto piece = page.pieces.find(mark);
    if (piece == page.pieces.end()) return nullptr;
    return images_[mark] = std::make_shared<const Image>(unpack_blocks(piece->second));
}

// Frame of a tile that moves, or nullptr while its animation hasn't arrived.
FriendPage::Playing* FriendPage::playing(App& app, const SharedPage& page, const SharedTile& t, const Rect& r) {
    if (t.film.empty()) return nullptr;
    auto it = films_.find(t.film);
    if (it == films_.end()) {
        const auto piece = page.pieces.find(t.film);
        if (piece == page.pieces.end()) return nullptr;
        it = films_.emplace(t.film, Playing{Film(piece->second), nullptr, {}}).first;
    }
    Playing& p = it->second;
    const std::shared_ptr<const Image> now = p.film.at(app.time);
    if (!now) return nullptr;
    if (now != p.frame || p.small.w != r.w || p.small.h != r.h) p.frame = now, p.small = cover_fit(*now, r.w, r.h);
    return &p;
}

Rect FriendPage::draw(App& app, Canvas& c, const Rect& r, const Friend& f) {
    const Theme& t = app.theme();
    const SharedPage* page = app.friends.page_of(f);
    if (const std::string now = f.address + "|" + (page ? page->of : ""); now != of_) of_ = now, images_.clear(), films_.clear(), tiles_.clear(), cover_.forget();
    const Rect was = c.clip();
    c.set_clip(intersect(was, r));
    const std::string color = page ? tint_of(page->color).id == page->color ? page->color : "" : "";
    // Extended to the left and below, so only the corner it shares with the popup is round.
    const int corner = app.look.panel();
    if (!color.empty()) color_.draw(app, c, {r.x - corner, r.y + 1, r.w + corner - 1, r.h + corner}, color, corner);

    const int unit = std::clamp((r.w - 2 * (kEdge + kAround) + kGap) / kColumns - kGap, 8, 60);
    const int wide = kColumns * (unit + kGap) - kGap + 2 * kAround, tall = kRows * (unit + kGap) - kGap + 2 * kAround;
    const Rect cover{r.x + kEdge, r.y + kEdge, r.w - 2 * kEdge, std::clamp(r.h - kEdge - kHeadRoom - tall - 2 * kEdge, 50, std::clamp(r.w * 2 / 5, 50, 124))};
    const std::shared_ptr<const Image> own = page && !page->cover.empty() ? image(*page, page->cover) : nullptr;
    if (own_cover_ != bool(own)) own_cover_ = bool(own), cover_.forget();
    cover_.draw(app, c, cover, own ? kOwnBanner : std::max(0, f.banner), 1, own.get(), true, std::max(0, app.look.panel() - 3));
    draw_head(app, c, cover, f, page);

    const Rect panel{r.cx() - wide / 2, cover.bottom() + kHeadRoom, wide, tall};
    const int radius = std::min(app.look.tile(), unit / 3);
    c.fill_round(panel, see_through(tinted(color, mix(t.panel, t.text, 0.07f), 0.12f), 0.86f), app.look.tile());
    if (!f.page.empty() && !page) draw_loading(app, c, panel.cx(), panel.cy(), 11);
    else if (!page || page->tiles.empty()) c.text_center(panel.cx(), panel.cy() - 2, tr("nada por aqui ainda", "nothing here yet"), t.dim);
    else
        for (const SharedTile& one : page->tiles) {
            const Rect at{panel.x + kAround + one.x * (unit + kGap), panel.y + kAround + one.y * (unit + kGap), one.w * (unit + kGap) - kGap, one.h * (unit + kGap) - kGap};
            const float in = still() ? 1.f : std::clamp((since_ - 0.12f - 0.02f * float(one.x + 2 * one.y)) / 0.26f, 0.f, 1.f);
            if (in >= 1) {
                draw_tile(app, c, *page, one, at, radius);
                continue;
            }
            if (in <= 0) continue;
            const Rect room = at.grown(12);
            layer_.layer_of(c, room);
            draw_tile(app, layer_, *page, one, at, radius);
            const float size = 0.8f + 0.2f * ease_back(in, app.look.bounce);
            c.stretch(layer_, room, size, size, 0, std::min(1.f, in * 2));
        }
    c.set_clip(was);
    return cover;
}

void FriendPage::draw_head(App& app, Canvas& c, const Rect& cover, const Friend& f, const SharedPage* page) {
    const Theme& t = app.theme();
    const bool narrow = cover.w < kNarrow;
    const int size = narrow ? kSmallFace : kFace, radius = app.look.round(float(size) / 2), x = cover.x + 8 + size + (narrow ? 8 : 12), right = cover.right() - 4;
    const Rect face{cover.x + 8, cover.bottom() + kHeadRoom - 8 - size, size, size};
    c.fill_round(face.grown(3), page && !page->color.empty() && color_.made ? color_.made : t.panel, radius + 3);
    draw_friend(app, c, face.cx(), face.cy(), size, f, f.here);
    draw_badges(app, c, x, cover.bottom() - kBadge - 3, right - x, f.tags);
    const Level level = level_of(f.xp);
    const std::string at = tr("nível ", "level ") + std::to_string(level.level);
    constexpr int kBar = 70;
    const int room = right - (narrow ? 0 : kBar + 12) - x;
    const bool big = Canvas::text_width(f.name, Font::Big) <= room;
    const std::string name = ellipsis(f.name, room, big ? Font::Big : Font::Small);
    int y = cover.bottom() + 7;
    c.text(x, y + (big ? 0 : 4), name, t.text, big ? Font::Big : Font::Small);
    const std::string handle = f.handle.empty() ? "" : handle_text(f.handle);
    const int after = x + Canvas::text_width(name, big ? Font::Big : Font::Small) + 7;
    const bool named = !handle.empty() && after + Canvas::text_width(handle, Font::Thin) <= x + room;
    if (named) c.text(after, y + 4, handle, mix(t.dim, t.text, 0.4f), Font::Thin);
    if (page && !page->song.empty()) {
        const int song_x = named ? after + Canvas::text_width(handle, Font::Thin) + 7 : after;
        const bool beside = song_x + tune_tag_width(page->song) <= x + room;
        draw_tune_tag(app, c, beside ? song_x : x, beside ? y - 1 : cover.y + 6, page->song, tinted(page->color, t.panel, 0.13f));
    }
    if (page && !page->phrase.empty()) {
        std::vector<std::string> lines = wrap(page->phrase, right - x);
        if (narrow) y += 9;
        if (lines.size() > 2) lines.resize(2), lines[1] = ellipsis(lines[1] + "...", right - x);
        y += 16;
        for (const std::string& line : lines) c.text(x, y, line, mix(t.dim, t.text, 0.4f)), y += 9;
    }
    if (narrow) return c.text(x, cover.bottom() + 22, at, t.text, Font::Thin);
    c.text(right - Canvas::text_width(at), cover.bottom() + 6, at, t.text);
    const Rect bar{right - kBar, cover.bottom() + 14, kBar, 4};
    c.fill_round(bar, mix(t.panel_light, t.text, 0.1f), 2);
    if (const int done = kBar * level.into / std::max(1, level.need); done > 0) c.fill_round({bar.x, bar.y, std::max(4, done), bar.h}, app.look.accent, 2);
}

void FriendPage::draw_tile(App& app, Canvas& c, const SharedPage& page, const SharedTile& t, const Rect& r, int radius) {
    if (t.kind == "words") return draw_words(app, c, r, t.words, radius, false);
    if (t.kind == "divider") return draw_divider(app, c, r, t.upright);
    if (t.picture.empty()) return tiles_.draw(app, c, -1, t.title, r, radius, 0);
    const std::shared_ptr<const Image> picture = image(page, t.picture);
    if (!picture) return tiles_.draw_empty(app, c, r, radius), draw_loading(app, c, r.cx(), r.cy(), std::min(9, r.w / 2 - 4));
    if (picture->empty()) return tiles_.draw(app, c, -1, t.title, r, radius, 0);
    const auto piece = page.pieces.find(t.picture);
    const bool clear = piece != page.pieces.end() && piece->second.clear;
    if (const Playing* p = playing(app, page, t, r)) p->film.clear() ? c.blend(p->small, r.x, r.y) : tiles_.draw_moving(app, c, p->frame, p->small, r, radius);
    else tiles_.draw_received(app, c, t.picture, picture, clear, r, radius);
    // Smaller tiles have no room for the name, and the rest of the label only repeats the image.
    if (t.w > 2 && Detail(t.detail) == Detail::Detailed) tiles_.draw_detail(app, c, r, radius, Detail::Detailed, Tiles::kNoMark, t.title, 1, 0, 0, t.picture, picture);
}

}  // namespace catui
