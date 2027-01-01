#include "gfx/present.hpp"

#include <GL/glcorearb.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <utility>

#include "core/platform.hpp"
#include "gfx/live.hpp"

// Loaded manually, since Windows only exports OpenGL 1.1. Everything is also available in OpenGL ES
// 3.0 for Android.
#define GL_FUNCTIONS(X) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, CreateProgram) \
    X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLLINKPROGRAMPROC, LinkProgram) X(PFNGLGETPROGRAMIVPROC, GetProgramiv) \
    X(PFNGLDELETESHADERPROC, DeleteShader) X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
    X(PFNGLUNIFORM3FPROC, Uniform3f) X(PFNGLUNIFORM4FPROC, Uniform4f) X(PFNGLUNIFORM2FPROC, Uniform2f) X(PFNGLUNIFORM1FPROC, Uniform1f) X(PFNGLUNIFORMMATRIX3FVPROC, UniformMatrix3fv) \
    X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLGENTEXTURESPROC, GenTextures) \
    X(PFNGLBINDTEXTUREPROC, BindTexture) X(PFNGLTEXPARAMETERIPROC, TexParameteri) X(PFNGLTEXIMAGE2DPROC, TexImage2D) \
    X(PFNGLTEXSUBIMAGE2DPROC, TexSubImage2D) X(PFNGLPIXELSTOREIPROC, PixelStorei) X(PFNGLVIEWPORTPROC, Viewport) \
    X(PFNGLCLEARCOLORPROC, ClearColor) X(PFNGLCLEARPROC, Clear) X(PFNGLDRAWARRAYSPROC, DrawArrays) X(PFNGLENABLEPROC, Enable) \
    X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate) X(PFNGLSCISSORPROC, Scissor) X(PFNGLREADPIXELSPROC, ReadPixels) X(PFNGLGETSTRINGPROC, GetString) \
    X(PFNGLDELETETEXTURESPROC, DeleteTextures) X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLUNIFORM1IPROC, Uniform1i) \
    X(PFNGLGENERATEMIPMAPPROC, GenerateMipmap) X(PFNGLDELETEPROGRAMPROC, DeleteProgram) X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X(PFNGLDISABLEPROC, Disable) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) \
    X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLBUFFERDATAPROC, BufferData) X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) \
    X(PFNGLMAPBUFFERRANGEPROC, MapBufferRange) X(PFNGLUNMAPBUFFERPROC, UnmapBuffer)

namespace catui {
namespace gl {
#define X(type, name) static type name = nullptr;
GL_FUNCTIONS(X)
#undef X
}  // namespace gl

#ifdef _WIN32
// Imports Direct3D 11 textures (GpuImage) with WGL_NV_DX_interop, supported by NVIDIA, AMD and
// Intel drivers. The texture is locked for OpenGL between `use` and `done`.
namespace card {
constexpr const char* kName = "Direct3D 11";
using Handle = void*;
static Handle (*open_device)(void* device) = nullptr;
static int (*close_device)(Handle) = nullptr;
static Handle (*take)(Handle device, void* object, unsigned name, unsigned type, unsigned access) = nullptr;
static int (*leave)(Handle device, Handle object) = nullptr;
static int (*lock)(Handle device, int count, Handle* objects) = nullptr;
static int (*unlock)(Handle device, int count, Handle* objects) = nullptr;

struct Device {
    std::shared_ptr<void> d3d;
    Handle handle = nullptr;
    ~Device() { if (handle) close_device(handle); }
};
struct Taken {
    std::shared_ptr<Device> device;
    std::shared_ptr<void> texture;
    Handle object = nullptr;
    bool ours = false;
};
using Image = Taken*;

static bool init() {
    auto find = [](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(SDL_GL_GetProcAddress(name))) != nullptr; };
    return find(open_device, "wglDXOpenDeviceNV") && find(close_device, "wglDXCloseDeviceNV") && find(take, "wglDXRegisterObjectNV") &&
           find(leave, "wglDXUnregisterObjectNV") && find(lock, "wglDXLockObjectsNV") && find(unlock, "wglDXUnlockObjectsNV");
}
static Image import(const GpuImage& g, int, int, uint32_t texture) {
    static std::weak_ptr<Device> last;
    std::shared_ptr<Device> device = last.lock();
    if (!device || device->d3d != g.device) {
        device = std::make_shared<Device>();
        device->d3d = g.device, device->handle = open_device(g.device.get());
        if (!device->handle) return nullptr;
        last = device;
    }
    // 0: read-only
    const Handle object = take(device->handle, g.texture.get(), texture, GL_TEXTURE_2D, 0);
    return object ? new Taken{device, g.texture, object} : nullptr;
}
static bool use(Image i) { return i->ours || (i->ours = lock(i->device->handle, 1, &i->object)); }
static void done(Image i) {
    if (i->ours) unlock(i->device->handle, 1, &i->object), i->ours = false;
}
static void drop(Image i) { done(i), leave(i->device->handle, i->object), delete i; }
}  // namespace card
#else
// Imports dmabufs (GpuImage) with EGL_EXT_image_dma_buf_import. Requires EGL, which SDL uses on
// Wayland and is forced on X11 (main.cpp).
namespace card {
constexpr const char* kName = "dmabuf";
using Image = void*;
using CreateImage = Image (*)(void* display, void* context, unsigned target, void* buffer, const int32_t* attributes);
using DestroyImage = unsigned (*)(void* display, Image image);
using QueryString = const char* (*)(void* display, int32_t name);
using TargetTexture = void (*)(unsigned target, Image image);
static void* display = nullptr;
static CreateImage create = nullptr;
static DestroyImage destroy = nullptr;
static TargetTexture target = nullptr;
constexpr int32_t kNone = 0x3038, kWidth = 0x3057, kHeight = 0x3056, kExtensions = 0x3055, kLinuxDmaBuf = 0x3270, kFourcc = 0x3271;
constexpr int32_t kPlaneFd[4] = {0x3272, 0x3275, 0x3278, 0x3440}, kPlaneOffset[4] = {0x3273, 0x3276, 0x3279, 0x3441},
                  kPlanePitch[4] = {0x3274, 0x3277, 0x327A, 0x3442}, kModLo[4] = {0x3443, 0x3445, 0x3447, 0x3449}, kModHi[4] = {0x3444, 0x3446, 0x3448, 0x344A};
constexpr uint64_t kModInvalid = 0x00ffffffffffffffull;

static bool init() {
    display = SDL_EGL_GetCurrentDisplay();
    if (!display) return false;
    auto query = reinterpret_cast<QueryString>(SDL_EGL_GetProcAddress("eglQueryString"));
    const char* extensions = query ? query(display, kExtensions) : nullptr;
    if (!extensions || !std::strstr(extensions, "EGL_EXT_image_dma_buf_import")) return false;
    create = reinterpret_cast<CreateImage>(SDL_EGL_GetProcAddress("eglCreateImageKHR"));
    destroy = reinterpret_cast<DestroyImage>(SDL_EGL_GetProcAddress("eglDestroyImageKHR"));
    target = reinterpret_cast<TargetTexture>(SDL_EGL_GetProcAddress("glEGLImageTargetTexture2DOES"));
    return create && destroy && target;
}
static Image import(const GpuImage& g, int w, int h, uint32_t texture) {
    int32_t a[64], n = 0;
    auto put = [&](int32_t k, int32_t v) { a[n++] = k, a[n++] = v; };
    put(kWidth, w), put(kHeight, h), put(kFourcc, int32_t(g.fourcc));
    for (int i = 0; i < g.planes; ++i) {
        put(kPlaneFd[i], g.fd[i]), put(kPlaneOffset[i], int32_t(g.offset[i])), put(kPlanePitch[i], int32_t(g.stride[i]));
        if (g.modifier != kModInvalid) put(kModLo[i], int32_t(uint32_t(g.modifier))), put(kModHi[i], int32_t(uint32_t(g.modifier >> 32)));
    }
    a[n] = kNone;
    const Image image = create(display, nullptr, kLinuxDmaBuf, nullptr, a);
    if (image) gl::BindTexture(GL_TEXTURE_2D, texture), target(GL_TEXTURE_2D, image);
    return image;
}
static void drop(Image image) { destroy(display, image); }
static bool use(Image) { return true; }
static void done(Image) {}
}  // namespace card
#endif

Layout canvas_layout(int ww, int wh, int lines) {
    Layout l;
    lines = std::max(1, lines), wh = std::max(1, wh);
    l.h = lines;
    l.scale = float(wh) / float(lines);
    l.w = std::max(1, int((int64_t(ww) * lines + wh - 1) / wh));
    return l;
}

Rect place_game(const Frame& f, Fit fit, int size, int cw, int ch) {
    if (f.width <= 0 || f.height <= 0 || cw <= 0 || ch <= 0) return {};
    if (fit == Fit::Fill) return {0, 0, cw, ch};
    const double aspect = f.aspect > 0 ? f.aspect : double(f.width) / f.height;
    const int s = std::clamp(size, kFitSizes.least, kFitSizes.most);
    const int bw = std::max(1, cw * s / 100), bh = std::max(1, ch * s / 100);
    // An odd rest leaves one side larger than the other.
    auto centered = [&](int w, int h) { return (cw - w) % 2 == 0 && (ch - h) % 2 == 0; };
    int w = 0, h = 0;
    // Use exact aspect ratios of consoles, so integer multiples stay exact. Larger pictures are scaled
    // down anyway, and have to reach the edges at 100.
    if (f.height <= ch)
        for (auto [x, y] : {std::pair{4, 3}, {3, 2}, {10, 9}, {16, 9}, {8, 7}, {5, 4}})
            if (std::abs(aspect - double(x) / y) < 0.002 && bw >= x && bh >= y) {
                int k = std::min(bw / x, bh / y);
                if (k > 1 && !centered(x * k, y * k) && centered(x * (k - 1), y * (k - 1))) --k;
                w = x * k, h = y * k;
            }
    if (!w) {
        w = std::min(bw, int(std::lround(bh * aspect)));
        h = std::min(bh, int(std::lround(w / aspect)));
        if (w > 1 && (cw - w) % 2) --w;
        if (h > 1 && (ch - h) % 2) --h;
    }
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}

bool is_rounded(Fit fit, int size) { return fit == Fit::Adjust && size < kFitSizes.most; }

// Header for all shaders. OpenGL ES requires precision qualifiers.
#ifdef __ANDROID__
static const char* kGlsl = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
#else
static const char* kGlsl = "#version 330 core\n";
#endif

