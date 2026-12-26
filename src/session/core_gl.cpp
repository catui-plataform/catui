#include "session/core_gl.hpp"

#include <GL/glcorearb.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "core/platform.hpp"

#if defined(__linux__) && !defined(__ANDROID__)
// Cores built with GLEW, like PPSSPP, find OpenGL through GLX and give up if there is no X11 display,
// even though the functions they got work with EGL too. CATui always uses EGL, so these take the
// place of the ones in libGL (see platforms/linux/platform.cmake) and tell GLEW what it wants to hear.
extern "C" {
void* glXGetProcAddressARB(const unsigned char* name) {
    const char* const n = reinterpret_cast<const char*>(name);
    if (std::strcmp(n, "glXGetCurrentDisplay") == 0) {
        static int display;
        return reinterpret_cast<void*>(+[]() -> void* { return &display; });
    }
    return reinterpret_cast<void*>(SDL_GL_GetProcAddress(n));
}
void* glXGetProcAddress(const unsigned char* name) { return glXGetProcAddressARB(name); }
int glXQueryVersion(void*, int* major, int* minor) { return *major = 1, *minor = 4, 1; }
const char* glXGetClientString(void*, int) { return ""; }
}
#endif

namespace catui {

// Everything is in OpenGL 3.0 and OpenGL ES 3.0.
#define CORE_GL_FUNCTIONS(X) \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
    X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage) X(PFNGLGENTEXTURESPROC, GenTextures) X(PFNGLDELETETEXTURESPROC, DeleteTextures) \
    X(PFNGLBINDTEXTUREPROC, BindTexture) X(PFNGLTEXIMAGE2DPROC, TexImage2D) X(PFNGLTEXPARAMETERIPROC, TexParameteri) X(PFNGLGETINTEGERVPROC, GetIntegerv) \
    X(PFNGLISENABLEDPROC, IsEnabled) X(PFNGLENABLEPROC, Enable) X(PFNGLDISABLEPROC, Disable) X(PFNGLCLEARPROC, Clear) X(PFNGLCLEARCOLORPROC, ClearColor) \
    X(PFNGLFLUSHPROC, Flush) X(PFNGLREADPIXELSPROC, ReadPixels) X(PFNGLPIXELSTOREIPROC, PixelStorei) X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLGETSTRINGPROC, GetString)

struct CoreGl::Functions {
#define X(type, name) type name = nullptr;
    CORE_GL_FUNCTIONS(X)
#undef X
    bool load() {
        bool all = true;
#define X(type, name) all &= (name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name))) != nullptr;
        CORE_GL_FUNCTIONS(X)
#undef X
        return all;
    }
};

CoreGl* CoreGl::active_ = nullptr;

unsigned CoreGl::preferred() {
#ifdef __ANDROID__
    return RETRO_HW_CONTEXT_OPENGLES3;
#else
    return RETRO_HW_CONTEXT_OPENGL_CORE;
#endif
}

bool CoreGl::ask(retro_hw_render_callback& callback) {
#ifdef __ANDROID__  // SDL needs the activity, and the processes that make the covers have none.
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return false;
#endif
    switch (callback.context_type) {
#ifndef __ANDROID__
        case RETRO_HW_CONTEXT_OPENGL:
        case RETRO_HW_CONTEXT_OPENGL_CORE:
#endif
#ifndef _WIN32  // Drivers for Windows only have the full OpenGL.
        case RETRO_HW_CONTEXT_OPENGLES2:
        case RETRO_HW_CONTEXT_OPENGLES3:
        case RETRO_HW_CONTEXT_OPENGLES_VERSION:
#endif
            break;
        default: return false;
    }
    callback.get_current_framebuffer = [] { return active_ ? uintptr_t(active_->target_) : 0; };
    callback.get_proc_address = [](const char* name) { return reinterpret_cast<retro_proc_address_t>(SDL_GL_GetProcAddress(name)); };
    callback_ = callback, asked_ = true, active_ = this;
    return true;
}

