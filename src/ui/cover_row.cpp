#include "ui/cover_row.hpp"

#include <algorithm>
#include <cmath>

namespace catui {

static float lerp(float a, float b, float t) { return a + (b - a) * t; }
static int whole(float v) { return int(std::lround(v)); }
// Only the colors of an image are left. For very small ones.
static Image soft(Image image) {
    for (int pass = 0; pass < 8; ++pass) {
        const Image was = image;
        for (int y = 0; y < image.h; ++y)
            for (int x = 0; x < image.w; ++x) {
                uint32_t sum[3] = {};
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i) {
                        const Color p = was.at(std::clamp(x + i, 0, image.w - 1), std::clamp(y + j, 0, image.h - 1));
                        for (int k = 0; k < 3; ++k) sum[k] += p >> (8 * k) & 255;
                    }
                image.at(x, y) = 0xff000000u | sum[0] / 9 | sum[1] / 9 << 8 | sum[2] / 9 << 16;
            }
    }
    return image;
}

// The part of src seen in a shape, without scaling it.
static Image cut(const Image& src, int w, int h, const Crop& crop = {}) {
    if (src.empty()) return {};
    float u0, v0, u1, v1;
    crop_part(crop, float(w) / float(h), float(src.w) / float(src.h), u0, v0, u1, v1);
    const int x = std::min(src.w - 1, whole(u0 * float(src.w))), y = std::min(src.h - 1, whole(v0 * float(src.h)));
    Image out(std::clamp(whole((u1 - u0) * float(src.w)), 1, src.w - x), std::clamp(whole((v1 - v0) * float(src.h)), 1, src.h - y));
    for (int j = 0; j < out.h; ++j) std::copy_n(&src.px[size_t(y + j) * size_t(src.w) + size_t(x)], out.w, &out.px[size_t(j) * size_t(out.w)]);
    return out;
}

void CoverRow::show(std::vector<int> games, int at) {
    if (games != games_) items_.clear();
    games_ = std::move(games), to_ = at, pos_ = float(at), held_ = 0;
}

void CoverRow::focus(int to) {
    if (games_.empty()) return;
    const int n = int(games_.size());
    int way = to - wrapped(to_);
    if (loops() && std::abs(way) > n / 2) way += way > 0 ? -n : n;
    if (way) to_ += way, since_ = 0;
}

bool CoverRow::step(int way) {
    if (games_.size() < 2 || (!loops() && (to_ + way < 0 || to_ + way >= int(games_.size())))) return false;
    return to_ += way, since_ = 0, true;
}

bool CoverRow::drag(float pixels) {
    if (games_.empty()) return false;
    held_ = 0.05f, pos_ -= pixels / pitch_;
    if (!loops()) pos_ = std::clamp(pos_, -0.3f, float(games_.size()) - 0.7f);
    // A little past the middle, or a finger resting there would change it back and forth.
    if (std::fabs(pos_ - float(to_)) < 0.58f) return false;
    const int near = whole(pos_);
    return near != to_ && (to_ = near, since_ = 0, true);
}

void CoverRow::update(double dt) {
    since_ += float(dt), scene_t_ += float(dt);
    for (auto& [game, item] : items_)
        if (item.banner) item.came = still() ? 1 : std::min(1.f, item.came + float(dt) * 5);
    if ((held_ -= float(dt)) > 0) return;
    pos_ = still() ? float(to_) : follow(pos_, float(to_), dt, 14);
    if (std::fabs(pos_ - float(to_)) < 0.002f) pos_ = float(to_);
}

float CoverRow::open() const { return std::max(0.f, 1 - std::fabs(pos_ - float(to_))); }

