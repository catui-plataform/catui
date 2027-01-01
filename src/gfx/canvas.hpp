// Low resolution canvas (about 640x360) that the whole interface is drawn on, using the CPU. The
// presenter scales it to the window. Since it's plain memory, it works the same everywhere and can
// be tested without a window.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace catui {

// 0xAABBGGRR: the bytes are r, g, b, a in memory.
using Color = uint32_t;
constexpr Color rgb(uint32_t hex) { return 0xff000000u | (hex & 0xff) << 16 | (hex & 0xff00) | (hex >> 16 & 0xff); }
Color mix(Color a, Color b, float t);
constexpr Color see_through(Color c, float alpha) { return (c & 0xffffff) | uint32_t(alpha * 255 + 0.5f) << 24; }
// 2^40 / (alpha * 255), for over_clear.
inline constexpr auto kInverseAlpha = [] {
    std::array<uint64_t, 256> t{};
    for (uint64_t i = 1; i < 256; ++i) t[i] = (uint64_t(1) << 40) / (i * 255);
    return t;
}();
// Same as `over` when both colors are translucent.
inline Color over_clear(Color top, Color under) {
    const uint32_t a = top >> 24, own = a * 255, rest = (under >> 24) * (255 - a), alpha = (own + rest + 127) / 255;
    const uint64_t inverse = kInverseAlpha[alpha];
    auto channel = [&](int shift) {
        return uint32_t(std::min<uint64_t>(255, (((top >> shift & 255) * own + (under >> shift & 255) * rest) * inverse) >> 40)) << shift;
    };
    return channel(0) | channel(8) | channel(16) | alpha << 24;
}
// Alpha blending. Inline because it runs for every pixel.
inline Color over(Color top, Color under) {
    const uint32_t a = top >> 24, ua = under >> 24;
    if (a == 255 || !ua) return top;
    if (!a) return under;
    if (ua != 255) return over_clear(top, under);
    const uint32_t k = a + (a >> 7), rest = 256 - k;
    return 0xff000000u | (((top & 0xff00ff) * k + (under & 0xff00ff) * rest) >> 8 & 0xff00ff) | (((top & 0xff00) * k + (under & 0xff00) * rest) >> 8 & 0xff00);
}

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    int cx() const { return x + w / 2; }
    int cy() const { return y + h / 2; }
    Rect grown(int n) const { return {x - n, y - n, w + 2 * n, h + 2 * n}; }
    Rect moved(int dx, int dy) const { return {x + dx, y + dy, w, h}; }
    bool operator==(const Rect&) const = default;
};
Rect intersect(const Rect& a, const Rect& b);

struct Image {
    int w = 0, h = 0;
    std::vector<Color> px;
    Image() = default;
    Image(int w, int h, Color fill = 0) : w(w), h(h), px(size_t(w) * h, fill) {}
    bool empty() const { return px.empty(); }
    Color& at(int x, int y) { return px[size_t(y) * w + x]; }
    Color at(int x, int y) const { return px[size_t(y) * w + x]; }
    // True if a large part of the image is transparent, like an icon without background. Those are
    // blended into the canvas instead of being drawn by the presenter (Canvas::fine). The result is
    // cached, so the image must not change afterwards.
    bool see_through() const;

private:
    mutable int8_t clear_ = -1;
};
Image load_image(const std::string& path);  // Returns an empty image on failure.
Image image_of(const std::string& bytes);  // The same, of the contents of a file.
bool save_png(const std::string& path, const Image& image);
std::string png_bytes(const Image& image);
std::string jpg_bytes(const Image& image, int quality);  // without transparency
// Visible part of an image: zoom (1 to kMostCrop) and position from -1 to 1, with 0 in the center.
// Set by the player for the images of a game.
struct Crop {
    float zoom = 1, x = 0, y = 0;
    bool operator==(const Crop&) const = default;
};
inline constexpr float kMostCrop = 4;
// Visible part of an image with aspect ratio `have` in an area with aspect ratio `want`, in 0..1
// coordinates.
void crop_part(const Crop& crop, float want, float have, float& u0, float& v0, float& u1, float& v1);
// Scales and crops to fill w x h, using an area average.
Image cover_fit(const Image& source, int w, int h, const Crop& crop = {});
// Scales to fit inside w x h, keeping the aspect ratio.
Image fit_inside(const Image& source, int w, int h);

// Signed distance to the edge of a rounded rectangle at (0, 0), negative inside.
float edge_distance(float x, float y, float w, float h, float radius);
// Rounded rectangle with pixelated corners. Used for every box in the interface.
bool in_round(int x, int y, int w, int h, int radius);
bool on_rim(int x, int y, int w, int h, int radius);