bool CoreGl::start(int most_w, int most_h) {
    if (context_) return true;
    SDL_Window* const window = SDL_GL_GetCurrentWindow();
    const SDL_GLContext before = SDL_GL_GetCurrentContext();
    if (!SDL_WasInit(SDL_INIT_VIDEO)) {  // Tests, screenshots and covers run without a window.
#ifdef __linux__
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
#endif
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return log("core: no video: %s", SDL_GetError()), false;
    }
    int profile = SDL_GL_CONTEXT_PROFILE_ES, major = 3, minor = 0;
    switch (callback_.context_type) {
        // Without a version, get the newest one with the old functions.
        case RETRO_HW_CONTEXT_OPENGL: profile = SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, major = 2, minor = 1; break;
        case RETRO_HW_CONTEXT_OPENGL_CORE: profile = SDL_GL_CONTEXT_PROFILE_CORE, major = int(callback_.version_major), minor = int(callback_.version_minor); break;
        case RETRO_HW_CONTEXT_OPENGLES_VERSION: major = std::max(3, int(callback_.version_major)), minor = major == 3 ? int(callback_.version_minor) : 0; break;
        default: break;
    }
    if (profile == SDL_GL_CONTEXT_PROFILE_CORE && (major < 3 || (major == 3 && minor < 3))) major = 3, minor = 3;

    const std::pair<SDL_GLAttr, int> wants[] = {{SDL_GL_CONTEXT_PROFILE_MASK, profile}, {SDL_GL_CONTEXT_MAJOR_VERSION, major}, {SDL_GL_CONTEXT_MINOR_VERSION, minor},
                                                {SDL_GL_SHARE_WITH_CURRENT_CONTEXT, before != nullptr}};
    int was[std::size(wants)] = {};
    for (size_t i = 0; i < std::size(wants); ++i) SDL_GL_GetAttribute(wants[i].first, &was[i]), SDL_GL_SetAttribute(wants[i].first, wants[i].second);
    SDL_Window* host = window;
#ifndef __ANDROID__  // Android only has one window.
    host = own_ = SDL_CreateWindow("CATui core", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
#endif
    SDL_GLContext made = host ? SDL_GL_CreateContext(host) : nullptr;
    shared_ = made && before;
    if (!made && host && before) {  // Copy the frames through memory instead.
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        made = SDL_GL_CreateContext(host);
    }
    const std::string why = made ? "" : SDL_GetError();
    for (size_t i = 0; i < std::size(wants); ++i) SDL_GL_SetAttribute(wants[i].first, was[i]);
    auto* functions = new Functions;
    gl_ = functions;
    surface_ = host;
    if (!made || !functions->load()) {
        log("core: no OpenGL %d.%d (profile %d): %s", major, minor, profile, why.empty() ? SDL_GetError() : why.c_str());
        if (made) SDL_GL_DestroyContext(made);
        if (before) SDL_GL_MakeCurrent(window, before);
        return false;
    }
    context_ = made, most_w_ = std::max(1, most_w), most_h_ = std::max(1, most_h);
    log("core: %s, %s", reinterpret_cast<const char*>(gl_->GetString(GL_VERSION)), shared_ ? "shared" : "copied");
    make_target();
    if (callback_.context_reset) callback_.context_reset();
    if (before) SDL_GL_MakeCurrent(window, before);
    return true;
}

void CoreGl::make_target() {
    gl_->GenFramebuffers(1, &target_), gl_->GenTextures(1, &color_);
    gl_->BindTexture(GL_TEXTURE_2D, color_);
    gl_->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, most_w_, most_h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl_->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), gl_->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl_->BindTexture(GL_TEXTURE_2D, 0);
    gl_->BindFramebuffer(GL_FRAMEBUFFER, target_);
    gl_->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
    if (callback_.depth) {
        gl_->GenRenderbuffers(1, &depth_), gl_->BindRenderbuffer(GL_RENDERBUFFER, depth_);
        gl_->RenderbufferStorage(GL_RENDERBUFFER, callback_.stencil ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT16, most_w_, most_h_);
        gl_->FramebufferRenderbuffer(GL_FRAMEBUFFER, callback_.stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        gl_->BindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    if (const GLenum state = gl_->CheckFramebufferStatus(GL_FRAMEBUFFER); state != GL_FRAMEBUFFER_COMPLETE) log("core: the framebuffer is not complete (%x)", state);
    gl_->ClearColor(0, 0, 0, 1), gl_->Clear(GL_COLOR_BUFFER_BIT);
}

void CoreGl::drop_target() {
    if (target_) gl_->DeleteFramebuffers(1, &target_);
    if (color_) gl_->DeleteTextures(1, &color_);
    if (depth_) gl_->DeleteRenderbuffers(1, &depth_);
    target_ = color_ = depth_ = 0;
}

void CoreGl::resize(int most_w, int most_h) {
    if (!context_ || (most_w <= most_w_ && most_h <= most_h_)) return;
    most_w_ = std::max(most_w, most_w_), most_h_ = std::max(most_h, most_h_);
    drop_target(), make_target();
}

void CoreGl::take(int w, int h) {
    w = std::min(w, most_w_), h = std::min(h, most_h_);
    if (!context_ || w < 1 || h < 1) return;
    // The core may expect its state to be as it left it.
    GLint draw = 0, read = 0, texture = 0;
    gl_->GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw), gl_->GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    const bool scissor = gl_->IsEnabled(GL_SCISSOR_TEST);
    if (w != w_ || h != h_) {
        gl_->GetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        GLint unpack = 0;
        gl_->GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
        gl_->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        if (!out_) gl_->GenFramebuffers(1, &out_), gl_->GenTextures(1, &image_.gl);
        gl_->BindTexture(GL_TEXTURE_2D, image_.gl);
        gl_->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) gl_->TexParameteri(GL_TEXTURE_2D, filter, GL_LINEAR);
        for (const GLenum wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) gl_->TexParameteri(GL_TEXTURE_2D, wrap, GL_CLAMP_TO_EDGE);
        gl_->BindTexture(GL_TEXTURE_2D, GLuint(texture)), gl_->BindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(unpack));
        gl_->BindFramebuffer(GL_FRAMEBUFFER, out_);
        gl_->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image_.gl, 0);
        w_ = w, h_ = h;
    }
    if (scissor) gl_->Disable(GL_SCISSOR_TEST);
    gl_->BindFramebuffer(GL_READ_FRAMEBUFFER, target_), gl_->BindFramebuffer(GL_DRAW_FRAMEBUFFER, out_);
    const bool upwards = callback_.bottom_left_origin;
    gl_->BlitFramebuffer(0, 0, w, h, 0, upwards ? h : 0, w, upwards ? 0 : h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (scissor) gl_->Enable(GL_SCISSOR_TEST);
    gl_->BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw)), gl_->BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
    gl_->Flush();  // So the context of the window sees it.
}

