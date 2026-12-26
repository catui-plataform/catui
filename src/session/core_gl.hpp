// OpenGL for the libretro cores that draw with the graphics card (RETRO_ENVIRONMENT_SET_HW_RENDER).
// Each core gets a context of its own, so it can't disturb the interface, sharing textures with the
// one of the window. Only uses SDL, so it's the same on every system.
#pragma once
#include <cstdint>
#include <vector>

#include "libretro.h"
#include "session/session.hpp"

struct SDL_Window;

namespace catui {

class CoreGl {
public:
    CoreGl() = default;
    CoreGl(const CoreGl&) = delete;
    CoreGl& operator=(const CoreGl&) = delete;
    ~CoreGl();
    static unsigned preferred();  // retro_hw_context_type
    // Called while the core loads the game. Returns false for APIs we don't have, like Vulkan.
    bool ask(retro_hw_render_callback& callback);
    bool asked() const { return asked_; }
    bool ready() const { return context_; }
    // Creates the context. Call it on the main thread, before the first frame.
    bool start(int most_w, int most_h);
    void resize(int most_w, int most_h);
    // Shuts the core's side down. Call it before unloading the game.
    void stop();

    // Makes the core's context current while it exists. Does nothing for cores that don't use it.
    class Inside {
    public:
        explicit Inside(const CoreGl& gl);
        ~Inside();
        Inside(const Inside&) = delete;
        Inside& operator=(const Inside&) = delete;

    private:
        bool in_ = false;
        SDL_Window* window_ = nullptr;
        void* context_ = nullptr;
    };

    // Takes the frame the core has just drawn. The rest needs to be inside too.
    void take(int w, int h);
    const GpuImage* image() const { return shared_ && image_.gl ? &image_ : nullptr; }
    void read(std::vector<uint32_t>& pixels) const;  // Slow.

private:
    struct Functions;
    void make_target();
    void drop_target();
    static CoreGl* active_;  // The callbacks have no user data.
    retro_hw_render_callback callback_{};
    bool asked_ = false, shared_ = false;
    void* context_ = nullptr;
    SDL_Window *own_ = nullptr, *surface_ = nullptr;
    const Functions* gl_ = nullptr;
    int most_w_ = 0, most_h_ = 0;
    // What the core draws to, and the visible part of it with the first row at the top.
    uint32_t target_ = 0, color_ = 0, depth_ = 0, out_ = 0;
    int w_ = 0, h_ = 0;
    GpuImage image_;
};

}  // namespace catui