void CoverRow::draw_row(App& app, Canvas& c, const Rect& seen, const Rect& band, float gone, const std::function<void(App&, int)>& pick) {
    animated_ = false;
    if (games_.empty()) return;
    const bool accordion = mode_ == LibraryMode::Accordion;
    const int high = band.h;
    const Rect open{0, 0, accordion ? std::min(high * 5 / 2, band.w * (band.w < 300 ? 4 : 3) / 5) : high, high};
    const Rect shut = accordion ? Rect{0, 0, std::max(16, high * 27 / 100), high - 8} : Rect{0, 0, high * 77 / 100, high * 77 / 100};
    const int gap = std::max(5, accordion ? high / 20 : high * 13 / 100);
    const float first = float(open.w + shut.w) / 2 + float(gap), next = float(shut.w + gap);
    pitch_ = first, open_w_ = open.w, open_h_ = open.h, shut_ = shut;

    const Rect clip = c.clip(), ends = intersect(seen, clip);
    melt_.keep(c, seen), c.set_clip(ends);
    struct Shown {
        int i;
        float off;
    };
    std::vector<Shown> shown;
    const int near = whole(pos_), most = int((float(seen.w) / 2 - first) / next) + 3;
    for (int i = near - most; i <= near + most; ++i)
        if (loops() ? 2 * std::abs(i - near) < int(games_.size()) : i >= 0 && i < int(games_.size())) shown.push_back({i, float(i) - pos_});
    // The focused one goes last, over the light of its neighbors.
    std::stable_sort(shown.begin(), shown.end(), [](const Shown& a, const Shown& b) { return std::fabs(a.off) > std::fabs(b.off); });
    for (const Shown& s : shown) {
        const float far = std::fabs(s.off), part = std::max(0.f, 1 - far);
        const float x = float(band.cx()) + (s.off < 0 ? -1.f : 1.f) * (far <= 1 ? far * first : first + (far - 1) * next);
        const float w = lerp(float(shut.w), float(open.w), part), h = lerp(float(shut.h) - (accordion ? std::min(4.f, std::max(0.f, far - 1)) * 8 : 0), float(open.h), part);
        // Each edge by itself, so the gaps stay the same while it moves slowly.
        const int left = whole(x - w / 2), top = whole(float(band.cy()) - h / 2);
        const Rect r{left, top, whole(x + w / 2) - left, whole(float(band.cy()) + h / 2) - top};
        const bool chosen = s.i == to_;
        if (chosen) place_ = r;
        if (r.right() <= ends.x || r.x >= ends.right()) continue;
        const int i = wrapped(s.i);
        if (pick) {
            app.spots.pick_pressed(c, r, i, at(), [pick, i](App& app) { pick(app, i); });
            app.spots.right([pick, i](App& app) { pick(app, i), Spots::press(app, Act::Edit); });
        }
        // Those further away blend into the background.
        const float alpha = (part > 0 ? lerp(0.8f, 1, std::min(1.f, part * 4)) : std::max(0.4f, 0.8f - 0.18f * (far - 1))) * (1 - gone);
        // Read before it opens.
        if (const int game = games_[size_t(i)]; accordion && game >= 0 && far < 1.6f)
            if (const fs::path& banner = app.library.games()[size_t(game)].banner; !banner.empty()) app.art.image(banner, kBannerPicture);
        if (alpha > 0 && !(chosen && floats())) draw_item(app, c, games_[size_t(i)], r, part, s.off > 0, alpha);
    }
    c.set_clip(clip);
    constexpr int kAll = 99;
    const auto past = [&](float games) { return loops() ? kAll : std::max(0, whole(games * 6)); };
    melt_.draw(c, past(pos_), past(float(games_.size()) - 1 - pos_), true, seen.w / 6);
}

void CoverRow::draw_focused(App& app, Canvas& c, float gone) {
    if (games_.empty() || gone >= 1) return;
    const float part = open();
    if (floats()) draw_item(app, c, games_[size_t(at())], place_, part, false, (0.8f + 0.2f * part) * (1 - gone));
    // Once it's in its place, or there would be one of each size.
    if (gone <= 0 && part > 0.95f) draw_focus(app, c, opened().grown(2), kRound + 2, (part - 0.95f) / 0.05f);
}