void CoreGl::read(std::vector<uint32_t>& pixels) const {
    if (!out_) return;
    pixels.resize(size_t(w_) * size_t(h_));
    GLint read = 0, pack = 0, align = 4, row = 0;
    gl_->GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read), gl_->GetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    gl_->GetIntegerv(GL_PACK_ALIGNMENT, &align), gl_->GetIntegerv(GL_PACK_ROW_LENGTH, &row);
    gl_->BindBuffer(GL_PIXEL_PACK_BUFFER, 0), gl_->PixelStorei(GL_PACK_ALIGNMENT, 4), gl_->PixelStorei(GL_PACK_ROW_LENGTH, 0);
    gl_->BindFramebuffer(GL_READ_FRAMEBUFFER, out_);
    gl_->ReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    gl_->BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read)), gl_->BindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(pack));
    gl_->PixelStorei(GL_PACK_ALIGNMENT, align), gl_->PixelStorei(GL_PACK_ROW_LENGTH, row);
    for (uint32_t& p : pixels) p |= 0xff000000u;  // Cores leave anything in the alpha.
}

void CoreGl::stop() {
    if (!context_) return;
    if (callback_.context_destroy) callback_.context_destroy();
    callback_.context_destroy = nullptr;
}

CoreGl::~CoreGl() {
    if (context_) {
        {
            const Inside inside(*this);
            stop(), drop_target();
            if (out_) gl_->DeleteFramebuffers(1, &out_);
            if (image_.gl) gl_->DeleteTextures(1, &image_.gl);
        }
        SDL_GL_DestroyContext(static_cast<SDL_GLContext>(context_));
    }
    if (own_) SDL_DestroyWindow(own_);
    delete gl_;
    if (active_ == this) active_ = nullptr;
}

CoreGl::Inside::Inside(const CoreGl& gl) {
    if (!gl.context_) return;
    window_ = SDL_GL_GetCurrentWindow(), context_ = SDL_GL_GetCurrentContext();
    if (context_ == gl.context_) return;  // Already inside.
    in_ = SDL_GL_MakeCurrent(gl.surface_, static_cast<SDL_GLContext>(gl.context_));
    if (!in_) log("core: its context can't be used: %s", SDL_GetError());
}

CoreGl::Inside::~Inside() {
    if (in_) SDL_GL_MakeCurrent(window_, static_cast<SDL_GLContext>(context_));
}

}  // namespace catui
