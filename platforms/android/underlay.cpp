#include "session/underlay.hpp"

#include <SDL3/SDL_video.h>
#include <android/hardware_buffer.h>
#include <android/native_window.h>
#include <android/rect.h>
#include <dlfcn.h>

#include <algorithm>
#include <iterator>
#include <utility>

#include "core/platform.hpp"

namespace catui {
namespace {

// Newer than the oldest Android CATui runs on.
struct System {
    void* (*create_control)(ANativeWindow* parent, const char* name);
    void (*release_control)(void* surface);
    void* (*create)();
    void (*destroy)(void* transaction);
    void (*apply)(void* transaction);
    void (*reparent)(void* transaction, void* surface, void* parent);
    void (*set_order)(void* transaction, void* surface, int32_t z);
    void (*set_visibility)(void* transaction, void* surface, int8_t visible);
    void (*set_transparency)(void* transaction, void* surface, int8_t transparency);
    void (*set_buffer)(void* transaction, void* surface, AHardwareBuffer* buffer, int fence);
    void (*set_geometry)(void* transaction, void* surface, const ARect& from, const ARect& to, int32_t transform);

    System() {
        void* const library = dlopen("libandroid.so", RTLD_NOW);
        const auto get = [&](auto& f, const char* name) { f = reinterpret_cast<std::decay_t<decltype(f)>>(dlsym(library, name)); };
        get(create_control, "ASurfaceControl_createFromWindow"), get(release_control, "ASurfaceControl_release");
        get(create, "ASurfaceTransaction_create"), get(destroy, "ASurfaceTransaction_delete"), get(apply, "ASurfaceTransaction_apply");
        get(reparent, "ASurfaceTransaction_reparent"), get(set_order, "ASurfaceTransaction_setZOrder");
        get(set_visibility, "ASurfaceTransaction_setVisibility"), get(set_transparency, "ASurfaceTransaction_setBufferTransparency");
        get(set_buffer, "ASurfaceTransaction_setBuffer"), get(set_geometry, "ASurfaceTransaction_setGeometry");
    }
    bool works() const {
        return create_control && release_control && create && destroy && apply && reparent && set_order && set_visibility && set_transparency && set_buffer && set_geometry;
    }
};
const System& android() {
    static const System all;
    return all;
}

template <class Change>
void change(Change with) {
    void* const transaction = android().create();
    with(transaction);
    android().apply(transaction);
    android().destroy(transaction);
}

}  // namespace

void* Underlay::surface() {
    if (!android().works()) return nullptr;
    SDL_Window* const top = SDL_GL_GetCurrentWindow();
    void* const window = top ? SDL_GetPointerProperty(SDL_GetWindowProperties(top), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr) : nullptr;
    if (window != window_) renew();
    if (!window || surface_) return surface_;
    window_ = window;
    surface_ = android().create_control(static_cast<ANativeWindow*>(window), "CATui game");
    if (!surface_) return log("no layer for the game under the window"), nullptr;
    change([&](void* t) {
        android().set_order(t, surface_, -2);
        android().set_transparency(t, surface_, 2);  // opaque
        android().set_visibility(t, surface_, 1);
    });
    return surface_;
}

void Underlay::place(int width, int height, int x, int y, int w, int h) {
    const int at[] = {width, height, x, y, w, h};
    if (!surface_ || std::equal(std::begin(at), std::end(at), at_)) return;
    std::copy(std::begin(at), std::end(at), at_);
    change([&](void* t) { android().set_geometry(t, surface_, ARect{0, 0, width, height}, ARect{x, y, x + w, y + h}, 0); });
}

bool Underlay::patch(const uint32_t* from, int stride, int w, int h, const Session::Place& to) {
    if (!surface_) return false;
    if (!from || w < 1 || h < 1 || to.w < 1 || to.h < 1) {
        if (shown_) change([&](void* t) { android().set_visibility(t, over_, 0); });
        return shown_ = false, true;
    }
    if (!over_) {
        over_ = android().create_control(static_cast<ANativeWindow*>(window_), "CATui patch");
        if (!over_) return false;
        // Under the window, like the game: Android can then join the two in one step.
        change([&](void* t) { android().set_order(t, over_, -1); });
    }
    if (buffer_w_ != to.w || buffer_h_ != to.h) {
        drop_patch();
        AHardwareBuffer_Desc about{};
        about.width = uint32_t(buffer_w_ = to.w), about.height = uint32_t(buffer_h_ = to.h), about.layers = 1;
        about.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
        about.usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
        for (void*& b : buffers_)
            if (AHardwareBuffer_allocate(&about, reinterpret_cast<AHardwareBuffer**>(&b)) != 0) return b = nullptr, drop_patch(), false;
    }
    // Changed a few times per second, so the oldest of three isn't on the screen anymore.
    auto* const buffer = static_cast<AHardwareBuffer*>(buffers_[next_ = (next_ + 1) % 3]);
    AHardwareBuffer_Desc real{};
    AHardwareBuffer_describe(buffer, &real);
    void* memory = nullptr;
    if (AHardwareBuffer_lock(buffer, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, nullptr, &memory) != 0) return false;
    int last = -1;
    for (int y = 0; y < to.h; ++y) {
        auto* const line = static_cast<uint32_t*>(memory) + size_t(y) * real.stride;
        const int row = y * h / to.h;
        if (row == std::exchange(last, row)) {
            std::copy_n(line - real.stride, to.w, line);
            continue;
        }
        for (int x = 0; x < to.w; ++x) {
            const uint32_t c = from[size_t(row) * size_t(stride) + size_t(x * w / to.w)], a = c >> 24;
            const auto times = [&](int shift) { return ((c >> shift & 0xff) * a + 127) / 255 << shift; };  // Android wants it premultiplied
            line[x] = a == 255 ? c : a << 24 | times(16) | times(8) | times(0);
        }
    }
    int fence = -1;
    AHardwareBuffer_unlock(buffer, &fence);
    change([&](void* t) {
        android().set_buffer(t, over_, buffer, fence);
        android().set_geometry(t, over_, ARect{0, 0, buffer_w_, buffer_h_}, ARect{to.x, to.y, to.x + to.w, to.y + to.h}, 0);
        if (!shown_) android().set_visibility(t, over_, 1);
    });
    return shown_ = true;
}

void Underlay::drop_patch() {
    for (void*& b : buffers_)
        if (b) AHardwareBuffer_release(static_cast<AHardwareBuffer*>(std::exchange(b, nullptr)));
    buffer_w_ = buffer_h_ = 0;
}

void Underlay::core_asks() {
    if (older_) android().release_control(older_);
    older_ = std::exchange(old_, nullptr);
}

void Underlay::renew() {
    if (surface_ && !old_) old_ = std::exchange(surface_, nullptr);
    close_window();
}

void Underlay::close() {
    close_window();
    core_asks(), core_asks();
}

void Underlay::close_window() {
    if (over_) {
        change([&](void* t) { android().reparent(t, over_, nullptr); });
        android().release_control(over_);
    }
    drop_patch(), over_ = nullptr, shown_ = false;
    if (surface_) {
        change([&](void* t) { android().reparent(t, surface_, nullptr); });
        android().release_control(surface_);
    }
    window_ = surface_ = nullptr;
    std::fill(std::begin(at_), std::end(at_), 0);
}

}  // namespace catui