void CoverRow::draw_item(App& app, Canvas& c, int game, const Rect& r, float open, bool after, float alpha) {
    const Rect strip = shut_, whole{0, 0, open_w_, open_h_};
    static const Game kNone;
    const Game& g = game < 0 ? kNone : app.library.games()[size_t(game)];
    const fs::path chosen = game < 0 ? fs::path() : app.art.worn(ArtPlace::Library, g.path);
    const Crop crop = game < 0 ? Crop{} : app.art.crop(ArtPlace::Library, g.path);
    const fs::path& art = g.wears(chosen);
    const bool opens = mode_ == LibraryMode::Accordion && open > 0;
    std::shared_ptr<const Image> fine = art.empty() ? nullptr : app.art.image(art);

    Item& item = items_[game];
    if (game < 0) {
        if (item.cover.empty() || item.made.w != strip.w || item.made.h != whole.h) item = {placeholder(-1 - game, strip.w, strip.h), {}, placeholder(-1 - game, whole.w, whole.h), false, false, {0, 0, strip.w, whole.h}};
        float zoom = 1, dx = 0, dy = 0;
        if (open > 0 && floats()) tile_float(app, r, open, zoom, dx, dy);
        // The wide one from the start, so the landscape opens with the card.
        return c.picture(opens ? cut(item.wide, r.w, r.h) : item.cover, r, kRound, zoom, dx, dy, alpha);
    }
    const Rect size{0, 0, strip.w, whole.w};
    if (item.cover.empty() || item.fine != (fine != nullptr) || item.made.w != size.w || item.made.h != size.h)
        item.cover = game_picture(app, game, g.name, strip.w, strip.h, chosen, crop), item.wide = item.art = {}, item.fine = fine != nullptr, item.made = size;
    if (fine)
        if (auto frame = moving_frame(app, moving_, art)) fine = std::move(frame), animated_ = true;

    float zoom = 1, dx = 0, dy = 0;
    if (open > 0 && floats()) tile_float(app, r, open, zoom, dx, dy);
    if (opens) draw_opening(app, c, game, item, fine, r, open, after, alpha);
    else if (fine) c.fine(fine, item.cover, r, kRound, zoom, dx, dy, alpha, crop);
    else c.picture(item.cover, r, kRound, 1, 0, 0, alpha);
    const Game* fetched = app.library.fetching();
    if (fetched && game >= 0 && fetched->path == g.path && !fine) draw_loading(app, c, r.cx(), r.cy(), std::clamp(r.w / 5, 5, 12));
}

// A card of the accordion between its strip and its banner. The banner pushes the cover to the side, so they are never
// one over the other, however slowly it moves.
void CoverRow::draw_opening(App& app, Canvas& c, int game, Item& item, const std::shared_ptr<const Image>& fine, const Rect& r, float open, bool after, float alpha) {
    const Game& g = app.library.games()[size_t(game)];
    const fs::path chosen = app.art.worn(ArtPlace::Library, g.path);
    const Crop crop = app.art.crop(ArtPlace::Library, g.path);
    std::shared_ptr<const Image> banner = g.banner.empty() ? nullptr : app.art.image(g.banner, kBannerPicture);
    if (!banner && !g.banner.empty()) banner = app.art.image(g.banner);
    if (item.wide.empty() || item.banner != (banner != nullptr)) {
        item.banner = banner != nullptr;
        const Image* from = banner ? banner.get() : fine ? fine.get() : &g.cover;
        // Without a banner, the cover out of focus.
        item.wide = from->empty() ? item.cover : banner ? cover_fit(*from, open_w_ / 2, open_h_ / 2, kBannerCrop) : cover_fit(*from, 20, 12);
    }
    if (item.art.empty()) item.art = fine ? fit_inside(*fine, open_w_, 2 * open_h_) : g.cover;

    if (!banner && !g.banner.empty()) item.came = 0;  // Still being read, so the cover fills the card.
    if (item.came < 1) animated_ |= banner != nullptr;
    const float came = item.came * item.came * (3 - 2 * item.came);
    const int wide = std::min(r.w, whole(lerp(float(r.w), float(shut_.w) * (1 - std::min(1.f, open / 0.8f)), came)));
    const Rect pane{after ? r.right() - wide : r.x, r.y, wide, r.h}, clip = c.clip();
    if (wide < r.w) {
        const int under = std::max(0, wide - kRound);  // Seen around the corners of the cover.
        c.set_clip(intersect(clip, {after ? r.x : r.x + under, r.y, r.w - under, r.h}));
        if (banner) c.fine(banner, cut(item.wide, r.w, r.h), r, kRound, 1, 0, 0, alpha, kBannerCrop);
        else {
            c.picture(item.wide, r, kRound, 1.1f, 0, 0, alpha);
            const int side = r.h * 3 / 5;
            const float seen = std::clamp((open - 0.5f) / 0.3f, 0.f, 1.f);
            if (fine) c.fine(fine, cut(item.art, 1, 1, crop), {r.right() - side - r.h / 5, r.cy() - side / 2, side, side}, 4, 1, 0, 0, alpha * seen, crop);
        }
        c.set_clip(clip);
    }
    if (wide < 1) return;
    const Image cover = item.art.empty() ? game_picture(app, game, g.name, pane.w, pane.h, chosen, crop) : cut(item.art, pane.w, pane.h, crop);
    if (fine) c.fine(fine, cover, pane, kRound, 1, 0, 0, alpha, crop);
    else c.picture(cover, pane, kRound, 1, 0, 0, alpha);
}