// Fade at the ends of a scrolling list (EdgeMelt): visible area, depth of the fade, and how much each end
// fades from 0 to 1. sides is for horizontal lists.
struct Melt {
    float x = 0, y = 0, w = 0, h = 0, deep = 0, first = 0, last = 0;
    bool sides = false;
    float seen(float px, float py) const {  // Opacity at a position, from 0 to 1.
        if (deep <= 0 || px < x || py < y || px >= x + w || py >= y + h) return 1;
        const float at = sides ? px - x : py - y, end = (sides ? w : h) - at;
        auto left = [&](float from, float strength) {
            const float d = std::clamp(1 - from / deep, 0.f, 1.f);
            return 1 - d * d * (3 - 2 * d) * strength;
        };
        return left(at, first) * left(end, last);
    }
    // The same, once the area it's in is scaled around cx, cy and moved down.
    Melt stretched(float cx, float cy, float size, float tall, float down) const {
        return {cx + (x - cx) * size, cy + (y - cy) * tall + down, w * size, h * tall, deep * (sides ? size : tall), first, last, sides};
    }
};
// Glass panel (draw_panel). The presenter draws the blurred backdrop below the canvas, with
// refraction and highlights at the edges depending on GlassLook. In canvas pixels, clip is the
// visible area.
struct Glass {
    float x = 0, y = 0, w = 0, h = 0, radius = 0;
    Rect clip;
    float alpha = 1;
    // Already blurred image to use instead of the backdrop, and its position in canvas pixels. Used
    // for previews.
    std::shared_ptr<const Image> behind;
    float bx = 0, by = 0, bw = 0, bh = 0;
    Melt melt = {};  // The glass is drawn by the presenter, so it has to be faded separately.
};
// Glass settings. 0 disables it, 1 is frosted (blur), 2 is liquid (blur, refraction and
// highlights).
struct GlassLook {
    int kind = 0;
    float blur = 5, refraction = 1, sheen = 1;
    float shadow = 1;
};

struct Fine {
    std::shared_ptr<const Image> image;
    float x = 0, y = 0, w = 0, h = 0;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;  // Visible part of the image, see cover_fit.
    // Canvas content below an image with transparency, like a logo. Needed because the presenter
    // draws the image below the canvas. Null if the image is opaque.
    std::shared_ptr<const Image> under;
    // The image fades by itself at the ends of a list, or what's behind the panel would show through it.
    // panel: opacity of the panel, which the canvas already has over the image.
    Melt melt = {};
    float panel = 0;
    // Pictures of a video have the same number, so they share a texture. 0 for any other image.
    int stream = 0;
    float seen(float px, float py) const {
        const float left = melt.seen(px, py);
        return left / std::max(1e-4f, 1 - panel * (1 - left));
    }
};

struct Sheet {
    Image image;
    int w = 0, h = 0, columns = 1;
    std::vector<int> frames;
    bool load(const std::string& asset);  // Path inside assets, like "sprites/catui_pet/guide".
    int count() const { return int(frames.size()); }
};

// Small and Big: capitals of 5 and 10 pixels. Thin: 5 pixels with thin strokes. Cased: 7 pixels,
// the only one with lowercase, for what is typed. CasedBig: the same at 14.
enum class Font { Small, Big, Thin, Cased, CasedBig };

// Image shown behind the canvas wherever it's transparent: the waves or the player's
// wallpaper. It repeats, and can move in window pixels without redrawing the canvas.
struct Backdrop {
    // Null for none. When `fine` is set, this is a low resolution copy.
    const Image* picture = nullptr;
    uint64_t serial = 0;  // Changes whenever the image does, like on every frame of a video.
    float x = 0, y = 0;
    // High resolution wallpaper, scaled to fill the window. u0..v1 is the visible part, see
    // cover_fit.
    std::shared_ptr<const Image> fine;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    // Changes when adaptive text should be checked again. 0 uses `serial`.
    uint64_t text_serial = 0;
    int shift(float moved, float scale) const { return int(std::floor(moved * scale)); }
    bool on() const { return picture && !picture->empty(); }
};

class Canvas {
public:
    void resize(int w, int h);
    int w() const { return image_.w; }
    int h() const { return image_.h; }
    const Image& image() const { return image_; }
    Rect bounds() const { return {0, 0, w(), h()}; }
    void set_clip(const Rect& r) { clip_ = intersect(r, bounds()); }
    void reset_clip() { clip_ = bounds(); }
    Rect clip() const { return clip_; }