static const char* kVertex = R"(uniform vec4 u_rect;  // x, y, w, h in clip space, from the top left
out vec2 v_uv;
void main() {
    vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    v_uv = p;
    gl_Position = vec4(u_rect.xy + p * u_rect.zw, 0.0, 1.0);
})";
// Modes (u_sharp):
// 0: canvas. Pixels stay square at any scale and only their edges are blended.
// 1: game, same as above but opaque.
// 2: repeating backdrop. u_size is in window pixels, u_backdrop has the offset and scale.
// 3: fine image, only where u_holes has its index. u_place is its position in canvas pixels, u_part
//    the visible part and u_size its size relative to the drawn area. At fractional scales the
//    canvas blends the edges of the hole with what's around it, so the image covers those window
//    pixels too, by as much as the canvas lets it through there.
// 4: wallpaper, linear filtering over the whole window. u_part is the visible part.
static const char* kFragment = R"(uniform sampler2D u_image;
uniform sampler2D u_holes;
uniform vec2 u_size;
uniform float u_sharp;
uniform vec3 u_backdrop;
uniform vec4 u_place;
uniform vec4 u_part;
uniform float u_index;
uniform sampler2D u_under;
uniform float u_clear;
uniform sampler2D u_canvas;
uniform vec4 u_band;  // Fine::melt, in canvas pixels
uniform vec4 u_melt;  // depth, amount at the start and end, horizontal
uniform float u_panel;
uniform float u_crisp;  // Fine::stream of a console, with square pixels
uniform mat3 u_dalton;  // u_sharp 9: color blindness filter (daltonize)
in vec2 v_uv;
out vec4 o_color;
// p is in texels. Keeps the pixels square and only blends the window pixels at their edges.
vec2 sharp(vec2 p) {
    vec2 f = fract(p), w = max(fwidth(p), 1e-5);
    return floor(p) + clamp(f / w, 0.0, 0.5) + clamp((f - 1.0) / w + 0.5, 0.0, 0.5);
}
// Manual bilinear filter with premultiplied alpha, so transparent pixels don't darken the edges.
vec4 fetch(ivec2 t, ivec2 size, bool wrap) {
    t = wrap ? ivec2(mod(vec2(t), vec2(size))) : clamp(t, ivec2(0), size - 1);
    vec4 c = texelFetch(u_image, t, 0);
    return vec4(c.rgb * c.a, c.a);
}
vec4 smooth_at(vec2 p, bool wrap) {
    ivec2 size = textureSize(u_image, 0);
    vec2 q = p - 0.5, f = fract(q);
    ivec2 i = ivec2(floor(q));
    vec4 c = mix(mix(fetch(i, size, wrap), fetch(i + ivec2(1, 0), size, wrap), f.x),
                 mix(fetch(i + ivec2(0, 1), size, wrap), fetch(i + ivec2(1, 1), size, wrap), f.x), f.y);
    return c.a > 0.0 ? vec4(c.rgb / c.a, c.a) : vec4(0.0);
}
float hole(vec2 p) {  // 1 + index of the fine image at this position, or 0
    ivec2 cell = ivec2(floor(p)), size = textureSize(u_holes, 0);
    return any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, size)) ? 0.0 : texelFetch(u_holes, cell, 0).r * 255.0;
}
float melted(float from, float strength) {
    float d = clamp(1.0 - from / u_melt.x, 0.0, 1.0);
    return 1.0 - d * d * (3.0 - 2.0 * d) * strength;
}
float seen(vec2 p) {  // Fine::seen
    vec2 q = p - u_band.xy;
    if (u_melt.x <= 0.0 || q.x < 0.0 || q.y < 0.0 || q.x >= u_band.z || q.y >= u_band.w) return 1.0;
    float left = u_melt.w > 0.5 ? melted(q.x, u_melt.y) * melted(u_band.z - q.x, u_melt.z) : melted(q.y, u_melt.y) * melted(u_band.w - q.y, u_melt.z);
    return left / max(1.0 - u_panel * (1.0 - left), 1e-4);
}
void main() {
    vec2 p = v_uv * u_size;
    if (u_sharp > 8.5) {  // color blindness filter
        o_color = vec4(clamp(u_dalton * texture(u_image, vec2(v_uv.x, 1.0 - v_uv.y)).rgb, 0.0, 1.0), 1.0);  // rows start at the bottom
        return;
    }
    if (u_sharp > 3.5) {
        o_color = vec4(texture(u_image, mix(u_part.xy, u_part.zw, v_uv)).rgb, 1.0);
    } else if (u_sharp > 2.5) {
        vec2 uv = (v_uv - 0.5) * u_size + 0.5, at = u_place.xy + uv * u_place.zw;
        // The canvas pixels blended here: how much they cover together, and how much of the image is
        // seen through those that belong to it.
        vec2 q = sharp(at) - 0.5, first = floor(q + 0.001), part = max(q - first, 0.0);
        float cover = 0.0, shown = 0.0;
        for (int i = 0; i < 4; ++i) {
            vec2 to = vec2(float(i & 1), float(i >> 1)), w = mix(1.0 - part, part, to);
            if (w.x * w.y < 0.002) continue;
            vec2 cell = first + to + 0.5;
            float a = texelFetch(u_canvas, clamp(ivec2(cell), ivec2(0), textureSize(u_canvas, 0) - 1), 0).a;
            cover += w.x * w.y * a;
            if (abs(hole(cell) - u_index) < 0.5) shown += w.x * w.y * (1.0 - a) * seen(cell);
        }
        if (shown <= 0.0) discard;
        vec2 from = mix(u_part.xy, u_part.zw, uv);
        if (u_crisp > 0.5) from = sharp(from * vec2(textureSize(u_image, 0))) / vec2(textureSize(u_image, 0));
        vec4 c = texture(u_image, from);  // premultiplied alpha
        ivec2 last = textureSize(u_under, 0) - 1;
        vec4 under = u_clear > 0.5 ? texelFetch(u_under, clamp(ivec2(floor(uv * vec2(last + 1))), ivec2(0), last), 0) : vec4(0.0, 0.0, 0.0, 1.0);
        float a = c.a + under.a * (1.0 - c.a);  // below 1 the backdrop and the glass are visible
        o_color = vec4((c.rgb + under.rgb * under.a * (1.0 - c.a)) / max(a, 1e-4), a * min(shown / max(1.0 - cover, 1e-4), 1.0));
    } else if (u_sharp > 1.5) {
        o_color = vec4(smooth_at(sharp((p - u_backdrop.xy) / u_backdrop.z), true).rgb, 1.0);
    } else if (u_sharp > 0.5) {
        o_color = vec4(texture(u_image, sharp(p) / u_size).rgb, 1.0);
    } else o_color = smooth_at(sharp(p), false);
})";

// Canvas and backdrop at integer scales, where filtering isn't needed. They cover the whole window,
// so this makes a big difference on slow GPUs.
static const char* kPlain = R"(
uniform sampler2D u_image;
uniform vec4 u_part;  // offset and size of the visible part
in vec2 v_uv;
out vec4 o_color;
void main() { o_color = texture(u_image, u_part.xy + v_uv * u_part.zw); })";

// Separable gaussian blur for the glass, 25 taps up to 3 sigma. u_step is the direction, scaled by
// the spread.
static const char* kBlur = R"(uniform sampler2D u_image;
uniform vec2 u_step;
in vec2 v_uv;
out vec4 o_color;
void main() {
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    for (int i = -12; i <= 12; ++i) {
        float w = exp(-float(i * i) / 32.0);
        sum += texture(u_image, v_uv + u_step * float(i)).rgb * w;
        weights += w;
    }
    o_color = vec4(sum / weights, 1.0);
})";

// Glass panel (Glass, GlassLook). Shows the blurred backdrop in a rounded rectangle. Liquid glass
// adds refraction at the edges with chromatic aberration, and a highlight from the top left.
// compose_glass has to match this.
static const char* kGlass = R"(uniform sampler2D u_image;  // blurred backdrop
uniform vec2 u_window;
uniform vec4 u_box;         // x, y, w, h in window pixels, from the top left
uniform vec4 u_clip;
uniform vec3 u_shape;       // radius, refraction width, alpha
uniform vec3 u_kind;        // kind, refraction, sheen
uniform float u_shadow;     // GlassLook::shadow
uniform vec4 u_own;         // position of the custom background (Glass::behind), empty to use the backdrop
uniform vec4 u_band;        // visible area of a fading list (Melt), in window pixels
uniform vec4 u_melt;        // depth, amount at the start and end, horizontal
in vec2 v_uv;
out vec4 o_color;
float melted(float from, float strength) {
    float d = clamp(1.0 - from / u_melt.x, 0.0, 1.0);
    return 1.0 - d * d * (3.0 - 2.0 * d) * strength;
}
float left(vec2 p) {  // Glass::seen
    vec2 q = p - u_band.xy;
    if (u_melt.x <= 0.0 || q.x < 0.0 || q.y < 0.0 || q.x >= u_band.z || q.y >= u_band.w) return 1.0;
    return u_melt.w > 0.5 ? melted(q.x, u_melt.y) * melted(u_band.z - q.x, u_melt.z) : melted(q.y, u_melt.y) * melted(u_band.w - q.y, u_melt.z);
}
float sd(vec2 q) {
    vec2 k = abs(q) - u_box.zw * 0.5 + u_shape.x;
    return length(max(k, 0.0)) + min(max(k.x, k.y), 0.0) - u_shape.x;
}
vec2 at(vec2 p) { return u_own.z > 0.0 ? (p - u_own.xy) / u_own.zw : vec2(p.x, u_window.y - p.y) / u_window; }
vec3 behind(vec2 p) { return texture(u_image, at(p)).rgb; }
void main() {
    vec2 p = vec2(gl_FragCoord.x, u_window.y - gl_FragCoord.y);
    if (p.x < u_clip.x || p.y < u_clip.y || p.x >= u_clip.x + u_clip.z || p.y >= u_clip.y + u_clip.w) discard;
    vec2 q = p - u_box.xy - u_box.zw * 0.5;
    float d = sd(q), cover = clamp(0.5 - d, 0.0, 1.0);
    if (cover <= 0.0) discard;
    vec3 c;
    if (u_kind.x < 1.5) c = behind(p);
    else {
        float s = 1.0 - clamp(-d / u_shape.y, 0.0, 1.0);
        vec2 g = vec2(sd(q + vec2(1.0, 0.0)) - sd(q - vec2(1.0, 0.0)), sd(q + vec2(0.0, 1.0)) - sd(q - vec2(0.0, 1.0)));
        g = length(g) > 1e-4 ? normalize(g) : vec2(0.0);
        // The rim works as a lens that samples further inside near the edge, with a small offset per color channel.
        vec2 off = -g * s * s * u_kind.y * u_shape.y * 1.8;
        c = vec3(behind(p + off * 1.12).r, behind(p + off).g, behind(p + off * 0.88).b);
        // Thin highlight along the edge, brightest at the top left, with a soft glow there and a shadow on the opposite side.
        float a = dot(g, normalize(vec2(-0.55, -0.85)));
        float line = 1.0 - smoothstep(0.0, u_shape.y * 0.22, -d);
        float light = line * (0.35 + 0.65 * max(a, 0.0) + 0.25 * max(-a, 0.0)) + pow(s, 3.0) * max(a, 0.0) * 0.45;
        c += (1.0 - c) * clamp(light * u_kind.z, 0.0, 1.0);
        c *= 1.0 - clamp(pow(s, 3.0) * max(-a, 0.0) * 0.18 * u_shadow, 0.0, 1.0);
    }
    o_color = vec4(c, cover * u_shape.z * left(p));
})";