Backdrop CoverRow::scene(App& app, int w, int h) {
    const int game = games_.empty() ? -1 : games_[size_t(at())];
    const Game* g = game < 0 ? nullptr : &app.library.games()[size_t(game)];
    const bool has = g && !g->banner.empty();
    std::shared_ptr<const Image> from = has ? app.art.image(g->banner) : nullptr;
    const bool banner = from != nullptr;
    if (!from && g)
        if (const fs::path art = g->wears(app.art.worn(ArtPlace::Library, g->path)); !art.empty()) from = app.art.image(art);
    const std::string key = (g ? g->path.string() : "") + "|" + std::to_string(banner) + std::to_string(from != nullptr) + "|" + std::to_string(w) + "x" + std::to_string(h) + "|" + std::to_string(app.settings.dark);
    const bool other = small_.w != w || small_.h != h;
    // Not for every game while moving quickly.
    if (key != scene_of_ && (other || since_ >= 0.1f || !app.visible)) {
        scene_of_ = key, ++serial_, sharp_ = nullptr;
        was_ = other ? Image() : scene_t_ < kSceneFade && mixed_.w == w ? mixed_ : small_, scene_t_ = other || !app.visible ? kSceneFade : 0;  // Without a window only the last frame is drawn.
        Canvas one;
        one.resize(w, h), one.clear(app.theme().back);
        const Image* image = from ? from.get() : g && !g->cover.empty() ? &g->cover : nullptr;
        if (image) one.picture(banner ? cover_fit(*image, w / 2, h / 2, kBannerCrop) : soft(cover_fit(*image, std::max(8, w / 20), std::max(5, h / 20))), one.bounds(), 0, 1, 0, 0);
        small_ = one.image(), fine_ = std::make_shared<const Image>(small_);
    }
    // The sharp one takes its place once it's read.
    if (banner && !sharp_ && since_ >= 0.25f && key == scene_of_)
        if ((sharp_ = app.art.image(g->banner, kScreenPicture))) ++serial_;
    if (scene_t_ < kSceneFade && was_.w == w && !still()) {
        const float t = std::clamp(scene_t_ / kSceneFade, 0.f, 1.f), k = t * t * (3 - 2 * t);
        mixed_ = Image(w, h);
        const uint32_t to = uint32_t(k * 256), left = 256 - to;
        for (size_t i = 0; i < mixed_.px.size(); ++i) {  // Two channels at a time, it's every pixel of the window.
            const Color p = was_.px[i], q = small_.px[i];
            mixed_.px[i] = 0xff000000u | ((((p & 0xff00ffu) * left + (q & 0xff00ffu) * to) >> 8) & 0xff00ffu) | ((((p & 0xff00u) * left + (q & 0xff00u) * to) >> 8) & 0xff00u);
        }
        return {&mixed_, ++serial_, 0, 0, std::make_shared<const Image>(mixed_)};
    }
    Backdrop b{&small_, serial_, 0, 0, sharp_ ? sharp_ : fine_};
    if (sharp_) crop_part(kBannerCrop, float(w) / float(h), float(sharp_->w) / float(sharp_->h), b.u0, b.v0, b.u1, b.v1);
    return b;
}

Image placeholder(int which, int w, int h) {
    static const Color kHues[] = {rgb(0x4f8cff), rgb(0xff7a6b), rgb(0x48c78e), rgb(0xf5b94a), rgb(0xa678f0), rgb(0x35b6c4), rgb(0xf078b0)};
    const Color hue = kHues[size_t(which) % std::size(kHues)];
    Canvas c;
    c.resize(w, h);
    constexpr int kSteps = 5;
    for (int i = 0; i < kSteps; ++i) c.fill({0, h * i / kSteps, w, h / kSteps + 1}, mix(mix(hue, brand::cream, 0.45f), hue, float(i) / (kSteps - 1)));
    c.circle(w * (3 + which * 2 % 5) / 10, h * 3 / 10, std::max(2, std::min(w, h) / 7), mix(hue, brand::cream, 0.8f));
    // Two hills, the near one darker.
    for (const auto& [top, high, wave, ink] : {std::tuple{0.60f, 0.08f, 4.f, 0.28f}, {0.78f, 0.06f, 6.f, 0.5f}})
        for (int x = 0; x < w; ++x) {
            const int y = whole(float(h) * (top + high * std::sin(float(x) / float(h) * wave + float(which) * 1.7f)));
            c.fill({x, y, 1, h - y}, mix(hue, brand::ink, ink));
        }
    return c.image();
}

}  // namespace catui
