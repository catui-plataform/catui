// A layer of the system under the window, for a core that gives its pictures to it directly
// (catui_libretro.h). The window has a hole where it is (Frame::below). Android 10 and later.
#pragma once
#include <cstdint>

#include "session/session.hpp"

namespace catui {

#ifdef __ANDROID__
class Underlay {
public:
    ~Underlay() { close(); }
    // The ASurfaceControl, or null if the device doesn't support it. Main thread.
    void* surface();
    // Call it before giving the core its surface, every time. It may use the one it was given before until then,
    // from threads of its own.
    void core_asks();
    // The next surface will be a new one. For a pause: Android may make another window meanwhile, and it can
    // have the address of the old one.
    void renew();
    // Where the pictures, of this size, are shown in the window. In pixels.
    void place(int width, int height, int x, int y, int w, int h);
    // A small part of the interface between the game and the window, written by the processor: anything we
    // draw with OpenGL stops the game on the graphics card for a moment. The window needs a hole there too.
    // from: 0xAABBGGRR, w x h, shown at `to` in pixels of the window. null hides it. False if it isn't supported.
    bool patch(const uint32_t* from, int stride, int w, int h, const Session::Place& to);
    void close();

private:
    void drop_patch();
    void close_window();
    void* window_ = nullptr;  // the one it was made for, Android can replace it
    void* surface_ = nullptr;
    void* over_ = nullptr;  // of the patch
    void *old_ = nullptr, *older_ = nullptr;  // of a window that is gone, until the core has the new one
    void* buffers_[3] = {};
    int next_ = 0, buffer_w_ = 0, buffer_h_ = 0;
    bool shown_ = false;
    int at_[6] = {};
};
#else
class Underlay {
public:
    void* surface() { return nullptr; }
    void core_asks() {}
    void renew() {}
    void place(int, int, int, int, int, int) {}
    bool patch(const uint32_t*, int, int, int, const Session::Place&) { return false; }
    void close() {}
};
#endif

}  // namespace catui