// Wrapper for the effect() of a screen filter, see its README.
static const char* kFilterHead = R"(uniform sampler2D u_image;
uniform vec2 u_game;
uniform vec2 u_screen;
uniform float u_strength;
uniform float u_time;
in vec2 v_uv;
out vec4 o_color;
vec3 game(vec2 uv) {  // same sampling as without a filter
    vec2 p = clamp(uv, 0.0, 1.0) * u_game, f = fract(p), w = max(fwidth(p), 1e-5);
    p = floor(p) + clamp(f / w, 0.0, 0.5) + clamp((f - 1.0) / w + 0.5, 0.0, 0.5);
    return texture(u_image, p / u_game).rgb;
}
#line 1
)";
static const char* kFilterFoot = R"(
void main() { o_color = vec4(clamp(effect(v_uv), 0.0, 1.0), 1.0); }
)";

// Compiles and links a program. Returns 0 and sets `error` on failure.
static GLuint build(const char* vertex, const std::string& fragment, std::string& error) {
    GLuint program = gl::CreateProgram();
    for (auto [kind, source] : {std::pair{GL_VERTEX_SHADER, vertex}, {GL_FRAGMENT_SHADER, fragment.c_str()}}) {
        GLuint shader = gl::CreateShader(GLenum(kind));
        const char* const parts[] = {kGlsl, source};
        gl::ShaderSource(shader, 2, parts, nullptr);
        gl::CompileShader(shader);
        GLint ok = 0;
        gl::GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char text[1024];
            gl::GetShaderInfoLog(shader, sizeof text, nullptr, text);
            error = text;
            gl::DeleteShader(shader), gl::DeleteProgram(program);
            return 0;
        }
        gl::AttachShader(program, shader);
        gl::DeleteShader(shader);
    }
    gl::LinkProgram(program);
    GLint ok = 0;
    gl::GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char text[1024];
        gl::GetProgramInfoLog(program, sizeof text, nullptr, text);
        error = text;
        gl::DeleteProgram(program);
        return 0;
    }
    return program;
}

Presenter::Filter* Presenter::filter(const std::string& id) {
    for (Filter& f : filters_)
        if (f.id == id) return f.program ? &f : nullptr;
    Filter f{id};
    std::string error;
    if (const ScreenFilter* s = screen_filter(id)) {
        f.program = build(kVertex, kFilterHead + s->source + kFilterFoot, error);
        if (!f.program) log("the filter %s does not compile: %s", id.c_str(), error.c_str());
    }
    if (f.program) {
        gl::UseProgram(f.program);
        gl::Uniform1i(gl::GetUniformLocation(f.program, "u_image"), 0);
        f.u_rect = gl::GetUniformLocation(f.program, "u_rect"), f.u_game = gl::GetUniformLocation(f.program, "u_game");
        f.u_screen = gl::GetUniformLocation(f.program, "u_screen"), f.u_strength = gl::GetUniformLocation(f.program, "u_strength");
        f.u_time = gl::GetUniformLocation(f.program, "u_time");
        gl::UseProgram(program_);
    }
    filters_.push_back(f);  // Also cache failures, so we don't try again.
    return filters_.back().program ? &filters_.back() : nullptr;
}

bool Presenter::init(SDL_Window* window) {
    window_ = window;
    context_ = SDL_GL_CreateContext(window);
    if (!context_) return log("no OpenGL 3.3 (ES 3.0 on Android): %s", SDL_GetError()), false;
#define X(type, name) \
    if (!(gl::name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name)))) return log("missing gl" #name), false;
    GL_FUNCTIONS(X)
#undef X
    SDL_GL_SetSwapInterval(1);
    if (const GLubyte* name = gl::GetString(GL_RENDERER)) renderer_ = reinterpret_cast<const char*>(name);
    std::string error;
    if (!(program_ = build(kVertex, kFragment, error))) return log("shader: %s", error.c_str()), false;
    u_rect_ = gl::GetUniformLocation(program_, "u_rect");
    u_size_ = gl::GetUniformLocation(program_, "u_size");
    u_sharp_ = gl::GetUniformLocation(program_, "u_sharp");
    u_crisp_ = gl::GetUniformLocation(program_, "u_crisp");
    u_backdrop_ = gl::GetUniformLocation(program_, "u_backdrop");
    u_place_ = gl::GetUniformLocation(program_, "u_place");
    u_part_ = gl::GetUniformLocation(program_, "u_part");
    u_index_ = gl::GetUniformLocation(program_, "u_index");
    u_clear_ = gl::GetUniformLocation(program_, "u_clear");
    u_dalton_ = gl::GetUniformLocation(program_, "u_dalton");
    u_band_ = gl::GetUniformLocation(program_, "u_band"), u_melt_ = gl::GetUniformLocation(program_, "u_melt"), u_panel_ = gl::GetUniformLocation(program_, "u_panel");
    gl::UseProgram(program_);
    gl::Uniform1i(gl::GetUniformLocation(program_, "u_image"), 0);
    gl::Uniform1i(gl::GetUniformLocation(program_, "u_holes"), 1);
    gl::Uniform1i(gl::GetUniformLocation(program_, "u_under"), 2);
    gl::Uniform1i(gl::GetUniformLocation(program_, "u_canvas"), 3);
    if (!(plain_ = build(kVertex, kPlain, error))) log("shader of a whole scale: %s", error.c_str());
    else u_plain_rect_ = gl::GetUniformLocation(plain_, "u_rect"), u_plain_part_ = gl::GetUniformLocation(plain_, "u_part");
    // Glass is optional, panels are drawn solid without it.
    if (!(blur_ = build(kVertex, kBlur, error))) log("shader of the blur: %s", error.c_str());
    if (!(glass_ = build(kVertex, kGlass, error))) log("shader of the glass: %s", error.c_str());
    if (blur_ && glass_) {
        for (auto [at, name] : {std::pair{&u_glass_.blur_rect, "u_rect"}, {&u_glass_.step, "u_step"}}) *at = gl::GetUniformLocation(blur_, name);
        for (auto [at, name] : {std::pair{&u_glass_.window, "u_window"}, {&u_glass_.kind, "u_kind"}, {&u_glass_.shadow, "u_shadow"}, {&u_glass_.rect, "u_rect"}, {&u_glass_.box, "u_box"},
                                {&u_glass_.clip, "u_clip"}, {&u_glass_.shape, "u_shape"}, {&u_glass_.own, "u_own"}, {&u_glass_.band, "u_band"}, {&u_glass_.melt, "u_melt"}})
            *at = gl::GetUniformLocation(glass_, name);
    }
    gl::GenVertexArrays(1, &vao_);
    gl::GenTextures(4, textures_);
    for (auto& of : turns_)
        for (Turn& t : of) gl::GenTextures(1, &t.texture);
    for (const auto& [i, texture] : {std::pair{0, textures_[0]}, {1, textures_[1]}, {2, textures_[2]}, {3, textures_[3]},
                                     {0, turns_[0][0].texture}, {0, turns_[0][1].texture}, {1, turns_[1][0].texture}, {1, turns_[1][1].texture}}) {
        gl::BindTexture(GL_TEXTURE_2D, texture);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, i == 1 ? GL_LINEAR : GL_NEAREST);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 1 ? GL_LINEAR : GL_NEAREST);
        const GLint wrap = i == 2 ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    }
    gpu_images = card::init();
    log("pictures of games on the graphics card: %s%s", gpu_images ? "shared, " : "copied", gpu_images ? card::kName : "");
    return true;
}

// Texture for a GPU image. Buffers are imported once and reused, since games cycle through a few of
// them. The oldest one is dropped when a new one comes in, and all of them when they are no longer
// used.
uint32_t Presenter::gpu_texture(const Frame& f) {
    if (f.gpu->gl) return f.gpu->gl;
    auto image = [](const Imported& i) { return static_cast<card::Image>(i.image); };
    for (Imported& i : imported_)
        if (i.id == f.gpu->id && i.texture) return i.used = ++uses_, card::use(image(i)) ? i.texture : 0;
    Imported* slot = &imported_[0];
    for (Imported& i : imported_)
        if (i.used < slot->used) slot = &i;
    forget(*slot);
    gl::GenTextures(1, &slot->texture);
    slot->image = card::import(*f.gpu, f.width, f.height, slot->texture);
    if (!slot->image || !card::use(image(*slot))) {
        forget(*slot);
        gpu_images = false;
        log("the graphics card did not take the picture of the game (format %08x, modifier %llx)", f.gpu->fourcc, (unsigned long long)f.gpu->modifier);
        return 0;
    }
    gl::BindTexture(GL_TEXTURE_2D, slot->texture);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    slot->id = f.gpu->id, slot->used = ++uses_;
    return slot->texture;
}

void Presenter::forget(Imported& i) {
    if (i.image) card::drop(static_cast<card::Image>(i.image));
    if (i.texture) gl::DeleteTextures(1, &i.texture);
    i = {};
}