    void clear(Color c);
    void erase(const Rect& r);  // Makes it transparent.
    bool open_in(const Rect& r) const;  // True if everything inside is transparent.
    // Replaces all pixels with an image of the same size, without any fine images.
    void restore(const Image& whole);
    struct Kept {  // Snapshot of the canvas, including fine images.
        Image image, small;
        std::vector<uint8_t> holes;
        std::vector<Fine> fines;
        size_t count = 0;
        std::vector<Glass> glasses;
    };
    // kept.image is empty if there is nothing to restore.
    Kept keep() const { return {image_, small_, holes_, fines_, hole_count_, glasses_}; }
    void restore(const Kept& kept);
    // Opaque colors and 0 (transparent) replace the pixels, others are blended.
    void fill(const Rect& r, Color c);
    void fill_round(const Rect& r, Color c, int radius);
    void circle(int cx, int cy, int radius, Color c);
    // Fades everything towards a color. Whatever is below the canvas is covered with a translucent
    // layer.
    void dim(Color c, float amount);
    void dim(Color c, float amount, const Rect& r, int radius);  // Only inside a rounded rectangle.
    void glow(Color c, int cx, int cy, int reach_x, int reach_y, float amount);
    void blit(const Image& src, const Rect& from, int x, int y);
    void blend(const Image& src, int x, int y, float alpha = 1);
    void blend(const Image& src, const Rect& to, float alpha = 1);
    // Fades towards the pixels of src, including their alpha.
    void toward(const Image& src, int x, int y, float amount);
    void toward(const Image& src, int x, int y, const std::vector<float>& amounts);  // One for each column.
    void picture(const Image& src, const Rect& r, int radius, float zoom, float dx, float dy, float alpha = 1);
    // Draws the area r of src in the same place, scaled around its center.
    void stretch(const Image& src, const Rect& r, float size, float tall, float down, float alpha);
    void stretch(const Canvas& src, const Rect& r, float size, float tall, float down, float alpha);
    // Draws a high resolution image (Fine), like `picture`. small is a low resolution copy kept in
    // the canvas.
    void fine(std::shared_ptr<const Image> image, const Image& small, const Rect& r, int radius, float zoom, float dx, float dy, float alpha = 1,
              const Crop& crop = {}, int stream = 0);  // small must use the same crop. With a stream it's stretched to r.
    // Draws an image with transparency, like a logo, stretched to r. small must be the same size as
    // r.
    void fine_clear(std::shared_ptr<const Image> image, const Image& small, const Rect& r, float alpha = 1);
    const std::vector<Fine>& fines() const { return fines_; }
    // Prepares this canvas as a layer for the area r of `like`: same size, backdrop and glass, but
    // empty and clipped to r.
    void layer_of(const Canvas& like, const Rect& r);
    // Adds a glass panel, limited to the clip area. Cleared along with the fine images. behind
    // replaces the backdrop.
    void glass(const Rect& r, int radius, float alpha = 1, std::shared_ptr<const Image> behind = nullptr, const Rect& at = {});
    const std::vector<Glass>& glasses() const { return glasses_; }
    // Fades the glass panels and the fine images added after these, except those that already fade.
    void melt(size_t glasses, size_t fines, const Melt& melt, float panel);
    // For each pixel, 1 + the index of the fine image below it, or 0.
    const std::vector<uint8_t>& holes() const { return holes_; }
    void forget_fines();
    // Blurs a rounded area. amount is used for transitions, reach is the blur radius in pixels.
    void frost(const Rect& r, int radius, float amount = 1, int reach = 5);
    // Merges the backdrop and the low resolution copies of fine images into the canvas. Needed
    // before effects that read every pixel.
    void flatten();
    // Merges only the backdrop. Used to keep an image of a screen for one that has no backdrop.
    void put_backdrop();
    // Blurs the whole canvas. With keep_under only the canvas itself is blurred, not what's below
    // it.
    void blur(int size, bool keep_under = false);
    // Makes the transparent pixels of `before` transparent again, except for those of fine images.
    // Restores the hole for the game.
    void reopen(const Kept& before);
    // Animated two-color gradient that runs along the edge of a mask. A phase of 1 is a full turn.
    void shimmer(const Image& mask, int x, int y, Color a, Color b, float phase, float alpha = 1);
    // Draws an image rotated around its vertical axis, like a cover on a shelf. One side is near_h
    // tall and the other far_h. shade darkens it. If under >= 0, src is drawn as a reflection at
    // that distance below.
    void frame(const Sheet& sheet, int index, int x, int y, int scale = 1);
    void mask(const char* const* rows, int count, int x, int y, Color c);

    static int text_width(std::string_view utf8, Font font = Font::Small);
    void text(int x, int y, std::string_view utf8, Color c, Font font = Font::Small);
    void text_center(int cx, int y, std::string_view utf8, Color c, Font font = Font::Small);

