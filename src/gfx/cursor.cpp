#include "gfx/cursor.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace catui {

static constexpr const char* arrow[] = {
    "o........",
    "oo.......",
    "o#o......",
    "o##o.....",
    "o###o....",
    "o####o...",
    "o#####o..",
    "o######o.",
    "o###oooo.",
    "o#oo.....",
    "oo.......",
};
static constexpr const char* hand[] = {
    "..oo......",
    ".o##o.....",
    ".o##o.....",
    ".o##ooo...",
    ".o##o#ooo.",
    "oo##o#o#oo",
    "o########o",
    "o########o",
    ".o#######o",
    "..o#####o.",
    "...ooooo..",
};

struct Shape {
    const char* const* rows;
    int w, h;
    int tip_x, tip_y;
};
static constexpr Shape shapes[] = {
    {arrow, 9, sizeof arrow / sizeof *arrow, 0, 0},
    {hand, 10, sizeof hand / sizeof *hand, 2, 0},
};
static const Shape& shape_of(Pointer pointer) { return shapes[size_t(pointer)]; }

static Image cursor_picture(const Shape& shape, int scale, Color fill, Color rim) {
    scale = std::max(scale, 1);
    Image out(shape.w * scale, shape.h * scale);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            char p = shape.rows[y / scale][x / scale];
            out.at(x, y) = p == '#' ? fill : p == 'o' ? rim : 0;
        }
    return out;
}

void put_cursor(Image& out, Pointer pointer, int x0, int y0, int scale, Color fill, Color rim) {
    const Shape& shape = shape_of(pointer);
    const Image image = cursor_picture(shape, scale, fill, rim);
    x0 -= shape.tip_x * std::max(scale, 1), y0 -= shape.tip_y * std::max(scale, 1);
    for (int y = std::max(0, -y0); y < image.h && y0 + y < out.h; ++y)
        for (int x = std::max(0, -x0); x < image.w && x0 + x < out.w; ++x)
            if (image.at(x, y) >> 24) out.at(x0 + x, y0 + y) = image.at(x, y);
}

// Centers the shape at `size` on the position it has at `base`, with room for base + 1. tip returns
// the hotspot at `base`.
static Image framed(const Shape& shape, int base, int size, Color fill, Color rim, int& tip_x, int& tip_y) {
    const int around_x = (shape.w + 1) / 2, around_y = (shape.h + 1) / 2;
    const int w = shape.w * base, h = shape.h * base;
    tip_x = around_x + shape.tip_x * base, tip_y = around_y + shape.tip_y * base;
    Image out(w + 2 * around_x, h + 2 * around_y);
    const Image image = cursor_picture(shape, size, fill, rim);
    const int x0 = around_x + (w - image.w) / 2, y0 = around_y + (h - image.h) / 2;
    for (int y = 0; y < image.h; ++y)
        for (int x = 0; x < image.w; ++x)
            if (x0 + x >= 0 && y0 + y >= 0 && x0 + x < out.w && y0 + y < out.h) out.at(x0 + x, y0 + y) = image.at(x, y);
    return out;
}

static SDL_Surface* picture(const Shape& shape, int base, int size, Color fill, Color rim, int& tip_x, int& tip_y) {
    const Image image = framed(shape, base, size, fill, rim, tip_x, tip_y);
    SDL_Surface* s = SDL_CreateSurface(image.w, image.h, SDL_PIXELFORMAT_RGBA32);
    if (!s) return nullptr;
    for (int y = 0; y < s->h; ++y)
        std::memcpy(static_cast<uint8_t*>(s->pixels) + size_t(y) * s->pitch, &image.px[size_t(y) * image.w], size_t(image.w) * 4);
    return s;
}

SDL_Cursor* Cursor::made(SDL_Window* window, int size) {
    std::vector<SDL_Cursor*>& sizes = sizes_[size_t(pointer_)];
    if (sizes.size() <= size_t(size)) sizes.resize(size_t(size) + 1, nullptr);
    if (SDL_Cursor* kept = sizes[size_t(size)]) return kept;
    const Shape& shape = shape_of(pointer_);
    // SDL expects the image in points, so add a high resolution version on high DPI screens.
    const float density = std::max(SDL_GetWindowPixelDensity(window), 0.01f);
    const int points = std::max(1, int(std::lround(float(size) / density))), base = std::max(1, int(std::lround(float(scale_) / density)));
    int tip_x = 0, tip_y = 0, unused_x = 0, unused_y = 0;
    SDL_Surface* s = picture(shape, base, points, fill_, rim_, tip_x, tip_y);
    if (!s) return nullptr;
    if (points != size || base != scale_)
        if (SDL_Surface* sharp = picture(shape, scale_, size, fill_, rim_, unused_x, unused_y)) {
            SDL_AddSurfaceAlternateImage(s, sharp);
            SDL_DestroySurface(sharp);
        }
    SDL_Cursor* cursor = SDL_CreateColorCursor(s, tip_x, tip_y);
    SDL_DestroySurface(s);
    return sizes[size_t(size)] = cursor;
}

void Cursor::set(SDL_Window* window, bool shown, Pointer pointer, int scale, Color fill, Color rim, double time) {
    scale = std::max(scale, 1);
    // Keep the size while hiding, the new screen may use another scale (like the boot).
    if (!shown && scale_) scale = scale_;
    if (scale != scale_ || fill != fill_ || rim != rim_) {
        drop();
        size_ = -1, scale_ = scale, fill_ = fill, rim_ = rim;
    }
    if (shown != shown_) shown_ = shown, since_ = time;
    const float k = since_ < 0 ? 1 : float(time - since_) / (shown ? 0.2f : 0.08f);
    int size = shown ? scale : 0;
    // Pops in when shown, and grows slightly before disappearing when hidden.
    if (k < 1) size = shown ? (k < 0.35f ? std::max(1, scale / 2) : k < 0.7f ? scale + 1 : scale) : scale + 1;
    if (size == size_ && pointer == pointer_) return;
    pointer_ = pointer;
    if (size_ <= 0 && size > 0) SDL_ShowCursor();
    if (size == 0) SDL_HideCursor();
    else if (SDL_Cursor* c = made(window, size)) SDL_SetCursor(c);
    size_ = size;
}

void Cursor::drop() {
    for (std::vector<SDL_Cursor*>& sizes : sizes_) {
        for (SDL_Cursor* c : sizes)
            if (c) SDL_DestroyCursor(c);
        sizes.clear();
    }
}

Cursor::~Cursor() { drop(); }

}  // namespace catui