// OpenGL side of frame generation (gfx/frame_gen). Imports the memory and semaphores exported by
// Vulkan.
namespace shared {
constexpr int kPictures = FrameGen::kInputs + FrameGen::kFlights;
#ifdef __ANDROID__
using Client = void* (*)(const AHardwareBuffer* buffer);
using CreateImage = void* (*)(void* display, void* context, unsigned target, void* buffer, const int32_t* attributes);
using DestroyImage = unsigned (*)(void* display, void* image);
using Target = void (*)(unsigned target, void* image);
using CreateSync = void* (*)(void* display, unsigned kind, const int32_t* attributes);
using WaitSync = int (*)(void* display, void* sync, int flags);
using DestroySync = unsigned (*)(void* display, void* sync);
using FenceOf = int (*)(void* display, void* sync);
using Flush = void (*)();
static Client client; static CreateImage create; static DestroyImage destroy; static Target target;
static CreateSync sync; static WaitSync wait; static DestroySync forget; static FenceOf fence_of; static Flush flush;
// NATIVE_BUFFER, SYNC_NATIVE_FENCE, SYNC_NATIVE_FENCE_FD, NONE
constexpr int32_t kBuffer = 0x3140, kFence = 0x3144, kFenceFd = 0x3145, kEnd = 0x3038;

// The pictures of a FrameGen as textures, and whose turn it is with them.
class Link {
public:
    static bool init() {
        auto get = [](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(SDL_EGL_GetProcAddress(name))) != nullptr; };
        return get(client, "eglGetNativeClientBufferANDROID") && get(create, "eglCreateImageKHR") && get(destroy, "eglDestroyImageKHR") && get(target, "glEGLImageTargetTexture2DOES") &&
               get(sync, "eglCreateSyncKHR") && get(wait, "eglWaitSyncKHR") && get(forget, "eglDestroySyncKHR") && get(fence_of, "eglDupNativeFenceFDANDROID") && get(flush, "glFlush");
    }
    static std::array<uint8_t, 16> card() { return {}; }
    ~Link() {
        for (void* i : images_)
            if (i) destroy(display_, i);
    }
    bool open(FrameGen& gen, int i, int, int) {
        display_ = SDL_EGL_GetCurrentDisplay();
        images_[i] = create(display_, nullptr, kBuffer, client((i < FrameGen::kInputs ? gen.input(i) : gen.output(i - FrameGen::kInputs)).handle), nullptr);
        if (images_[i]) target(GL_TEXTURE_2D, images_[i]);
        return images_[i];
    }
    void open_signals(FrameGen&) {}
    // What OpenGL drew so far comes before the next run.
    void before(FrameGen& gen, int flight, const GLuint (&)[kPictures]) {
        void* const drawn = sync(display_, kFence, nullptr);
        flush();
        const int fd = drawn ? fence_of(display_, drawn) : -1;
        if (drawn) forget(display_, drawn);
        gen.ready(flight, fd);
    }
    // What OpenGL draws next comes after that run.
    void after(FrameGen& gen, int flight, const GLuint (&)[kPictures]) {
        const int fd = gen.done(flight);
        if (fd < 0) return;
        const int32_t about[] = {kFenceFd, fd, kEnd};
        void* const made = sync(display_, kFence, about);  // it closes fd
        if (made) wait(display_, made, 0), forget(display_, made);
    }

private:
    void* display_ = nullptr;
    void* images_[kPictures] = {};
};
#else
using Uuid = void (*)(GLenum name, GLuint index, GLubyte* data);
using Names = void (*)(GLsizei n, GLuint* names);
using Forget = void (*)(GLsizei n, const GLuint* names);
using Take = void (*)(GLuint memory, GLuint64 size, GLenum kind, FrameGen::Handle handle);
using TakeSignal = void (*)(GLuint semaphore, GLenum kind, FrameGen::Handle handle);
using Set = void (*)(GLuint memory, GLenum name, const GLint* value);
using Storage = void (*)(GLenum target, GLsizei levels, GLenum format, GLsizei w, GLsizei h, GLuint memory, GLuint64 offset);
using Pass = void (*)(GLuint semaphore, GLuint buffers, const GLuint* buffer, GLuint textures, const GLuint* texture, const GLenum* layouts);
using Flush = void (*)();
static Uuid uuid; static Names memories, signals; static Forget forget_memories, forget_signals; static Take take; static TakeSignal take_signal;
static Set set; static Storage storage; static Pass signal, wait; static Flush flush;
#ifdef _WIN32
constexpr GLenum kKind = 0x9587;  // HANDLE_TYPE_OPAQUE_WIN32
constexpr const char *kMemory = "GL_EXT_memory_object_win32", *kSignal = "GL_EXT_semaphore_win32", *kTake = "glImportMemoryWin32HandleEXT", *kTakeSignal = "glImportSemaphoreWin32HandleEXT";
#else
constexpr GLenum kKind = 0x9586;  // HANDLE_TYPE_OPAQUE_FD
constexpr const char *kMemory = "GL_EXT_memory_object_fd", *kSignal = "GL_EXT_semaphore_fd", *kTake = "glImportMemoryFdEXT", *kTakeSignal = "glImportSemaphoreFdEXT";
#endif
// DEVICE_UUID, DEDICATED_MEMORY_OBJECT, LAYOUT_GENERAL
constexpr GLenum kUuid = 0x9597, kAlone = 0x9581, kGeneral = 0x958D;

// The pictures of a FrameGen as textures, and whose turn it is with them.
class Link {
public:
    static bool init() {
        if (!SDL_GL_ExtensionSupported(kMemory) || !SDL_GL_ExtensionSupported(kSignal)) return false;
        auto get = [](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(SDL_GL_GetProcAddress(name))) != nullptr; };
        return get(uuid, "glGetUnsignedBytei_vEXT") && get(memories, "glCreateMemoryObjectsEXT") && get(forget_memories, "glDeleteMemoryObjectsEXT") &&
               get(set, "glMemoryObjectParameterivEXT") && get(take, kTake) && get(storage, "glTexStorageMem2DEXT") && get(signals, "glGenSemaphoresEXT") &&
               get(forget_signals, "glDeleteSemaphoresEXT") && get(take_signal, kTakeSignal) && get(signal, "glSignalSemaphoreEXT") &&
               get(wait, "glWaitSemaphoreEXT") && get(flush, "glFlush");
    }
    static std::array<uint8_t, 16> card() {
        std::array<uint8_t, 16> out{};
        return uuid(kUuid, 0, out.data()), out;
    }
    ~Link() {
        if (memory_[0]) forget_memories(kPictures, memory_);
        if (ready_[0]) forget_signals(FrameGen::kFlights, ready_), forget_signals(FrameGen::kFlights, done_);
    }
    bool open(FrameGen& gen, int i, int w, int h) {
        if (!memory_[0]) memories(kPictures, memory_);
        const FrameGen::Shared from = i < FrameGen::kInputs ? gen.input(i) : gen.output(i - FrameGen::kInputs);
        const GLint alone = 1;
        set(memory_[i], kAlone, &alone);
        take(memory_[i], from.size, kKind, from.handle);
        storage(GL_TEXTURE_2D, 1, GL_RGBA8, w, h, memory_[i], 0);
        return true;
    }
    void open_signals(FrameGen& gen) {
        signals(FrameGen::kFlights, ready_), signals(FrameGen::kFlights, done_);
        for (int i = 0; i < FrameGen::kFlights; ++i) take_signal(ready_[i], kKind, gen.ready(i)), take_signal(done_[i], kKind, gen.done(i));
    }
    // What OpenGL drew so far comes before the next run.
    void before(FrameGen&, int flight, const GLuint (&pictures)[kPictures]) {
        signal(ready_[flight], 0, nullptr, kPictures, pictures, layouts().data());
        flush();
    }
    // What OpenGL draws next comes after that run.
    void after(FrameGen&, int flight, const GLuint (&pictures)[kPictures]) { wait(done_[flight], 0, nullptr, kPictures, pictures, layouts().data()); }

private:
    static const std::array<GLenum, kPictures>& layouts() {
        static const auto all = [] {
            std::array<GLenum, kPictures> a;
            a.fill(kGeneral);
            return a;
        }();
        return all;
    }
    GLuint memory_[kPictures] = {}, ready_[FrameGen::kFlights] = {}, done_[FrameGen::kFlights] = {};
};
#endif
}  // namespace shared

static double steady_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Presenter::Between {
#ifdef __ANDROID__
    static constexpr int kLines = 448;
#else
    static constexpr int kLines = 720;
#endif
    static constexpr int kPictures = shared::kPictures;
    struct Made {
        std::unique_ptr<FrameGen> gen;
        std::string error;
    };
    FrameGenLook look, wanted;
    double wanted_at = 0;
    int w = 0, h = 0;
    // Shaders are compiled in the background. The game runs without frame generation until then.
    std::future<Made> coming;
    std::unique_ptr<FrameGen> gen;
    std::string error;
    shared::Link link;
    GLuint pictures[kPictures] = {}, into = 0;
    FrameGenPace pace;
    uint64_t serial = ~0ull, count = 0;
    int flight = 0, pending = -1;  // pending is a flight we haven't waited for yet.
    GLuint showing = 0;
    // Last frame of a core, since many games only change it every other frame.
    std::vector<uint32_t> last;
    double shown = 0;
    float since = 0, each = 0;  // FrameGenState, and the average of it
    bool resting = false;  // See FrameGenState::Enough.

    Between(const FrameGenLook& look, int w, int h) : look(look), wanted(look), w(w), h(h) {
        static const bool can = shared::Link::init();
        if (!can) {
            error = tr("o opengl não divide imagens com o vulkan", "opengl does not share pictures with vulkan");
            return;
        }
        coming = std::async(std::launch::async, [look, w, h, card = shared::Link::card()] {
            Made m;
            m.gen = FrameGen::make(w, h, look, card, m.error);
            return m;
        });
    }
    ~Between() {
        if (compiling()) leave(std::move(coming));
        if (gen && gen->gpu_ms() > 0) log("lossless: %.1f ms on the graphics card per frame made", double(gen->gpu_ms()));
        gl::DeleteTextures(kPictures, pictures);
        if (into) gl::DeleteFramebuffers(1, &into);
    }

    bool compiling() const { return coming.valid() && coming.wait_for(std::chrono::seconds(0)) != std::future_status::ready; }
    // the destructor of a future waits for its thread, which would freeze the interface
    static void leave(std::future<Made> made) {
        static std::vector<std::future<Made>> all;
        std::erase_if(all, [](const std::future<Made>& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
        all.push_back(std::move(made));
    }
    // Returns true if it has to be made again. Waits for a slider to stop first.
    bool outdated(const FrameGenLook& asked, int bw, int bh) {
        constexpr double kSettled = 0.4;
        const double now = steady_now();
        if (asked != wanted) wanted = asked, wanted_at = now;
        return (look != wanted || w != bw || h != bh) && now - wanted_at >= kSettled && !compiling();
    }

    // Returns true once it's ready.
    bool arrived() {
        if (gen) return true;
        if (!coming.valid() || compiling()) return false;
        Made m = coming.get();
        if (!m.gen) return error = m.error, log("lossless: %s", error.c_str()), false;
        gen = std::move(m.gen);
        gl::GenTextures(kPictures, pictures);
        for (int i = 0; i < kPictures; ++i) {
            gl::BindTexture(GL_TEXTURE_2D, pictures[i]);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (!link.open(*gen, i, w, h)) return gen.reset(), error = tr("o opengl não divide imagens com o vulkan", "opengl does not share pictures with vulkan"), log("lossless: a picture was not shared"), false;
        }
        link.open_signals(*gen);
        gl::GenFramebuffers(1, &into);
        log("lossless: ready, %d x %d%s", w, h, look.performance ? ", lighter" : "");
        return true;
    }

    void finish() {
        if (pending < 0) return;
        link.after(*gen, pending, pictures);
        pending = -1;
    }
    bool fresh(const Frame& f) {
        if (f.serial == serial) return false;
        serial = f.serial;
        // Only cores need the comparison, and their frames are small.
        if (!f.pixels || f.bgra) return true;
        const size_t line = size_t(f.width), size = line * size_t(f.height);
        bool same = last.size() == size;
        last.resize(size);
        for (int y = 0; y < f.height; ++y) {
            const uint32_t* from = f.pixels + size_t(y) * size_t(f.stride);
            uint32_t* to = &last[size_t(y) * line];
            if (same && std::memcmp(from, to, line * 4) == 0) continue;
            same = false, std::memcpy(to, from, line * 4);
        }
        return !same;
    }

    // take draws the game into the bound framebuffer. Returns the texture to show.
    template <class Take>
    GLuint next(const Frame& f, double refresh, Take take) {
        const double now = steady_now();
        const bool another = fresh(f);
        since = 0;
        if (another) pace.came(f.at, now);
        if (resting && !another) return 0;
        if (pace.enough(refresh)) return resting = true, 0;
        if (std::exchange(resting, false)) pace.reset(), pace.came(f.at, now);  // The last picture it has is an old one.
        if (another) {
            finish();  // It may still be reading the image we are about to write.
            gl::BindFramebuffer(GL_FRAMEBUFFER, into);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pictures[count % FrameGen::kInputs], 0);
            gl::Viewport(0, 0, w, h);
            take();
            ++count;
        }
        const std::optional<float> at = pace.next(now, look, refresh);
        const std::optional<float> make = at && *at > 0 && *at < 1 ? at : std::nullopt;
        if (another || make) {
            finish();
            link.before(*gen, flight, pictures);
            if (!gen->run(flight, count - 1, another, make)) return error = tr("a placa de vídeo parou de responder", "the graphics card stopped answering"), log("lossless: it stopped"), 0;
            pending = flight;
            if (make) finish(), showing = pictures[FrameGen::kInputs + flight];
            flight = (flight + 1) % FrameGen::kFlights;
        }
        if (at && !make) showing = pictures[(count - (*at > 0 ? 1 : 2)) % FrameGen::kInputs];
        if (at) {
            since = shown > 0 ? float(now - shown) : 0, shown = now;
            if (since > 0) each = each > 0 ? each + (std::min(since, 0.25f) - each) * 0.05f : since;
        }
        return showing;
    }
};

Presenter::Presenter() = default;
Presenter::~Presenter() {
    between_.reset();
    for (Imported& i : imported_) forget(i);
    for (Sent& p : pictures_) gl::DeleteTextures(1, &p.texture);
    if (post_) gl::DeleteTextures(1, &post_);
    if (post_fbo_) gl::DeleteFramebuffers(1, &post_fbo_);
    for (uint32_t& t : unders_)
        if (t) gl::DeleteTextures(1, &t);
    for (Filter& f : filters_)
        if (f.program) gl::DeleteProgram(f.program);
    if (fbo_[0]) gl::DeleteFramebuffers(2, fbo_), gl::DeleteTextures(2, blurred_);
    for (Picture& p : owns_) gl::DeleteTextures(1, &p.texture);
    if (peek_fbo_[0]) gl::DeleteFramebuffers(2, peek_fbo_), gl::DeleteTextures(2, peek_), gl::DeleteBuffers(1, &peek_pixels_);
    if (plain_) gl::DeleteProgram(plain_);
    if (blur_) gl::DeleteProgram(blur_);
    if (glass_) gl::DeleteProgram(glass_);
    if (context_) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(context_));
}