    Backdrop backdrop;
    GlassLook glass_look;
    // Text and icons over the backdrop or glass switch to black or white for contrast, with a faint
    // outline. Decided for each letter. 0 disables it (Settings::adaptive_text).
    float adaptive = 0;
    // The frame is probably identical to the last one, like when only the game is visible, so
    // compare it before uploading.
    bool maybe_same = false;
    // Color blindness filter for the whole window, 0 for none (Settings::colorblind).
    int colorblind = 0;

private:
    // Color for something drawn at r, depending on what's behind it. rim is the outline color, or
    // transparent if it doesn't need one.
    Color adapt(const Rect& r, Color c, Color& rim) const;
    // Color seen at a pixel, including the canvases below. backdrop_seen is how much of it comes
    // from the backdrop, from 0 to 1.
    Color behind(int x, int y, float& backdrop_seen) const;
    const Canvas* under_ = nullptr;  // For layers: the canvas it will be drawn on (layer_of).
    // Draws an outline around the set pixels of a w x h mask.
    void rim_around(const Rect& r, const std::vector<uint8_t>& on, Color rim);
    // With `holes`, `hole` is called first for the closest pixel of src if it's over a fine image,
    // or `four` for four of them. If they return false, the pixels are drawn as any other.
    template <class Hole, class Four>
    void stretch_with(const Image& src, const uint8_t* holes, const Rect& r, float size, float tall, float down, float alpha, Hole hole, Four four);
    // A row of the backdrop, repeated along the canvas. Null if there is none.
    struct BackdropRow {
        const Color* row = nullptr;
        int w = 1, from = 0;
        Color at(int x) const {
            if (!row) return 0xff000000u;
            int i = x + from;
            while (i >= w) i -= w;
            return row[i] | 0xff000000u;
        }
    };
    BackdropRow backdrop_row(int y) const;
    void below_row(int x, int y, int n, Color* out) const;
    Color whole_at(size_t i, int x, const BackdropRow& under) const {
        const Color p = image_.px[i];
        return p >> 24 == 255 ? p : over(p, !fines_.empty() && holes_[i] ? small_.px[i] : under.at(x));
    }
    // Pixel including any fine image, with its alpha.
    Color own_at(size_t i, int x, const BackdropRow& under) const { return !fines_.empty() && holes_[i] ? whole_at(i, x, under) : image_.px[i]; }
    void dot(int x, int y, Color c);  // `fill` of a single pixel.
    void blur_own(int size);  // Opaque color, including the backdrop and any fine image.
    Color backdrop_at(int x, int y) const;
    Image image_, small_;  // small_ has the low resolution copies of the fine images.
    std::vector<uint8_t> holes_;  // Empty until a fine image is drawn.
    std::vector<Glass> glasses_;
    std::vector<Fine> fines_;  // Up to 255. After that the low resolution copy is used.
    size_t hole_count_ = 0;
    Rect clip_;
};
// Cuts the text with "..." to fit.
std::string ellipsis(std::string_view utf8, int width, Font font = Font::Small);
// Splits the text into lines. Words that don't fit are cut short, or broken for Font::Cased.
std::vector<std::string> wrap(std::string_view s, int width, Font font = Font::Small);
void drop_last_letter(std::string& s);  // Removes the last UTF-8 character.
void drop_first_letter(std::string& s);  // Removes the first UTF-8 character.

// Fades the ends of a scrolling list. Call `keep` before drawing the list and `draw` after it.
// Works with any background, since it restores the original pixels. above and below are the pixels
// hidden at each end. Set sides for horizontal lists.
class EdgeMelt {
public:
    void keep(const Canvas& c, const Rect& r);
    // most: depth of the fade.
    void draw(Canvas& c, int above, int below, bool sides = false, int most = 36) const;

private:
    Rect band_;
    Image behind_;
    // How many there were before the list was drawn, so only the new ones fade.
    size_t glasses_ = 0, fines_ = 0;
};

// Caches a drawing until its key changes. An empty key disables the cache.
class Still {
public:
    using Key = std::vector<int>;
    template <class Draw>
    void draw(Canvas& c, const Key& asked, Draw make) {
        // Text that adapts to the backdrop has to be redrawn when the backdrop changes.
        Key now = asked;
        if (!now.empty() && c.adaptive > 0 && c.backdrop.on())
            now.insert(now.end(), {int(c.backdrop.text_serial ? c.backdrop.text_serial : c.backdrop.serial), int(std::floor(c.backdrop.x / 8)), int(std::floor(c.backdrop.y / 8))});
        if (!now.empty() && now == is_) return c.restore(kept_);
        make();
        is_ = now;
        if (!now.empty()) kept_ = c.keep();
    }
    void drop() { is_.clear(); }

private:
    Key is_;
    Canvas::Kept kept_;
};

}  // namespace catui
