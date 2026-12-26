// Mouse cursor, drawn at the size of the canvas pixels. Uses the system cursor with our own image,
// so it has no added latency.
#pragma once
#include <vector>

#include "gfx/canvas.hpp"

struct SDL_Window;
struct SDL_Cursor;

namespace catui {

enum class Pointer { Arrow, Hand };  // Hand is used over anything clickable (Spots::hand).

void put_cursor(Image& out, Pointer pointer, int x, int y, int scale, Color fill, Color rim);

class Cursor {
public:
    ~Cursor();
    // Only creates new images if the scale or colors change. time is the app time, used for the
    // show and hide animation.
    void set(SDL_Window* window, bool shown, Pointer pointer, int scale, Color fill, Color rim, double time);

private:
    // Cached cursor for the current pointer at a pixel size.
    SDL_Cursor* made(SDL_Window* window, int size);
    void drop();
    std::vector<SDL_Cursor*> sizes_[2];  // For each Pointer, by pixel size from 1 to scale + 1.
    Pointer pointer_ = Pointer::Arrow;
    int scale_ = 0, size_ = 0;  // size_ is the current size, 0 when hidden.
    bool shown_ = false;
    double since_ = -1;
    Color fill_ = 0, rim_ = 0;
};

}  // namespace catui