void Presenter::draw(const Canvas& canvas, const Layout& l, const Frame* game, const Rect& at, int ww, int wh, const GameFilter& wear, const FrameGenLook& look, double refresh, const Rect& patch) {
    target_ = 0;
    if (canvas.colorblind) {  // Render to a texture first, so the filter can be applied at the end.
        if (!post_fbo_) {
            gl::GenFramebuffers(1, &post_fbo_), gl::GenTextures(1, &post_);
            gl::BindTexture(GL_TEXTURE_2D, post_);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        if (post_size_.w != ww || post_size_.h != wh) {
            gl::BindTexture(GL_TEXTURE_2D, post_);
            gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ww, wh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            gl::BindFramebuffer(GL_FRAMEBUFFER, post_fbo_);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, post_, 0);
            post_size_ = {0, 0, ww, wh};
        }
        target_ = post_fbo_;
    }
    gl::BindFramebuffer(GL_FRAMEBUFFER, target_);
    gl::Viewport(0, 0, ww, wh);
    gl::ClearColor(0, 0, 0, 1);
    gl::Clear(GL_COLOR_BUFFER_BIT);
    gl::UseProgram(program_);
    gl::BindVertexArray(vao_);
    gl::Enable(GL_BLEND);
    // The alpha of the window matters where the game is shown under it (Frame::below).
    gl::BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    // With i < 0, uses an existing `texture`. The game's screen filter replaces the default shader.
    Filter* through = wear.id.empty() ? nullptr : filter(wear.id);
    auto send = [&](int i, const uint32_t* pixels, int w, int h, int stride, bool fresh, bool bgra, uint32_t texture) {
        gl::BindTexture(GL_TEXTURE_2D, i < 0 ? texture : textures_[i]);
        const GLenum format = bgra ? GL_BGRA : GL_RGBA;
        if (i >= 0) gl::PixelStorei(GL_UNPACK_ROW_LENGTH, stride);
        // Cycle through three textures, so we never wait for the GPU to finish reading the last
        // one.
        if (i >= 0 && i < 2 && fresh) {
            for (Turn& t : turns_[i]) std::swap(textures_[i], t.texture), std::swap(sizes_[i], t.size);
            gl::BindTexture(GL_TEXTURE_2D, textures_[i]);
        }
        if (i < 0) {
        } else if (sizes_[i].w != w || sizes_[i].h != h) {
            gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, format, GL_UNSIGNED_BYTE, pixels);
            sizes_[i] = {0, 0, w, h};
        } else if (fresh) gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, GL_UNSIGNED_BYTE, pixels);
    };
    auto layer = [&](int i, const uint32_t* pixels, int w, int h, int stride, bool fresh, const Rect& r, float mode, bool bgra = false, uint32_t texture = 0) {
        send(i, pixels, w, h, stride, fresh, bgra, texture);
        if (mode == 1 && through) {
            gl::UseProgram(through->program);
            gl::Uniform4f(through->u_rect, 2.f * r.x / ww - 1, 1 - 2.f * r.y / wh, 2.f * r.w / ww, -2.f * r.h / wh);
            gl::Uniform2f(through->u_game, float(w), float(h)), gl::Uniform2f(through->u_screen, float(r.w), float(r.h));
            gl::Uniform1f(through->u_strength, std::clamp(wear.strength, 0.f, 1.f)), gl::Uniform1f(through->u_time, float(SDL_GetTicks()) / 1000);
            gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            return gl::UseProgram(program_);
        }
        if (plain_ && (mode == 0 || mode == 2) && l.scale == float(l.whole())) {
            gl::UseProgram(plain_);
            gl::Uniform4f(u_plain_rect_, 2.f * r.x / ww - 1, 1 - 2.f * r.y / wh, 2.f * r.w / ww, -2.f * r.h / wh);
            const Backdrop& b = canvas.backdrop;
            const float tw = float(w) * l.scale, th = float(h) * l.scale;
            if (mode == 2) gl::Uniform4f(u_plain_part_, -float(b.shift(b.x, l.scale)) / tw, -float(b.shift(b.y, l.scale)) / th, float(r.w) / tw, float(r.h) / th), gl::Disable(GL_BLEND);
            else gl::Uniform4f(u_plain_part_, 0, 0, 1, 1);
            gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            if (mode == 2) gl::Enable(GL_BLEND);
            return gl::UseProgram(program_);
        }
        gl::Uniform4f(u_rect_, 2.f * r.x / ww - 1, 1 - 2.f * r.y / wh, 2.f * r.w / ww, -2.f * r.h / wh);
        if (mode > 1.5f) gl::Uniform2f(u_size_, float(r.w), float(r.h));
        else gl::Uniform2f(u_size_, float(w), float(h));
        gl::Uniform1f(u_sharp_, mode);
        gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    };
    const Rect whole{0, 0, l.to_window(l.w), l.to_window(l.h)};
    if (const Backdrop& b = canvas.backdrop; b.on()) {
        gl::Uniform3f(u_backdrop_, float(b.shift(b.x, l.scale)), float(b.shift(b.y, l.scale)), l.scale);
        const Image& p = b.fine ? *b.fine : *b.picture;
        const bool toggled = bool(b.fine) != backdrop_fine_;
        if (toggled) {
            gl::BindTexture(GL_TEXTURE_2D, textures_[2]);
            const GLint filter = b.fine ? GL_LINEAR : GL_NEAREST;
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
            backdrop_fine_ = bool(b.fine);
        }
        if (b.fine) gl::Uniform4f(u_part_, b.u0, b.v0, b.u1, b.v1);
        layer(2, p.px.data(), p.w, p.h, p.w, toggled || b.serial != backdrop_serial_, whole, b.fine ? 4 : 2);
        backdrop_serial_ = b.serial;
    }
    if (blur_ && glass_ && canvas.backdrop.on() && canvas.glass_look.kind > 0 && !canvas.glasses().empty()) draw_glass(canvas, l, ww, wh, [&] {
            const Backdrop& b = canvas.backdrop;
            const Image& p = b.fine ? *b.fine : *b.picture;
            layer(2, p.px.data(), p.w, p.h, p.w, false, whole, b.fine ? 4 : 2);
        });
    // Frame generation. The game is drawn to its input, and the result is shown with the screen
    // filter applied.
    uint32_t made = 0;
    if (!look.on || look.dll.empty() || !game || !game->seen()) between_.reset();
    else {
        // Upscale small images by an integer factor, which improves motion estimation.
        const int times = std::max(1, Between::kLines / game->height), bw = game->width * times, bh = game->height * times;
        if (!between_ || between_->outdated(look, bw, bh)) {
            between_.reset();
            between_ = std::make_unique<Between>(look, bw, bh);
        }
        if (between_->error.empty() && between_->arrived()) {
            made = between_->next(*game, refresh, [&] {
                Filter* const worn = std::exchange(through, nullptr);
                const Rect all{0, wh, ww, -wh};
                if (game->gpu) {
                    if (const uint32_t texture = gpu_texture(*game)) layer(-1, nullptr, game->width, game->height, 0, false, all, 1, false, texture);
                } else layer(1, game->pixels, game->width, game->height, game->stride, true, all, 1, game->bgra), game_serial_ = game->serial;
                through = worn;
            });
            gl::BindFramebuffer(GL_FRAMEBUFFER, target_), gl::Viewport(0, 0, ww, wh);
        }
    }
    made_state_ = {};
    if (between_) {
        made_state_.kind = !between_->error.empty() ? FrameGenState::Failed : !between_->gen ? FrameGenState::Starting : between_->resting ? FrameGenState::Enough : FrameGenState::Working;
        made_state_.error = between_->error, made_state_.since = between_->since, made_state_.fps = between_->each > 0 ? 1 / between_->each : 0;
    }
    const Rect r{l.to_window(at.x), l.to_window(at.y), l.to_window(at.right()) - l.to_window(at.x), l.to_window(at.bottom()) - l.to_window(at.y)};
    if (game && game->below) {
        gl::Enable(GL_SCISSOR_TEST);
        gl::ClearColor(0, 0, 0, 0);
        for (const Rect& hole : {r, l.to_window(patch)})
            if (hole.w > 0 && hole.h > 0) gl::Scissor(hole.x, wh - hole.bottom(), hole.w, hole.h), gl::Clear(GL_COLOR_BUFFER_BIT);
        gl::Disable(GL_SCISSOR_TEST);
    } else if (made) layer(-1, nullptr, through ? game->width : between_->w, through ? game->height : between_->h, 0, false, r, 1, false, made);
    else if (game && game->gpu && game->width > 0) {
        if (const uint32_t texture = gpu_texture(*game)) layer(-1, nullptr, game->width, game->height, 0, false, r, 1, false, texture);
    } else {
        for (Imported& i : imported_) forget(i);  // GPU images are no longer used, so release them.
        if (game && game->pixels && game->width > 0) {
            layer(1, game->pixels, game->width, game->height, game->stride, game->serial != game_serial_, r, 1, game->bgra);
            game_serial_ = game->serial;
        }
    }
    // Over a game, the glass blurs the game instead of the backdrop.
    if (blur_ && glass_ && !canvas.backdrop.on() && canvas.glass_look.kind > 0 && !canvas.glasses().empty() && game && game->seen() && !game->below) draw_glass(canvas, l, ww, wh, [&] {
            const bool shared = made || game->gpu;
            const uint32_t texture = made ? made : game->gpu ? gpu_texture(*game) : 0;
            gl::ClearColor(0, 0, 0, 1), gl::Clear(GL_COLOR_BUFFER_BIT);
            if (!shared || texture) layer(shared ? -1 : 1, game->pixels, game->width, game->height, game->stride, false, r, 1, game->bgra, texture);
        });
    // Skip the upload if the canvas didn't change. Only checked when it's likely
    // (Canvas::maybe_same), otherwise the comparison costs more than it saves.
    const std::vector<Color>& px = canvas.image().px;
    bool changed = true;
    if (canvas.maybe_same) {
        changed = sizes_[0].w != canvas.w() || sizes_[0].h != canvas.h() || px.size() != sent_.size();
        if (changed) sent_ = px;
        else {
            // Only upload the changed rows, since the performance stats update a small area every
            // frame.
            const size_t w = size_t(canvas.w());
            auto same = [&](int y) { return std::memcmp(&px[size_t(y) * w], &sent_[size_t(y) * w], w * sizeof(Color)) == 0; };
            int from = 0, to = canvas.h();
            while (from < to && same(from)) ++from;
            while (to > from && same(to - 1)) --to;
            if (from < to) {
                std::memcpy(&sent_[size_t(from) * w], &px[size_t(from) * w], size_t(to - from) * w * sizeof(Color));
                gl::BindTexture(GL_TEXTURE_2D, textures_[0]);
                gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, from, canvas.w(), to - from, GL_RGBA, GL_UNSIGNED_BYTE, &px[size_t(from) * w]);
            }
        }
    } else if (!sent_.empty()) sent_.clear(), sent_.shrink_to_fit();
    send(0, px.data(), canvas.w(), canvas.h(), canvas.w(), changed, false, 0);
    draw_fines(canvas, l, ww, wh);  // Part of the interface, so draw them on top of the game.
    layer(0, px.data(), canvas.w(), canvas.h(), canvas.w(), false, whole, 0);
    if (target_) {  // Apply the color blindness filter to the whole frame.
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
        gl::Viewport(0, 0, ww, wh);
        gl::UseProgram(program_);
        gl::ActiveTexture(GL_TEXTURE0);
        gl::BindTexture(GL_TEXTURE_2D, post_);
        const std::array<float, 9> dalton = daltonize(canvas.colorblind);
        gl::UniformMatrix3fv(u_dalton_, 1, GL_TRUE, dalton.data());
        gl::Disable(GL_BLEND);
        gl::Uniform4f(u_rect_, -1, 1, 2, -2), gl::Uniform1f(u_sharp_, 9);
        gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl::Enable(GL_BLEND);
    }
}

