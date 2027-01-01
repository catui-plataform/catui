// Draws the canvas and the game to the window with OpenGL 3.3 (ES 3.0 on Android).
#pragma once
#include <algorithm>
#include <cmath>
#include <array>
#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "gfx/filters.hpp"
#include "gfx/frame_gen.hpp"
#include "session/session.hpp"

struct SDL_Window;

namespace catui {

// Scaling of the canvas. It always has about `lines` rows, and its width follows the window. The
// scale is an integer for common resolutions (720p, 1080p, 1440p and 2160p with 360 lines). For
// anything else pixels stay square and only their edges are blended.
struct Layout {
    float scale = 1;
    int w = 1, h = 1;
    int whole() const { return std::max(1, int(std::lround(scale))); }
    int to_window(int canvas_px) const { return int(std::lround(float(canvas_px) * scale)); }
    Rect to_window(const Rect& r) const { return {to_window(r.x), to_window(r.y), to_window(r.right()) - to_window(r.x), to_window(r.bottom()) - to_window(r.y)}; }
};
Layout canvas_layout(int window_w, int window_h, int lines);
// Adjust: the whole picture, up to `size` percent of the screen (kFitSizes), using integer scaling for
// common aspect ratios of small games. Below 100 it's a panel with rounded corners. Fill: stretched to
// the whole screen.
enum class Fit { Adjust, Fill };
struct FitSizes {
    // 80 is the large panel of the Godot version (390 x 291 at 640 x 360).
    int least = 40, most = 100, step = 5, fallback = 80;
};
inline constexpr FitSizes kFitSizes{};
Rect place_game(const Frame& frame, Fit fit, int size, int canvas_w, int canvas_h);
bool is_rounded(Fit fit, int size);

class Presenter {
public:
    Presenter();
    bool init(SDL_Window* window);
    // game_at is the position of the game in canvas pixels (place_game). filter is its screen
    // filter.
    // Sends a fine image to the graphics card before it's drawn.
    void prepare(const std::shared_ptr<const Image>& image) { send(image); }
    void draw(const Canvas& canvas, const Layout& layout, const Frame* game, const Rect& game_at, int window_w, int window_h, const GameFilter& filter = {},
              // made: frame generation settings. refresh: refresh rate of the monitor.
              // patch: part of the canvas shown by the system too (Session::show_patch), empty if none.
              const FrameGenLook& made = {}, double refresh = 60, const Rect& patch = {});
    const FrameGenState& frame_gen() const { return made_state_; }
    // wait: for the next refresh of the monitor.
    void swap(bool wait = true);
    Image read_back(int window_w, int window_h);
    // A small copy of a game on the graphics card (live_size). It takes a moment to arrive, so this
    // returns the one asked for last time, or an empty image. Call it between draw and swap.
    Image peek(const Frame& game);
    const std::string& renderer() const { return renderer_; }
    ~Presenter();

private:
    SDL_Window* window_ = nullptr;
    void* context_ = nullptr;
    bool waits_ = true;
    // Canvas, game, backdrop, and the fine image index of each pixel.
    uint32_t program_ = 0, vao_ = 0, textures_[4] = {};
    // Color blindness filter. The frame is rendered to post_ first and then drawn to the window.
    // target_ is the current framebuffer, 0 for the window.
    uint32_t post_ = 0, post_fbo_ = 0, target_ = 0;
    std::vector<Color> sent_;  // Last canvas uploaded, to skip identical frames.
    Rect post_size_;
    int u_rect_ = -1, u_size_ = -1, u_sharp_ = -1, u_backdrop_ = -1, u_place_ = -1, u_part_ = -1, u_index_ = -1, u_clear_ = -1, u_dalton_ = -1, u_band_ = -1, u_melt_ = -1, u_panel_ = -1, u_crisp_ = -1;
    std::string renderer_;
    uint64_t game_serial_ = ~0ull, backdrop_serial_ = ~0ull;
    bool backdrop_fine_ = false;  // The backdrop texture uses linear filtering (wallpaper).
    Rect sizes_[4];
    struct Turn {
        uint32_t texture = 0;
        Rect size;
    };
    Turn turns_[2][2];  // Rotating textures for the canvas and the game.
    struct Picture {
        std::shared_ptr<const Image> image;
        uint32_t texture = 0;
        uint64_t used = 0;
    };
    struct Sent {  // Texture of a fine image. Reused for another once nobody has the image.
        std::weak_ptr<const Image> image;
        uint32_t texture = 0;
        uint64_t used = 0;
        int w = 0, h = 0;
        int stream = 0;  // Fine::stream
    };
    std::vector<Sent> pictures_;
    Sent& send(const std::shared_ptr<const Image>& image);
    Sent& stream(const Fine& f);
    std::vector<Picture> owns_;  // Custom backgrounds of glass panels (Glass::behind).
    uint64_t owns_frame_ = 0;
    // Canvas content below each translucent fine image, updated every frame.
    std::vector<uint32_t> unders_;
    uint64_t frame_ = 0;
    void draw_fines(const Canvas& canvas, const Layout& l, int ww, int wh);
    // backdrop: whether to update the blurred backdrop.
    void draw_glass(const Canvas& canvas, const Layout& l, int ww, int wh, const std::function<void()>& backdrop);
    uint32_t peek_fbo_[2] = {}, peek_[2] = {}, peek_pixels_ = 0;
    Rect peek_size_[2], peek_asked_;
    uint32_t plain_ = 0;
    int u_plain_rect_ = -1, u_plain_part_ = -1;
    // Glass shaders, and the blurred backdrop at half resolution.
    uint32_t blur_ = 0, glass_ = 0, fbo_[2] = {}, blurred_[2] = {};
    struct {
        int blur_rect = -1, step = -1, window = -1, kind = -1, shadow = -1, rect = -1, box = -1, clip = -1, shape = -1, own = -1, band = -1, melt = -1;
    } u_glass_;
    Rect blur_size_;
    struct Imported {
        uint64_t id = 0, used = 0;
        void* image = nullptr;
        uint32_t texture = 0;
    };
    Imported imported_[4];
    uint64_t uses_ = 0;
    uint32_t gpu_texture(const Frame& game);  // Returns 0 if it can't be imported.
    struct Filter {  // Compiled on first use. 0 if it failed, so we don't try again.
        std::string id;
        uint32_t program = 0;
        int u_rect = -1, u_game = -1, u_screen = -1, u_strength = -1, u_time = -1;
    };
    std::vector<Filter> filters_;
    // Returns nullptr if it doesn't exist or failed to compile.
    Filter* filter(const std::string& id);
    void forget(Imported& i);
    struct Between;
    std::unique_ptr<Between> between_;
    FrameGenState made_state_;
};

// Width of the refraction area of liquid glass, in window pixels.
inline float glass_rim(float w, float h, float scale) { return std::max(1.f, std::min(10 * scale, std::min(w, h) * 0.3f)); }

// Correction for color blindness (1 protanopia, 2 deuteranopia, 3 tritanopia), using Fidaner's
// daltonization. Returns a row-major matrix for linear RGB, identity for 0.
std::array<float, 9> daltonize(int kind);
Image compose(const Canvas& canvas, const Layout& layout, const Frame* game, const Rect& game_at, int window_w, int window_h);

}  // namespace catui