// Draws the glass panels between the backdrop and the canvas. The backdrop is rendered at half
// resolution, blurred in two passes (twice for large radii) and then used by each panel (kGlass).
void Presenter::draw_glass(const Canvas& canvas, const Layout& l, int ww, int wh, const std::function<void()>& backdrop) {
    const int bw = std::max(1, ww / 2), bh = std::max(1, wh / 2);
    if (!fbo_[0] || blur_size_.w != bw || blur_size_.h != bh) {
        if (!fbo_[0]) gl::GenFramebuffers(2, fbo_), gl::GenTextures(2, blurred_);
        for (int i = 0; i < 2; ++i) {
            gl::BindTexture(GL_TEXTURE_2D, blurred_[i]);
            gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_[i]);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blurred_[i], 0);
        }
        blur_size_ = {0, 0, bw, bh};
    }
    const GlassLook& look = canvas.glass_look;
    const float sigma = std::max(0.5f, look.blur * l.scale / 2);
    const int passes = sigma > 8 ? 2 : 1;
    const float spread = sigma / 4 / std::sqrt(float(passes));
    // Only blur what the panels show, since a small one over a game shouldn't cost a whole window.
    // In window pixels, with the refraction and everything the blur reads.
    float x0 = float(ww), y0 = float(wh), x1 = 0, y1 = 0;
    for (const Glass& g : canvas.glasses()) {
        if (g.behind && !g.behind->empty()) continue;
        const float s = l.scale, more = (look.kind > 1 ? 2.1f * std::fabs(look.refraction) * glass_rim(g.w * s, g.h * s, s) : 0) + 2 * (12 * spread * float(passes) + 2);
        x0 = std::min(x0, std::max(g.x, float(g.clip.x)) * s - more), x1 = std::max(x1, std::min(g.x + g.w, float(g.clip.right())) * s + more);
        y0 = std::min(y0, std::max(g.y, float(g.clip.y)) * s - more), y1 = std::max(y1, std::min(g.y + g.h, float(g.clip.bottom())) * s + more);
    }
    x0 = std::max(x0, 0.f), y0 = std::max(y0, 0.f), x1 = std::min(x1, float(ww)), y1 = std::min(y1, float(wh));
    const int left = int(x0 / 2), right = std::min(bw, int(x1 / 2) + 2), bottom = int((float(wh) - y1) / 2), top = std::min(bh, int((float(wh) - y0) / 2) + 2);
    gl::Disable(GL_BLEND);
    gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_[0]);
    gl::Viewport(0, 0, bw, bh);
    gl::Enable(GL_SCISSOR_TEST), gl::Scissor(left, bottom, std::max(0, right - left), std::max(0, top - bottom));
    backdrop();
    gl::UseProgram(blur_);
    gl::Uniform4f(u_glass_.blur_rect, -1, 1, 2, -2);
    for (int k = 0; k < passes; ++k)
        for (int way = 0; way < 2; ++way) {
            gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_[1 - way]);
            // Each pass turns the picture upside down.
            gl::Scissor(left, way == 0 ? bh - top : bottom, std::max(0, right - left), std::max(0, top - bottom));
            gl::BindTexture(GL_TEXTURE_2D, blurred_[way]);
            gl::Uniform2f(u_glass_.step, way == 0 ? spread / float(bw) : 0, way == 1 ? spread / float(bh) : 0);
            gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
    gl::Disable(GL_SCISSOR_TEST);
    gl::BindFramebuffer(GL_FRAMEBUFFER, target_);
    gl::Viewport(0, 0, ww, wh);
    gl::Enable(GL_BLEND);
    gl::UseProgram(glass_);
    gl::BindTexture(GL_TEXTURE_2D, blurred_[0]);
    gl::Uniform2f(u_glass_.window, float(ww), float(wh));
    gl::Uniform3f(u_glass_.kind, float(look.kind), look.refraction, look.sheen);
    gl::Uniform1f(u_glass_.shadow, look.shadow);
    ++owns_frame_;
    for (const Glass& g : canvas.glasses()) {
        const float s = l.scale, x = g.x * s, y = g.y * s, w = g.w * s, h = g.h * s;
        // Textures for custom backgrounds. Static ones are cached, animated ones are uploaded every
        // frame.
        auto own = [&](const std::shared_ptr<const Image>& image) {
            auto it = std::find_if(owns_.begin(), owns_.end(), [&](const Picture& p) { return p.image.get() == image.get(); });
            if (it == owns_.end()) {
                it = std::find_if(owns_.begin(), owns_.end(), [&](const Picture& p) { return p.used != owns_frame_; });
                if (it == owns_.end()) {
                    Picture p{nullptr, 0, 0};
                    gl::GenTextures(1, &p.texture);
                    gl::BindTexture(GL_TEXTURE_2D, p.texture);
                    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    owns_.push_back(std::move(p));
                    it = owns_.end() - 1;
                }
                it->image = image;
                gl::BindTexture(GL_TEXTURE_2D, it->texture);
                gl::PixelStorei(GL_UNPACK_ROW_LENGTH, image->w);
                gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->w, image->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, image->px.data());
            }
            it->used = owns_frame_;
            return it->texture;
        };
        const bool mine = g.behind && !g.behind->empty();
        gl::BindTexture(GL_TEXTURE_2D, mine ? own(g.behind) : blurred_[0]);
        if (mine) gl::Uniform4f(u_glass_.own, g.bx * s, g.by * s, g.bw * s, g.bh * s);
        else gl::Uniform4f(u_glass_.own, 0, 0, 0, 0);
        gl::Uniform4f(u_glass_.rect, 2 * (x - 1) / float(ww) - 1, 1 - 2 * (y - 1) / float(wh), 2 * (w + 2) / float(ww), -2 * (h + 2) / float(wh));
        gl::Uniform4f(u_glass_.box, x, y, w, h);
        gl::Uniform4f(u_glass_.clip, float(g.clip.x) * s, float(g.clip.y) * s, float(g.clip.w) * s, float(g.clip.h) * s);
        gl::Uniform3f(u_glass_.shape, g.radius * s, glass_rim(w, h, s), g.alpha);
        gl::Uniform4f(u_glass_.band, g.melt.x * s, g.melt.y * s, g.melt.w * s, g.melt.h * s);
        gl::Uniform4f(u_glass_.melt, g.melt.deep * s, g.melt.first, g.melt.last, g.melt.sides ? 1.f : 0.f);
        gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    if (owns_.size() > 12)
        std::erase_if(owns_, [&](Picture& p) { return p.used != owns_frame_ && (gl::DeleteTextures(1, &p.texture), true); });
    gl::UseProgram(program_);
}

Presenter::Sent& Presenter::send(const std::shared_ptr<const Image>& image) {
    for (Sent& p : pictures_)
        if (!p.stream && p.w == image->w && p.h == image->h && p.image.lock() == image) return p;
    // Animations send a new image for every frame.
    auto it = std::find_if(pictures_.begin(), pictures_.end(), [&](const Sent& p) { return !p.stream && p.w == image->w && p.h == image->h && p.image.expired(); });
    const bool again = it != pictures_.end();
    if (!again) it = pictures_.insert(pictures_.end(), {{}, 0, 0, image->w, image->h}), gl::GenTextures(1, &it->texture);
    it->image = image;
    gl::BindTexture(GL_TEXTURE_2D, it->texture);
    gl::PixelStorei(GL_UNPACK_ROW_LENGTH, image->w);
    std::vector<Color> multiplied;  // Premultiply, so mipmaps don't darken the edges.
    if (std::any_of(image->px.begin(), image->px.end(), [](Color c) { return c >> 24 != 255; })) {
        multiplied.reserve(image->px.size());
        for (Color c : image->px) {
            const uint32_t a = c >> 24;
            multiplied.push_back((c & 0xff000000u) | ((c >> 16 & 255) * a / 255) << 16 | ((c >> 8 & 255) * a / 255) << 8 | (c & 255) * a / 255);
        }
    }
    const Color* const px = multiplied.empty() ? image->px.data() : multiplied.data();
    if (again) gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image->w, image->h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    else gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->w, image->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    gl::GenerateMipmap(GL_TEXTURE_2D);
    if (!again) {
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return *it;
}

// A picture that changes all the time, like the game of a friend: its own texture, without mipmaps.
Presenter::Sent& Presenter::stream(const Fine& f) {
    auto it = std::find_if(pictures_.begin(), pictures_.end(), [&](const Sent& p) { return p.stream == f.stream; });
    if (it == pictures_.end()) {
        it = pictures_.insert(pictures_.end(), {{}, 0, 0, 0, 0, f.stream});
        gl::GenTextures(1, &it->texture);
        gl::BindTexture(GL_TEXTURE_2D, it->texture);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    if (it->image.lock() == f.image) return *it;
    it->image = f.image;
    gl::BindTexture(GL_TEXTURE_2D, it->texture);
    gl::PixelStorei(GL_UNPACK_ROW_LENGTH, f.image->w);
    if (it->w == f.image->w && it->h == f.image->h) gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, it->w, it->h, GL_RGBA, GL_UNSIGNED_BYTE, f.image->px.data());
    else it->w = f.image->w, it->h = f.image->h, gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, it->w, it->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.image->px.data());
    return *it;
}

// Draws the fine images below the canvas, only where the canvas has a hole for them. Textures are
// cached and use mipmaps.
void Presenter::draw_fines(const Canvas& canvas, const Layout& l, int ww, int wh) {
    const std::vector<Fine>& fines = canvas.fines();
    ++frame_;
    if (fines.empty()) return;
    gl::ActiveTexture(GL_TEXTURE1);
    gl::BindTexture(GL_TEXTURE_2D, textures_[3]);
    gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0), gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (sizes_[3].w != canvas.w() || sizes_[3].h != canvas.h()) {
        gl::TexImage2D(GL_TEXTURE_2D, 0, GL_R8, canvas.w(), canvas.h(), 0, GL_RED, GL_UNSIGNED_BYTE, canvas.holes().data());
        sizes_[3] = {0, 0, canvas.w(), canvas.h()};
    } else gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, canvas.w(), canvas.h(), GL_RED, GL_UNSIGNED_BYTE, canvas.holes().data());
    gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl::ActiveTexture(GL_TEXTURE3), gl::BindTexture(GL_TEXTURE_2D, textures_[0]);
    gl::ActiveTexture(GL_TEXTURE0);
    gl::Uniform1f(u_sharp_, 3);
    for (size_t i = 0; i < fines.size(); ++i) {
        const Fine& f = fines[i];
        Sent& sent = f.stream ? stream(f) : send(f.image);
        sent.used = frame_;
        gl::BindTexture(GL_TEXTURE_2D, sent.texture);
        const float s = l.scale;
        const float x = f.x * s - 1, y = f.y * s - 1, w = f.w * s + 2, h = f.h * s + 2;
        gl::Uniform4f(u_rect_, 2 * x / float(ww) - 1, 1 - 2 * y / float(wh), 2 * w / float(ww), -2 * h / float(wh));
        gl::Uniform2f(u_size_, w / (f.w * s), h / (f.h * s));
        gl::Uniform4f(u_place_, f.x, f.y, f.w, f.h);
        gl::Uniform4f(u_part_, f.u0, f.v0, f.u1, f.v1);
        gl::Uniform1f(u_index_, float(i + 1));
        gl::Uniform1f(u_clear_, f.under ? 1.f : 0.f), gl::Uniform1f(u_crisp_, f.stream && f.image->h <= 240 ? 1.f : 0.f);
        gl::Uniform4f(u_band_, f.melt.x, f.melt.y, f.melt.w, f.melt.h), gl::Uniform4f(u_melt_, f.melt.deep, f.melt.first, f.melt.last, f.melt.sides ? 1.f : 0.f), gl::Uniform1f(u_panel_, f.panel);
        if (f.under) {
            if (unders_.size() <= i) unders_.resize(i + 1, 0);
            gl::ActiveTexture(GL_TEXTURE2);
            if (!unders_[i]) {
                gl::GenTextures(1, &unders_[i]);
                gl::BindTexture(GL_TEXTURE_2D, unders_[i]);
                gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            } else gl::BindTexture(GL_TEXTURE_2D, unders_[i]);
            gl::PixelStorei(GL_UNPACK_ROW_LENGTH, f.under->w);
            gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, f.under->w, f.under->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.under->px.data());
            gl::ActiveTexture(GL_TEXTURE0);
            gl::BindTexture(GL_TEXTURE_2D, sent.texture);
        }
        gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    if (pictures_.size() > 96)
        std::erase_if(pictures_, [&](Sent& p) { return p.used != frame_ && (gl::DeleteTextures(1, &p.texture), true); });
}

void Presenter::swap(bool wait) {
    if (wait != waits_) SDL_GL_SetSwapInterval((waits_ = wait) ? 1 : 0);
    for (const Imported& i : imported_)
        if (i.image) card::done(static_cast<card::Image>(i.image));
    SDL_GL_SwapWindow(window_);
}

Image Presenter::peek(const Frame& game) {
    Image out;
    if (!peek_fbo_[0]) gl::GenFramebuffers(2, peek_fbo_), gl::GenTextures(2, peek_), gl::GenBuffers(1, &peek_pixels_);
    gl::BindBuffer(GL_PIXEL_PACK_BUFFER, peek_pixels_);
    if (peek_asked_.w > 0) {
        const size_t size = size_t(peek_asked_.w) * size_t(peek_asked_.h) * 4;
        if (const void* px = gl::MapBufferRange(GL_PIXEL_PACK_BUFFER, 0, GLsizeiptr(size), GL_MAP_READ_BIT)) {
            out = Image(peek_asked_.w, peek_asked_.h), std::memcpy(out.px.data(), px, size), gl::UnmapBuffer(GL_PIXEL_PACK_BUFFER);
            for (Color& p : out.px) p |= 0xff000000u;
        }
        peek_asked_ = {};
    }
    const uint32_t texture = game.gpu ? gpu_texture(game) : 0;
    const Rect to = live_size(game.width, game.height);
    if (texture && to.w > 0) {
        gl::UseProgram(program_), gl::BindVertexArray(vao_), gl::Disable(GL_BLEND), gl::ActiveTexture(GL_TEXTURE0);
        gl::Uniform1f(u_sharp_, 4), gl::Uniform4f(u_part_, 0, 0, 1, 1), gl::Uniform4f(u_rect_, -1, -1, 2, 2);
        // A large one goes through double the size first, since each step only averages 2 x 2.
        const bool twice = game.width > to.w * 2;
        for (int i = twice ? 0 : 1; i < 2; ++i) {
            const Rect size{0, 0, to.w * (2 - i), to.h * (2 - i)};
            gl::BindFramebuffer(GL_FRAMEBUFFER, peek_fbo_[i]);
            if (peek_size_[i].w != size.w || peek_size_[i].h != size.h) {
                gl::BindTexture(GL_TEXTURE_2D, peek_[i]);
                gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.w, size.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, peek_[i], 0);
                peek_size_[i] = size;
            }
            gl::Viewport(0, 0, size.w, size.h);
            gl::BindTexture(GL_TEXTURE_2D, i && twice ? peek_[0] : texture);
            gl::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        gl::BufferData(GL_PIXEL_PACK_BUFFER, GLsizeiptr(to.w) * to.h * 4, nullptr, GL_STREAM_READ);
        gl::PixelStorei(GL_PACK_ALIGNMENT, 4);
        gl::ReadPixels(0, 0, to.w, to.h, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        peek_asked_ = to;
        gl::Enable(GL_BLEND);
    }
    gl::BindBuffer(GL_PIXEL_PACK_BUFFER, 0), gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
    return out;
}

Image Presenter::read_back(int w, int h) {
    Image up(w, h), out(w, h);
    gl::PixelStorei(GL_PACK_ALIGNMENT, 1);
    gl::ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, up.px.data());
    for (int y = 0; y < h; ++y) std::copy_n(&up.at(0, h - 1 - y), w, &out.at(0, y));
    return out;
}

// CPU version of draw_glass and kGlass. Three box blurs in each direction approximate the gaussian.
static void compose_glass(const Canvas& canvas, const Layout& l, Image& out) {
    const GlassLook& look = canvas.glass_look;
    const int bw = std::max(1, out.w / 2), bh = std::max(1, out.h / 2);
    std::vector<float> half(size_t(bw) * size_t(bh) * 3), line;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x)
            for (int k = 0; k < 3; ++k) {
                float sum = 0;
                for (int j = 0; j < 4; ++j) sum += float(out.at(std::min(out.w - 1, 2 * x + (j & 1)), std::min(out.h - 1, 2 * y + (j >> 1))) >> (8 * k) & 255);
                half[(size_t(y) * size_t(bw) + size_t(x)) * 3 + size_t(k)] = sum / 4;
            }
    const float sigma = std::max(0.5f, look.blur * l.scale / 2);
    const int reach = std::max(1, int(std::lround(sigma * 0.9f)));
    // Blurs along one axis: `count` pixels in each of `lines` lines.
    auto box = [&](int n, int count, int stride, int lines, int across) {
        line.resize(size_t(count) * 3);
        for (int a = 0; a < lines; ++a)
            for (int pass = 0; pass < n; ++pass) {
                for (int i = 0; i < count; ++i)
                    for (int k = 0; k < 3; ++k) line[size_t(i) * 3 + size_t(k)] = half[(size_t(a) * size_t(across) + size_t(i) * size_t(stride)) * 3 + size_t(k)];
                for (int i = 0; i < count; ++i)
                    for (int k = 0; k < 3; ++k) {
                        float sum = 0;
                        for (int j = -reach; j <= reach; ++j) sum += line[size_t(std::clamp(i + j, 0, count - 1)) * 3 + size_t(k)];
                        half[(size_t(a) * size_t(across) + size_t(i) * size_t(stride)) * 3 + size_t(k)] = sum / float(2 * reach + 1);
                    }
            }
    };
    box(3, bw, 1, bh, bw);
    box(3, bh, bw, bw, 1);
    auto behind = [&](float px, float py, int k) {
        const float x = std::clamp(px / 2 - 0.5f, 0.f, float(bw - 1)), y = std::clamp(py / 2 - 0.5f, 0.f, float(bh - 1));
        const int x0 = int(x), y0 = int(y), x1 = std::min(bw - 1, x0 + 1), y1 = std::min(bh - 1, y0 + 1);
        const float fx = x - float(x0), fy = y - float(y0);
        auto at = [&](int i, int j) { return half[(size_t(j) * size_t(bw) + size_t(i)) * 3 + size_t(k)]; };
        return (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
    };
    const float s = l.scale;
    for (const Glass& g : canvas.glasses()) {
        const float gx = g.x * s, gy = g.y * s, gw = g.w * s, gh = g.h * s, radius = g.radius * s, rim = glass_rim(gw, gh, s);
        const bool own = g.behind && !g.behind->empty() && g.bw > 0 && g.bh > 0;
        // Uses the custom background if there is one, otherwise the blurred backdrop.
        auto seen = [&](float px, float py, int k) {
            if (!own) return behind(px, py, k);
            const Image& b = *g.behind;
            const float x = std::clamp((px - g.bx * s) / (g.bw * s) * float(b.w) - 0.5f, 0.f, float(b.w - 1));
            const float y = std::clamp((py - g.by * s) / (g.bh * s) * float(b.h) - 0.5f, 0.f, float(b.h - 1));
            const int x0 = int(x), y0 = int(y), x1 = std::min(b.w - 1, x0 + 1), y1 = std::min(b.h - 1, y0 + 1);
            const float fx = x - float(x0), fy = y - float(y0);
            auto at = [&](int i, int j) { return float(b.at(i, j) >> (8 * k) & 255); };
            return (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
        };
        auto sd = [&](float qx, float qy) {
            const float kx = std::fabs(qx) - gw / 2 + radius, ky = std::fabs(qy) - gh / 2 + radius;
            return std::hypot(std::max(kx, 0.f), std::max(ky, 0.f)) + std::min(std::max(kx, ky), 0.f) - radius;
        };
        const int x0 = std::max({0, int(gx) - 1, int(float(g.clip.x) * s)}), y0 = std::max({0, int(gy) - 1, int(float(g.clip.y) * s)});
        const int x1 = std::min({out.w, int(gx + gw) + 2, int(float(g.clip.right()) * s)}), y1 = std::min({out.h, int(gy + gh) + 2, int(float(g.clip.bottom()) * s)});
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const float px = float(x) + 0.5f, py = float(y) + 0.5f, qx = px - gx - gw / 2, qy = py - gy - gh / 2, d = sd(qx, qy);
                const float cover = std::clamp(0.5f - d, 0.f, 1.f) * g.alpha * g.melt.seen(px / s, py / s);
                if (cover <= 0) continue;
                float c[3];
                if (look.kind < 2)
                    for (int k = 0; k < 3; ++k) c[k] = seen(px, py, k) / 255;
                else {
                    const float edge = 1 - std::clamp(-d / rim, 0.f, 1.f);
                    float nx = sd(qx + 1, qy) - sd(qx - 1, qy), ny = sd(qx, qy + 1) - sd(qx, qy - 1);
                    const float n = std::hypot(nx, ny);
                    nx = n > 1e-4f ? nx / n : 0, ny = n > 1e-4f ? ny / n : 0;
                    const float bend = edge * edge * look.refraction * rim * 1.8f, ox = -nx * bend, oy = -ny * bend;
                    const float spread[3] = {1.12f, 1, 0.88f};
                    for (int k = 0; k < 3; ++k) c[k] = seen(px + ox * spread[k], py + oy * spread[k], k) / 255;
                    const float a = nx * -0.543f + ny * -0.839f;
                    const float w = rim * 0.22f, t = std::clamp(-d / w, 0.f, 1.f), line = 1 - t * t * (3 - 2 * t);
                    const float light = line * (0.35f + 0.65f * std::max(a, 0.f) + 0.25f * std::max(-a, 0.f)) + std::pow(edge, 3.f) * std::max(a, 0.f) * 0.45f;
                    const float lit = std::clamp(light * look.sheen, 0.f, 1.f), shade = 1 - std::clamp(std::pow(edge, 3.f) * std::max(-a, 0.f) * 0.18f * look.shadow, 0.f, 1.f);
                    for (float& v : c) v = (v + (1 - v) * lit) * shade;
                }
                const Color was = out.at(x, y);
                Color now = 0xff000000u;
                for (int k = 0; k < 3; ++k) {
                    const float before = float(was >> (8 * k) & 255);
                    now |= uint32_t(std::clamp(std::lround(before + (c[k] * 255 - before) * cover), 0L, 255L)) << (8 * k);
                }
                out.at(x, y) = now;
            }
    }
}

std::array<float, 9> daltonize(int kind) {
    std::array<float, 9> same{1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (kind < 1 || kind > 3) return same;
    using M = std::array<float, 9>;
    auto mul = [](const M& a, const M& b) {
        M o{};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                for (int k = 0; k < 3; ++k) o[size_t(r * 3 + c)] += a[size_t(r * 3 + k)] * b[size_t(k * 3 + c)];
        return o;
    };
    static const M to_lms{17.8824f, 43.5161f, 4.11935f, 3.45565f, 27.1554f, 3.86714f, 0.0299566f, 0.184309f, 1.46709f};
    static const M from_lms{0.0809444479f, -0.130504409f, 0.116721066f, -0.0102485335f, 0.0540193266f, -0.113614708f,
                            -0.000365296938f, -0.00412161469f, 0.693511405f};
    static const M seen[3] = {{0, 2.02344f, -2.52581f, 0, 1, 0, 0, 0, 1},
                              {1, 0, 0, 0.494207f, 0, 1.24827f, 0, 0, 1},
                              {1, 0, 0, 0, 1, 0, -0.395913f, 0.801109f, 0}};
    // Moves the lost information to the visible channels.
    static const M shift{0, 0, 0, 0.7f, 1, 0, 0.7f, 0, 1};
    const M simulated = mul(from_lms, mul(seen[kind - 1], to_lms));
    M lost{};
    for (size_t i = 0; i < 9; ++i) lost[i] = same[i] - simulated[i];
    const M moved = mul(shift, lost);
    M out{};
    for (size_t i = 0; i < 9; ++i) out[i] = same[i] + moved[i];
    return out;
}

Image compose(const Canvas& canvas, const Layout& l, const Frame* game, const Rect& at, int ww, int wh) {
    Image out(ww, wh, 0xff000000u);
    const std::array<float, 9> dalton = daltonize(canvas.colorblind);
    auto dalton_of = [&](Color p) {
        if (!canvas.colorblind) return p;
        const float c[3] = {float(p & 255), float(p >> 8 & 255), float(p >> 16 & 255)};
        Color q = p & 0xff000000u;
        for (int r = 0; r < 3; ++r)
            q |= uint32_t(std::clamp(dalton[size_t(r * 3)] * c[0] + dalton[size_t(r * 3 + 1)] * c[1] + dalton[size_t(r * 3 + 2)] * c[2] + 0.5f, 0.f, 255.f)) << (8 * r);
        return q;
    };
    // Canvas pixel for a window pixel. Uses the nearest one, while the shader blends the edges.
    auto cell = [&](int p) { return int(std::floor((float(p) + 0.5f) / l.scale)); };
    if (game && game->pixels && at.w > 0 && at.h > 0) {
        const Rect r{l.to_window(at.x), l.to_window(at.y), l.to_window(at.right()) - l.to_window(at.x), l.to_window(at.bottom()) - l.to_window(at.y)};
        for (int y = std::max(0, r.y); y < std::min(wh, r.bottom()); ++y)
            for (int x = std::max(0, r.x); x < std::min(ww, r.right()); ++x)
                out.at(x, y) = game->pixels[(y - r.y) * game->height / r.h * game->stride + (x - r.x) * game->width / r.w];
        if (game->bgra)
            for (int y = std::max(0, r.y); y < std::min(wh, r.bottom()); ++y)
                for (int x = std::max(0, r.x); x < std::min(ww, r.right()); ++x) {
                    const uint32_t c = out.at(x, y);
                    out.at(x, y) = (c & 0xff00ff00u) | (c >> 16 & 0xff) | (c & 0xff) << 16;
                }
    }
    if (const Backdrop& b = canvas.backdrop; b.fine) {
        const Image& t = *b.fine;
        for (int y = 0; y < wh; ++y)
            for (int x = 0; x < ww; ++x) {
                const float u = b.u0 + (b.u1 - b.u0) * (float(x) + 0.5f) / float(ww), v = b.v0 + (b.v1 - b.v0) * (float(y) + 0.5f) / float(wh);
                const float px = std::clamp(u * float(t.w) - 0.5f, 0.f, float(t.w - 1)), py = std::clamp(v * float(t.h) - 0.5f, 0.f, float(t.h - 1));
                const int x0 = int(px), y0 = int(py), x1 = std::min(t.w - 1, x0 + 1), y1 = std::min(t.h - 1, y0 + 1);
                const float fx = px - float(x0), fy = py - float(y0);
                Color c = 0xff000000u;
                for (int k = 0; k < 24; k += 8) {
                    auto at = [&](int cx, int cy) { return float(t.at(cx, cy) >> k & 255); };
                    const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx, bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
                    c |= uint32_t(std::lround(top + (bottom - top) * fy)) << k;
                }
                out.at(x, y) = c;
            }
    } else if (b.on()) {
        const Image& t = *b.picture;
        const int sx = b.shift(b.x, l.scale), sy = b.shift(b.y, l.scale);
        auto at = [&](int p, int shift, int size) {
            const int q = int(std::floor((float(p - shift) + 0.5f) / l.scale));
            return (q % size + size) % size;
        };
        for (int y = 0; y < wh; ++y)
            for (int x = 0; x < ww; ++x) out.at(x, y) = t.at(at(x, sx, t.w), at(y, sy, t.h)) | 0xff000000u;
    }
    if ((canvas.backdrop.on() || (game && game->seen())) && canvas.glass_look.kind > 0 && !canvas.glasses().empty()) compose_glass(canvas, l, out);
    if (!canvas.fines().empty())  // Same as the shader, only where the canvas has a hole.
        for (int y = 0; y < std::min(wh, l.to_window(canvas.h())); ++y)
            for (int x = 0; x < std::min(ww, l.to_window(canvas.w())); ++x) {
                const int cx = std::min(cell(x), canvas.w() - 1), cy = std::min(cell(y), canvas.h() - 1);
                const uint8_t id = canvas.holes()[size_t(cy) * size_t(canvas.w()) + size_t(cx)];
                if (!id) continue;
                const Fine& f = canvas.fines()[size_t(id) - 1];
                const Image& p = *f.image;
                const float u = f.u0 + (f.u1 - f.u0) * ((float(x) + 0.5f) / l.scale - f.x) / f.w;
                const float v = f.v0 + (f.v1 - f.v0) * ((float(y) + 0.5f) / l.scale - f.y) / f.h;
                const float px = std::clamp(u * float(p.w) - 0.5f, 0.f, float(p.w - 1)), py = std::clamp(v * float(p.h) - 0.5f, 0.f, float(p.h - 1));
                const int x0 = int(px), y0 = int(py), x1 = std::min(p.w - 1, x0 + 1), y1 = std::min(p.h - 1, y0 + 1);
                const float fx = px - float(x0), fy = py - float(y0);
                auto mean = [&](auto ch) {
                    const float top = ch(x0, y0) + (ch(x1, y0) - ch(x0, y0)) * fx, low = ch(x0, y1) + (ch(x1, y1) - ch(x0, y1)) * fx;
                    return top + (low - top) * fy;
                };
                const float a = mean([&](int sx, int sy) { return float(p.at(sx, sy) >> 24) / 255; });
                const Color U = f.under ? f.under->at(std::clamp(int(((float(x) + 0.5f) / l.scale - f.x) / f.w * float(f.under->w)), 0, f.under->w - 1),
                                                      std::clamp(int(((float(y) + 0.5f) / l.scale - f.y) / f.h * float(f.under->h)), 0, f.under->h - 1))
                                        : 0xff000000u;
                // Canvas content below the image, over the window.
                const Color below = over(U, out.at(x, y));
                Color c = 0xff000000u;
                for (int i = 0; i < 24; i += 8) {
                    const float mine = mean([&](int sx, int sy) { return float(p.at(sx, sy) >> i & 255) * float(p.at(sx, sy) >> 24) / 255; });
                    c |= uint32_t(std::clamp(mine + float(below >> i & 255) * (1 - a) + 0.5f, 0.f, 255.f)) << i;
                }
                out.at(x, y) = mix(out.at(x, y), c, f.seen(float(cx) + 0.5f, float(cy) + 0.5f));
            }
    for (int y = 0; y < wh; ++y)
        for (int x = 0; x < ww; ++x)
            out.at(x, y) = over(canvas.image().at(std::min(cell(x), canvas.w() - 1), std::min(cell(y), canvas.h() - 1)), out.at(x, y));
    if (canvas.colorblind)  // Applied to the whole frame, like the presenter does.
        for (Color& p : out.px) p = dalton_of(p);
    return out;
}

}  // namespace catui
