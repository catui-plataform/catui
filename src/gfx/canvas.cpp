#include "gfx/canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <sstream>
#include <unordered_map>
#include <utility>

#include "core/platform.hpp"
#include "stb_image.h"
#include "stb_image_write.h"
#include "stb_truetype.h"

namespace catui {

// Four pixels at a time. Every result here is the same as doing them one by one.
using Floats = float __attribute__((vector_size(16)));
using Ints = int32_t __attribute__((vector_size(16)));
using Shorts = uint16_t __attribute__((vector_size(16)));

static bool all(Ints mask) {
    uint64_t half[2];
    std::memcpy(half, &mask, 16);
    return (half[0] & half[1]) == ~uint64_t(0);
}
static bool any(Ints mask) {
    uint64_t half[2];
    std::memcpy(half, &mask, 16);
    return (half[0] | half[1]) != 0;
}
static Ints ints(int v) { return Ints{} + v; }
static Ints pick(Ints mask, Ints yes, Ints no) { return (mask & yes) | (~mask & no); }
static Ints load(const Color* p) {
    Ints v;
    std::memcpy(&v, p, 16);
    return v;
}
static Ints alphas(Ints v) { return v >> 24 & 255; }

// Mixes the four channels of p and q, with k from 0 to 256 for each pixel.
static Ints between(Ints p, Ints q, Ints k) {
    const Shorts low = Shorts(ints(0xff00ff)), kq = Shorts(k | k << 16), kp = Shorts(ints(256 << 16 | 256)) - kq;
    const Shorts rb = ((Shorts(p) & low) * kp + (Shorts(q) & low) * kq) >> 8, ga = ((Shorts(p) >> 8) * kp + (Shorts(q) >> 8) * kq) >> 8;
    return Ints(rb) | Ints(ga << 8);
}

[[gnu::always_inline]] static inline Ints over(Ints top, Ints under) {
    const Ints a = alphas(top), ua = alphas(under), opaque = ua == 255, as_is = (a == 255) | (ua == 0);
    if (all(as_is)) return top;
    Ints solid{};
    if (any(opaque)) {
        solid = between(under, top, a + (a >> 7)) | ints(int(0xff000000u));
        if (all(opaque)) return pick(as_is, top, solid);  // Alpha 0 gives `under`.
    }
    // The table of over_clear is slightly below the exact inverse, so its result is always
    // (sum - 1) / divisor. All of these fit in a float without rounding.
    const Ints own = (a << 8) - a, left = 255 - a;
    const Floats kt = __builtin_convertvector(own, Floats), ku = __builtin_convertvector(ua, Floats) * __builtin_convertvector(left, Floats);
    const Ints sum = own + __builtin_convertvector(ku, Ints) + 127, alpha = (sum + 1 + (sum >> 8)) >> 8;
    const Floats by = __builtin_convertvector((alpha << 8) - alpha, Floats);
    auto channel = [&](int shift) {
        const Floats n = __builtin_convertvector(top >> shift & 255, Floats) * kt + __builtin_convertvector(under >> shift & 255, Floats) * ku;
        const Ints v = __builtin_convertvector((n - 1) / by, Ints);
        return pick(v > 255, ints(255), v) << shift;
    };
    const Ints clear = channel(0) | channel(8) | channel(16) | alpha << 24;
    return pick(as_is, top, pick(a == 0, under, pick(opaque, solid, clear)));
}

// The same for the end of a row, with less than four.
static Ints some(const Color* p, int n) {
    if (n >= 4) return load(p);
    Ints v{};
    for (int i = 0; i < n; ++i) v[i] = int(p[i]);
    return v;
}
static void store(Color* p, Ints v, int n) {
    if (n >= 4) return void(std::memcpy(p, &v, 16));
    for (int i = 0; i < n; ++i) p[i] = Color(v[i]);
}

static Floats floats(Ints v) { return __builtin_convertvector(v, Floats); }
static Ints rounded(Floats v) {  // Same as lround, for numbers above -0.5. Comparisons are -1 when true.
    const Ints whole = __builtin_convertvector(v, Ints);
    return whole - (v - floats(whole) >= 0.5f);
}

// Draws a row over another. `top` gives four pixels from a position, and may read past n. With
// `skip`, pixels without alpha leave the ones below untouched, even their hidden color.
template <class Top>
static void over_row(Color* under, int n, bool skip, Top top) {
    for (int i = 0; i < n; i += 4) {
        const int left = std::min(4, n - i);
        const Ints t = top(i, left), none = alphas(t) == 0;
        if (skip && all(none)) continue;
        const Ints below = some(under + i, left), out = over(t, below);
        store(under + i, skip ? pick(none, below, out) : out, left);
    }
}

Color mix(Color a, Color b, float t) {
    uint32_t out = 0xff000000u;
    for (int s = 0; s < 24; s += 8) {
        float x = float(a >> s & 255), y = float(b >> s & 255);
        out |= uint32_t(std::lround(x + (y - x) * t)) << s;
    }
    return out;
}

float edge_distance(float x, float y, float w, float h, float radius) {
    float qx = std::fabs(x - w / 2) - w / 2 + radius, qy = std::fabs(y - h / 2) - h / 2 + radius;
    return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - radius;
}

bool in_round(int x, int y, int w, int h, int radius) {
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    const float round = float(std::min({radius, w / 2, h / 2}));
    const float dx = round - 0.5f - float(std::min(x, w - 1 - x)), dy = round - 0.5f - float(std::min(y, h - 1 - y));
    // Using only 7 would give a straight corner.
    return dx <= 0 || dy <= 0 || dx * dx + dy * dy <= (round == 7 ? 47 : round * round);
}
bool on_rim(int x, int y, int w, int h, int r) {
    return in_round(x, y, w, h, r) && !(in_round(x - 1, y, w, h, r) && in_round(x + 1, y, w, h, r) && in_round(x, y - 1, w, h, r) && in_round(x, y + 1, w, h, r));
}

Rect intersect(const Rect& a, const Rect& b) {
    int x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(0, std::min(a.right(), b.right()) - x), std::max(0, std::min(a.bottom(), b.bottom()) - y)};
}

static Image taken(uint8_t* data, int w, int h) {
    if (!data) return {};
    Image out(w, h);
    std::memcpy(out.px.data(), data, out.px.size() * 4);
    stbi_image_free(data);
    return out;
}
Image load_image(const std::string& path) {
    int w = 0, h = 0, n;
    uint8_t* const data = stbi_load(path.c_str(), &w, &h, &n, 4);
    return taken(data, w, h);
}
Image image_of(const std::string& bytes) {
    int w = 0, h = 0, n;
    uint8_t* const data = stbi_load_from_memory(reinterpret_cast<const uint8_t*>(bytes.data()), int(bytes.size()), &w, &h, &n, 4);
    return taken(data, w, h);
}

bool save_png(const std::string& path, const Image& image) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    return stbi_write_png(path.c_str(), image.w, image.h, 4, image.px.data(), image.w * 4) != 0;
}

std::string png_bytes(const Image& image) {
    std::string out;
    stbi_write_png_to_func([](void* to, void* data, int size) { static_cast<std::string*>(to)->append(static_cast<char*>(data), size_t(size)); },
                           &out, image.w, image.h, 4, image.px.data(), image.w * 4);
    return out;
}

std::string jpg_bytes(const Image& image, int quality) {
    std::string out;
    stbi_write_jpg_to_func([](void* to, void* data, int size) { static_cast<std::string*>(to)->append(static_cast<char*>(data), size_t(size)); },
                           &out, image.w, image.h, 4, image.px.data(), quality);
    return out;
}

void crop_part(const Crop& crop, float want, float have, float& u0, float& v0, float& u1, float& v1) {
    const float zoom = std::clamp(crop.zoom, 1.f, kMostCrop);
    const float w = std::min(1.f, want / have) / zoom, h = std::min(1.f, have / want) / zoom;
    u0 = (1 - w) * (1 + std::clamp(crop.x, -1.f, 1.f)) / 2, v0 = (1 - h) * (1 + std::clamp(crop.y, -1.f, 1.f)) / 2;
    u1 = u0 + w, v1 = v0 + h;
}

// Area average in two passes, vertical and then horizontal. Gives the same result as weighing every
// source pixel by its covered area, but much faster. Each output pixel covers `step` source pixels
// starting at left and top. Colors are weighted by alpha if with_alpha is set.
namespace {
struct Share {
    int from, count;  // Range of source pixels. Their weights start at `at`.
    size_t at;
};
std::vector<Share> shares(double start, double step, int n, int limit, std::vector<double>& weights) {
    std::vector<Share> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double a = start + i * step, b = a + step;
        const int from = std::max(0, int(a)), to = std::min(limit, int(std::ceil(b)));
        out[size_t(i)] = {from, std::max(0, to - from), weights.size()};
        for (int s = from; s < to; ++s) weights.push_back(std::min(b, s + 1.0) - std::max(a, double(s)));
    }
    return out;
}
Image mean_of(const Image& src, int w, int h, double left, double top, double step, bool with_alpha) {
    Image out(w, h);
    std::vector<double> wx, wy;
    const std::vector<Share> across = shares(left, step, w, src.w, wx), down = shares(top, step, h, src.h, wy);
    const int x0 = across.empty() ? 0 : across.front().from, x1 = across.empty() ? 0 : across.back().from + across.back().count;
    // For each source column: color weighted by alpha, alpha and weight.
    std::vector<double> row(size_t(std::max(0, x1 - x0)) * 5);
    for (int y = 0; y < h; ++y) {
        const Share& d = down[size_t(y)];
        std::fill(row.begin(), row.end(), 0.0);
        for (int j = 0; j < d.count; ++j) {
            const double k = wy[d.at + size_t(j)];
            const Color* line = &src.px[size_t(d.from + j) * size_t(src.w)];
            for (int sx = x0; sx < x1; ++sx) {
                const Color c = line[sx];
                const double a = with_alpha ? k * double(c >> 24) : k;
                double* r = &row[size_t(sx - x0) * 5];
                r[0] += a * double(c & 255), r[1] += a * double(c >> 8 & 255), r[2] += a * double(c >> 16 & 255), r[3] += a, r[4] += k;
            }
        }
        for (int x = 0; x < w; ++x) {
            const Share& s = across[size_t(x)];
            double sum[5] = {};
            for (int i = 0; i < s.count; ++i) {
                const double k = wx[s.at + size_t(i)];
                const double* r = &row[size_t(s.from + i - x0) * 5];
                for (int c = 0; c < 5; ++c) sum[c] += k * r[c];
            }
            if (with_alpha) {
                if (sum[3] <= 0) continue;
                Color c = uint32_t(std::clamp(sum[3] / sum[4], 0.0, 255.0) + 0.5) << 24;
                for (int i = 0; i < 3; ++i) c |= uint32_t(std::clamp(sum[i] / sum[3], 0.0, 255.0)) << (8 * i);
                out.at(x, y) = c;
            } else {
                Color c = 0xff000000u;
                for (int i = 0; i < 3; ++i) c |= uint32_t(std::clamp(sum[i] / std::max(sum[4], 1e-9), 0.0, 255.0)) << (8 * i);
                out.at(x, y) = c;
            }
        }
    }
    return out;
}
}  // namespace

Image cover_fit(const Image& src, int w, int h, const Crop& crop) {
    if (src.empty()) return Image(w, h);
    float u0, v0, u1, v1;
    crop_part(crop, float(w) / float(h), float(src.w) / float(src.h), u0, v0, u1, v1);
    return mean_of(src, w, h, double(u0) * src.w, double(v0) * src.h, double(u1 - u0) * src.w / w, true);
}

bool Image::see_through() const {
    if (clear_ < 0) clear_ = size_t(std::count_if(px.begin(), px.end(), [](Color p) { return p >> 24 < 250; })) > px.size() / 50;
    return clear_ > 0;
}

Image fit_inside(const Image& src, int w, int h) {
    if (src.empty() || w < 1 || h < 1) return {};
    const double step = std::max(double(src.w) / w, double(src.h) / h);
    const int ow = std::max(1, int(std::lround(src.w / step))), oh = std::max(1, int(std::lround(src.h / step)));
    return mean_of(src, ow, oh, 0, 0, step, true);
}
bool Sheet::load(const std::string& asset) {
    image = load_image(asset_path(asset + ".png").string());
    std::istringstream in(read_text(asset_path(asset + ".txt")));
    in >> w >> h >> columns;
    frames.clear();
    for (int i; in >> i;) frames.push_back(i);
    if (image.empty() || frames.empty()) log("missing sprite sheet %s", asset.c_str());
    return !image.empty() && !frames.empty();
}

void Canvas::resize(int w, int h) {
    // It's empty after a move.
    if (w != image_.w || h != image_.h || image_.px.size() != size_t(w) * size_t(h))
        image_ = Image(w, h, 0xff000000u), small_ = {}, holes_.clear(), fines_.clear(), hole_count_ = 0;
    reset_clip();
    // We don't know what's below this layer. For the main canvas the app sets it again.
    under_ = nullptr, adaptive = 0;
}

void Canvas::clear(Color c) { std::fill(image_.px.begin(), image_.px.end(), c), forget_fines(); }
void Canvas::erase(const Rect& r) {
    const Rect in = intersect(r, bounds());
    for (int y = in.y; y < in.bottom(); ++y) std::fill_n(&image_.px[size_t(y) * size_t(w())] + in.x, in.w, Color(0));
}
bool Canvas::open_in(const Rect& r) const {
    const Rect in = intersect(r, bounds());
    for (int y = in.y; y < in.bottom(); ++y) {
        Color any = 0;
        const Color* line = &image_.px[size_t(y) * size_t(w())];
        for (int x = in.x; x < in.right(); ++x) any |= line[x];
        if (any >> 24) return false;
    }
    return in.w > 0 && in.h > 0;
}

void Canvas::forget_fines() {
    if (!fines_.empty()) std::fill(holes_.begin(), holes_.end(), uint8_t(0));
    fines_.clear(), hole_count_ = 0, glasses_.clear();
}

void Canvas::layer_of(const Canvas& like, const Rect& r) {
    resize(like.w(), like.h()), forget_fines();
    backdrop = like.backdrop, glass_look = like.glass_look;
    // Use the colors for its final position, so text doesn't change after an animation.
    under_ = &like, adaptive = like.adaptive;
    set_clip(r), fill(r, 0);
}

void Canvas::glass(const Rect& r, int radius, float alpha, std::shared_ptr<const Image> behind, const Rect& at) {
    const Rect seen = intersect(r, clip_);
    if (seen.w < 1 || seen.h < 1 || alpha <= 0 || glasses_.size() >= 64) return;
    glasses_.push_back({float(r.x), float(r.y), float(r.w), float(r.h), float(std::min({radius, r.w / 2, r.h / 2})), clip_, alpha, std::move(behind),
                        float(at.x), float(at.y), float(at.w), float(at.h)});
}

void Canvas::melt(size_t glasses, size_t fines, const Melt& melt, float panel) {
    for (size_t i = glasses; i < glasses_.size(); ++i)
        if (glasses_[i].melt.deep <= 0) glasses_[i].melt = melt;
    for (size_t i = fines; i < fines_.size(); ++i)
        if (fines_[i].melt.deep <= 0) fines_[i].melt = melt, fines_[i].panel = panel;
}

void Canvas::restore(const Image& whole) { image_ = whole, forget_fines(); }

void Canvas::restore(const Kept& kept) {
    if (kept.fines.empty()) restore(kept.image);
    else image_ = kept.image, fines_ = kept.fines, holes_ = kept.holes, small_ = kept.small, hole_count_ = kept.count;
    glasses_ = kept.glasses;
}

void Canvas::fill(const Rect& r, Color c) {
    Rect a = intersect(r, clip_);
    // Translucent, so blend it, including over fine images.
    if (const uint32_t alpha = c >> 24; alpha && alpha != 255) {
        const Ints four = ints(int(c));
        for (int y = a.y; y < a.bottom(); ++y) over_row(&image_.px[size_t(y) * image_.w + a.x], a.w, false, [&](int, int) { return four; });
        return;
    }
    for (int y = a.y; y < a.bottom(); ++y) std::fill_n(&image_.px[size_t(y) * image_.w + a.x], a.w, c);
    if (fines_.empty()) return;
    for (int y = a.y; y < a.bottom(); ++y)
        for (uint8_t *h = &holes_[size_t(y) * image_.w + a.x], *end = h + a.w; h < end; ++h)
            if (*h) *h = 0, --hole_count_;
    if (!hole_count_) fines_.clear();
}

void Canvas::dot(int x, int y, Color c) {
    if (x < clip_.x || y < clip_.y || x >= clip_.right() || y >= clip_.bottom()) return;
    const size_t i = size_t(y) * size_t(image_.w) + size_t(x);
    if (const uint32_t alpha = c >> 24; alpha && alpha != 255) return void(image_.px[i] = over(c, image_.px[i]));
    image_.px[i] = c;
    if (fines_.empty()) return;
    if (holes_[i]) holes_[i] = 0, --hole_count_;
    if (!hole_count_) fines_.clear();
}

Color Canvas::backdrop_at(int x, int y) const {
    if (!backdrop.on()) return 0xff000000u;
    const Image& t = *backdrop.picture;
    const int sx = backdrop.shift(backdrop.x, 1), sy = backdrop.shift(backdrop.y, 1);
    return t.at(((x - sx) % t.w + t.w) % t.w, ((y - sy) % t.h + t.h) % t.h) | 0xff000000u;
}

Color Canvas::behind(int x, int y, float& seen) const {
    const Color p = image_.at(x, y);
    const float clear = 1 - float(p >> 24) / 255;
    if (clear <= 0) return seen = 0, p;
    const size_t i = size_t(y) * size_t(image_.w) + size_t(x);
    // Fine image, not the backdrop.
    if (!fines_.empty() && holes_[i]) return seen = 0, over(p, small_.px[i]);
    if (under_ && under_->w() == w() && under_->h() == h()) {
        float deeper = 0;
        const Color below = under_->behind(x, y, deeper);
        return seen = clear * deeper, over(p, below);
    }
    return seen = clear, over(p, backdrop_at(x, y));
}

Canvas::BackdropRow Canvas::backdrop_row(int y) const {
    if (!backdrop.on()) return {};
    const Image& t = *backdrop.picture;
    const int sx = backdrop.shift(backdrop.x, 1), sy = backdrop.shift(backdrop.y, 1);
    return {&t.px[size_t(((y - sy) % t.h + t.h) % t.h) * size_t(t.w)], t.w, ((-sx) % t.w + t.w) % t.w};
}

// The four channels of a color in lanes of 16 bits, to mix them with a single operation.
static uint64_t lanes(Color c) { return (c & 0xff00ffu) | uint64_t(c & 0xff00ff00u) << 24; }
static Color packed(uint64_t l) { return uint32_t(l) | uint32_t(l >> 24); }
static uint64_t between(uint64_t p, uint64_t q, uint32_t k) { return (p * (256 - k) + q * k) >> 8 & 0x00ff00ff00ff00ffu; }  // k is out of 256.

static void between_rows(const Color* above, const Color* below, uint32_t k, Color* out, int n) {
    const auto *a = reinterpret_cast<const uint8_t*>(above), *b = reinterpret_cast<const uint8_t*>(below);
    auto* o = reinterpret_cast<uint8_t*>(out);
    const auto kb = uint16_t(k), ka = uint16_t(256 - k);
    for (int i = 0; i < n * 4; ++i) o[i] = uint8_t(uint16_t(a[i] * ka + b[i] * kb) >> 8);
}

// Divides by the same number many times. For quotients up to 255 and divisors below 2^20.
struct Divider {
    uint32_t by = 0;
    uint64_t times = 0;
    uint32_t operator()(uint32_t n, uint32_t d) {
        if (d != by) by = d, times = (uint64_t(1) << 48) / d + 1;
        return uint32_t((n * times) >> 48);
    }
};

static int row_inset(int y, const Rect& r, int radius) {
    if (y < 0 || y >= r.h) return r.w / 2;
    // Close to the first pixel inside, then checked with in_round.
    const float round = float(std::min({radius, r.w / 2, r.h / 2})), dy = round - 0.5f - float(std::min(y, r.h - 1 - y));
    int in = dy <= 0 ? 0 : std::clamp(int(round - std::sqrt(std::max(0.f, round * round - dy * dy))), 0, r.w / 2);
    while (in > 0 && in_round(in - 1, y, r.w, r.h, radius)) --in;
    while (in < r.w / 2 && !in_round(in, y, r.w, r.h, radius)) ++in;
    return in;
}

void Canvas::fill_round(const Rect& r, Color c, int radius) {
    for (int y = 0; y < r.h; ++y) {
        const int in = row_inset(y, r, radius);
        fill({r.x + in, r.y + y, r.w - 2 * in, 1}, c);
    }
}

void Canvas::circle(int cx, int cy, int radius, Color c) {
    for (int y = -radius; y <= radius; ++y) {
        int half = int(std::sqrt(double(radius) * radius - double(y) * y));
        fill({cx - half, cy + y, 2 * half + 1, 1}, c);
    }
}

void Canvas::reopen(const Kept& before) {
    const Image& was = before.image;
    if (was.w != image_.w || was.h != image_.h) return;
    const bool fines = !before.fines.empty() && before.holes.size() == was.px.size();
    for (size_t i = 0; i < image_.px.size(); ++i)
        if (!(was.px[i] >> 24) && !(fines && before.holes[i])) image_.px[i] = 0;
}

// What is below a row of the canvas from x on: the fine images and the backdrop, always opaque.
void Canvas::below_row(int x, int y, int n, Color* out) const {
    const BackdropRow under = backdrop_row(y);
    if (!under.row) std::fill_n(out, n, 0xff000000u);
    else
        for (int i = 0, at = (x + under.from) % under.w; i < n; at = 0) {
            const int run = std::min(n - i, under.w - at);
            for (int k = 0; k < run; ++k) out[i + k] = under.row[at + k] | 0xff000000u;
            i += run;
        }
    if (fines_.empty()) return;
    const size_t start = size_t(y) * size_t(image_.w) + size_t(x);
    const uint8_t* const holes = &holes_[start];
    const Color* const small = &small_.px[start];
    for (int i = 0; i < n; ++i) out[i] = holes[i] ? small[i] : out[i];
}

void Canvas::flatten() {
    if (!backdrop.on() && fines_.empty()) return;
    std::vector<Color> under(static_cast<size_t>(w()));
    for (int y = 0; y < h(); ++y) {
        Color* const row = &image_.px[size_t(y) * size_t(image_.w)];
        below_row(0, y, w(), under.data());
        if (backdrop.on())
            for (int i = 0; i < w(); i += 4) {
                const int n = std::min(4, w() - i);
                store(row + i, over(some(row + i, n), some(&under[size_t(i)], n)), n);
            }
        else
            for (int i = 0; i < w(); ++i)
                if (holes_[size_t(y) * size_t(image_.w) + size_t(i)]) row[i] = over(row[i], under[size_t(i)]);
    }
    forget_fines();
}

void Canvas::put_backdrop() {
    if (!backdrop.on()) return;
    for (int y = 0; y < h(); ++y) {
        const size_t start = size_t(y) * size_t(image_.w);
        const BackdropRow under = backdrop_row(y);
        for (int x = 0; x < w(); ++x)
            if (Color& p = image_.px[start + size_t(x)]; p >> 24 != 255 && (fines_.empty() || !holes_[start + size_t(x)])) p = over(p, under.at(x));
    }
}

// Translucent pixels get a layer of the color on top, which looks the same as darkening what's
// below. Opaque pixels are darkened directly. Uses integer math, with red and blue in a single
// operation.
void Canvas::dim(Color c, float amount) { dim(c, amount, bounds(), 0); }

void Canvas::dim(Color c, float amount, const Rect& r, int radius) {
    const uint32_t k = uint32_t(std::clamp(amount, 0.f, 1.f) * 256);
    const Ints four = ints(int(c)), amounts = ints(int(k)), veils = ints(int((c & 0xffffffu) | std::min(255u, k) << 24));
    const Rect a = intersect(r, clip_);
    for (int y = a.y; y < a.bottom(); ++y) {
        const int from_edge = std::min(y - r.y, r.bottom() - 1 - y), inset = from_edge >= radius ? 0
            : radius - int(std::sqrt(double(radius) * radius - double(radius - from_edge) * (radius - from_edge)));
        Color* row = &image_.px[size_t(y) * size_t(image_.w)];
        const int from = std::max(a.x, r.x + inset), to = std::min(a.right(), r.right() - inset);
        for (int x = from; x < to; x += 4) {
            const int n = std::min(4, to - x);
            const Ints p = some(row + x, n), solid = alphas(p) == 255, dark = between(p, four, amounts) | ints(int(0xff000000u));
            store(row + x, all(solid) ? dark : pick(solid, dark, over(veils, p)), n);
        }
    }
}

// Dithering pattern, to avoid banding in soft gradients.
static const int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

void Canvas::glow(Color c, int cx, int cy, int reach_x, int reach_y, float amount) {
    auto fall = [](int size, int center, int reach) {
        std::vector<int> out(size_t(size), 0);
        for (int i = 0; i < size; ++i) {
            float d = float(i - center) / float(reach);
            out[size_t(i)] = int(std::exp(-d * d * 2.5f) * 256);
        }
        return out;
    };
    const std::vector<int> across = fall(w(), cx, reach_x), down = fall(h(), cy, reach_y);
    const int r = int(c & 255), g = int(c >> 8 & 255), b = int(c >> 16 & 255);
    for (int y = clip_.y; y < clip_.bottom(); ++y) {
        const int row = int(float(down[size_t(y)]) * amount);
        if (!row) continue;
        int order[4];
        for (int i = 0; i < 4; ++i) order[i] = kBayer[y & 3][i] << 12;
        Color* line = &image_.px[size_t(y) * size_t(w())];
        for (int x = clip_.x; x < clip_.right(); ++x) {
            const int k = across[size_t(x)] * row, d = order[x & 3];  // Out of 65536.
            const Color p = line[x];
            if (p >> 24 != 255) {  // Over the backdrop, so draw only the light with its coverage.
                line[x] = over((c & 0xffffff) | uint32_t((k * 255 + d) >> 16) << 24, p);
                continue;
            }
            const int pr = int(p & 255), pg = int(p >> 8 & 255), pb = int(p >> 16 & 255);
            line[x] = 0xff000000u | uint32_t(pr + (((r - pr) * k + d) >> 16)) | uint32_t(pg + (((g - pg) * k + d) >> 16)) << 8 | uint32_t(pb + (((b - pb) * k + d) >> 16)) << 16;
        }
    }
}

void Canvas::blit(const Image& src, const Rect& from, int x, int y) {
    Rect a = intersect({x, y, from.w, from.h}, clip_);
    for (int dy = a.y; dy < a.bottom(); ++dy)
        for (int dx = a.x; dx < a.right(); ++dx) {
            Color c = src.at(from.x + dx - x, from.y + dy - y);
            if (c >> 24) image_.at(dx, dy) = c;
        }
}

void Canvas::blend(const Image& src, int x, int y, float alpha) {
    const int k = int(std::clamp(alpha, 0.f, 1.f) * 256);
    const Rect a = intersect({x, y, src.w, src.h}, clip_);
    for (int dy = a.y; dy < a.bottom(); ++dy) {
        const Color* from = &src.px[size_t(dy - y) * size_t(src.w) + size_t(a.x - x)];
        over_row(&image_.px[size_t(dy) * size_t(image_.w) + size_t(a.x)], a.w, true, [&](int i, int n) {
            const Ints p = some(from + i, n);
            return k == 256 ? p : (p & 0xffffff) | Ints(Shorts(alphas(p)) * uint16_t(k)) >> 8 << 24;
        });
    }
}

void Canvas::toward(const Image& src, int x, int y, float amount) {
    if (amount > 0) toward(src, x, y, std::vector<float>(size_t(src.w), std::min(1.f, amount)));
}

void Canvas::toward(const Image& src, int x, int y, const std::vector<float>& amounts) {
    const Rect a = intersect({x, y, src.w, src.h}, clip_);
    for (int dy = a.y; dy < a.bottom(); ++dy) {
        const Color* from = &src.px[size_t(dy - y) * size_t(src.w) + size_t(a.x - x)];
        const size_t row = size_t(dy) * size_t(image_.w) + size_t(a.x);
        Color* to = &image_.px[row];
        // Premultiplied alpha, so transparent pixels don't add color.
        for (int i = 0; i < a.w; ++i) {
            const Color f = from[i];
            const float k = amounts[size_t(a.x - x + i)];
            if (f == to[i] || k <= 0) continue;
            if ((f & to[i]) >> 24 == 255) {
                to[i] = packed(between(lanes(to[i]), lanes(f), uint32_t(k * 256))) | 0xff000000u;
                continue;
            }
            // The fine image fades by itself (Fine::melt), but not its low resolution copy.
            if (!fines_.empty() && holes_[row + size_t(i)]) {
                const float left = (1 - k) / std::max(1e-4f, 1 - k * float(f >> 24) / 255);
                small_.px[row + size_t(i)] = mix(backdrop_at(a.x + i, dy), small_.px[row + size_t(i)], left) | 0xff000000u;
            }
            const float fa = float(f >> 24) / 255, ta = float(to[i] >> 24) / 255, oa = ta + (fa - ta) * k;
            if (oa <= 0) {
                to[i] = 0;
                continue;
            }
            Color out = uint32_t(std::lround(oa * 255)) << 24;
            for (int s = 0; s < 24; s += 8) {
                const float fc = float(f >> s & 255) * fa, t = float(to[i] >> s & 255) * ta;
                out |= uint32_t(std::clamp(std::lround((t + (fc - t) * k) / oa), 0L, 255L)) << s;
            }
            to[i] = out;
        }
    }
}

void Canvas::blend(const Image& src, const Rect& to, float alpha) {
    if (src.empty() || to.w < 1 || to.h < 1) return;
    const uint32_t k = uint32_t(std::clamp(alpha, 0.f, 1.f) * 256);
    const Rect a = intersect(to, clip_);
    if (a.w < 1 || a.h < 1) return;
    const float sx = float(src.w) / float(to.w), sy = float(src.h) / float(to.h);
    struct Column {
        int left, right;
        uint32_t k;
    };
    std::vector<Column> columns(static_cast<size_t>(a.w));
    std::vector<Color> row(columns.size());
    for (int x = a.x; x < a.right(); ++x) {
        const float u = std::clamp((float(x - to.x) + 0.5f) * sx - 0.5f, 0.f, float(src.w - 1));
        const int left = int(u);
        columns[size_t(x - a.x)] = {left, std::min(src.w - 1, left + 1), uint32_t((u - float(left)) * 256)};
    }
    for (int y = a.y; y < a.bottom(); ++y) {
        const float v = std::clamp((float(y - to.y) + 0.5f) * sy - 0.5f, 0.f, float(src.h - 1));
        const int y0 = int(v), y1 = std::min(src.h - 1, y0 + 1);
        const uint32_t fy = uint32_t((v - float(y0)) * 256);
        const Color *above = &src.px[size_t(y0) * size_t(src.w)], *below = &src.px[size_t(y1) * size_t(src.w)];
        Color* out = row.data();
        for (const Column& c : columns) {
            Color& color = *out++ = 0;
            const Color p[4] = {above[c.left], above[c.right], below[c.left], below[c.right]}, any = p[0] | p[1] | p[2] | p[3];
            if (!(any >> 24)) continue;
            // Weights for the 4 pixels, by coverage and alpha.
            const uint32_t w[4] = {((256 - c.k) * (256 - fy) >> 8) * (p[0] >> 24) >> 8, (c.k * (256 - fy) >> 8) * (p[1] >> 24) >> 8,
                                   ((256 - c.k) * fy >> 8) * (p[2] >> 24) >> 8, (c.k * fy >> 8) * (p[3] >> 24) >> 8};
            const uint32_t al = w[0] + w[1] + w[2] + w[3], own = std::min(255u, al) * k >> 8;
            if (!own) continue;
            color = own << 24;
            if (any & 0xffffffu) {  // Shading is black, and has nothing to divide.
                uint32_t rb = 0, g = 0;
                for (int i = 0; i < 4; ++i) rb += (p[i] & 0xff00ff) * w[i], g += (p[i] >> 8 & 255) * w[i];
                color |= (rb & 0xffff) / al | g / al << 8 | (rb >> 16) / al << 16;
            }
        }
        over_row(&image_.px[size_t(y) * size_t(image_.w) + size_t(a.x)], a.w, true, [&](int i, int n) { return some(&row[size_t(i)], n); });
    }
}

// Calls `each` for every row inside a rounded rectangle, with the position of its first pixel, its
// length and the colors of src scaled to fill it (zoom, dx and dy as in picture).
template <class Each>
static void sample(const Image& src, const Rect& r, const Rect& clip, int radius, float zoom, float dx, float dy, Each each) {
    const Rect seen = intersect(r, clip);
    if (seen.w < 1 || seen.h < 1) return;
    const float step_x = float(src.w) / float(r.w) / zoom, step_y = float(src.h) / float(r.h) / zoom;
    const int sx = int(step_x * 256), left = int((float(src.w) / 2 - (float(r.w) / 2 + dx) * step_x + step_x / 2 - 0.5f) * 256);
    // The same source rows are used by several rows, so keep the last two, already scaled across.
    const size_t n = size_t(seen.w);
    std::vector<Color> kept(n * 3);
    std::vector<int> across(n);
    for (int x = seen.x; x < seen.right(); ++x) across[size_t(x - seen.x)] = std::clamp(left + (x - r.x) * sx, 0, std::max(0, (src.w - 1) * 256 - 1));
    // Without scaling, the source rows are used as they are.
    const bool same = src.w > 1 && sx == 256 && !(across[0] & 255) && across[n - 1] - across[0] == int(n - 1) * 256;
    Color *lines[2] = {&kept[0], &kept[n]}, *const out = &kept[n * 2];
    int which[2] = {-1, -1};
    auto line = [&](int row, int other) -> const Color* {
        const Color* from = &src.px[size_t(row) * size_t(src.w)];
        if (same) return from + (across[0] >> 8);
        for (int i = 0; i < 2; ++i)
            if (which[i] == row) return lines[i];
        const int to = which[0] == other ? 1 : 0, next = src.w > 1;
        size_t i = 0;
        for (; i + 4 <= n; i += 4) {
            const int u[4] = {across[i], across[i + 1], across[i + 2], across[i + 3]};
            const Color *a = from + (u[0] >> 8), *b = from + (u[1] >> 8), *c = from + (u[2] >> 8), *d = from + (u[3] >> 8);
            const Ints made = between(Ints{int(a[0]), int(b[0]), int(c[0]), int(d[0])}, Ints{int(a[next]), int(b[next]), int(c[next]), int(d[next])},
                                      Ints{u[0] & 255, u[1] & 255, u[2] & 255, u[3] & 255});
            std::memcpy(&lines[to][i], &made, 16);
        }
        for (; i < n; ++i) lines[to][i] = packed(between(lanes(from[across[i] >> 8]), lanes(from[(across[i] >> 8) + next]), uint32_t(across[i] & 255)));
        which[to] = row;
        return lines[to];
    };
    for (int y = seen.y - r.y; y < seen.bottom() - r.y; ++y) {
        const int in = row_inset(y, r, radius);
        const Rect a = intersect({r.x + in, r.y + y, r.w - 2 * in, 1}, clip);
        if (a.h <= 0 || a.w <= 0) continue;
        const int v = std::clamp(int((float(src.h) / 2 + (float(y) + 0.5f - float(r.h) / 2 - dy) * step_y - 0.5f) * 256), 0, std::max(0, (src.h - 1) * 256 - 1));
        const int above = v >> 8, below = std::min(src.h - 1, above + 1);
        const Color *p = line(above, below), *q = line(below, above);
        if (v & 255) between_rows(p + (a.x - seen.x), q + (a.x - seen.x), uint32_t(v & 255), out, a.w);
        each(a.x, a.y, a.w, v & 255 ? out : p + (a.x - seen.x));
    }
}

void Canvas::picture(const Image& src, const Rect& r, int radius, float zoom, float dx, float dy, float alpha) {
    if (src.empty() || alpha <= 0) return;
    const uint32_t seen = uint32_t(std::clamp(alpha, 0.f, 1.f) * 255 + 0.5f);
    sample(src, r, clip_, radius, zoom, dx, dy, [&](int x, int y, int n, const Color* from) {
        over_row(&image_.px[size_t(y) * size_t(image_.w) + size_t(x)], n, false, [&](int i, int left) {
            const Ints p = some(from + i, left);
            if (seen == 255) return p;
            const Ints a = Ints(Shorts(alphas(p)) * uint16_t(seen));  // / 255, exact up to 65534.
            return (p & 0xffffff) | (a + 1 + (a >> 8)) >> 8 << 24;
        });
    });
}

void Canvas::fine(std::shared_ptr<const Image> image, const Image& small, const Rect& r, int radius, float zoom, float dx, float dy, float alpha,
                  const Crop& crop, int stream) {
    if (small.empty() || alpha <= 0 || r.w < 1 || r.h < 1) return;
    // Images with transparency can't be drawn below the canvas, they would show black. Blend them
    // instead.
    if (!image || image->empty() || fines_.size() >= 255 || image->see_through()) return picture(small, r, radius, zoom, dx, dy, alpha);
    if (holes_.size() != image_.px.size()) holes_.assign(image_.px.size(), 0), small_ = Image(w(), h());
    // Position of the whole image after applying the zoom and offset, and the visible part.
    Fine f;
    f.image = std::move(image);
    f.w = float(r.w) * zoom, f.h = float(r.h) * zoom;
    f.x = float(r.x) + float(r.w) / 2 + dx - f.w / 2, f.y = float(r.y) + float(r.h) / 2 + dy - f.h / 2;
    f.stream = stream;
    if (!stream) crop_part(crop, float(r.w) / float(r.h), float(f.image->w) / float(f.image->h), f.u0, f.v0, f.u1, f.v1);
    fines_.push_back(std::move(f));
    const uint8_t id = uint8_t(fines_.size());
    const uint32_t seen = uint32_t(std::clamp(alpha, 0.f, 1.f) * 255 + 0.5f);
    std::vector<Color> below(seen == 255 ? 0 : size_t(w()));
    // Make the pixels transparent where the image is visible.
    sample(small, r, clip_, radius, zoom, dx, dy, [&](int x, int y, int n, const Color* from) {
        const size_t start = size_t(y) * size_t(image_.w) + size_t(x);
        Color *px = &image_.px[start], *copy = &small_.px[start];
        if (seen == 255) std::fill_n(px, n, 0);
        else {
            below_row(x, y, n, below.data());
            for (int i = 0; i < n; i += 4) {
                const int left = std::min(4, n - i);
                store(px + i, (over(some(px + i, left), some(&below[size_t(i)], left)) & 0xffffff) | ints(int((255 - seen) << 24)), left);
            }
        }
        uint8_t* holes = &holes_[start];
        uint32_t fresh = 0;
        for (int i = 0; i < n; ++i) fresh += !holes[i];
        hole_count_ += fresh;
        std::fill_n(holes, n, id);
        for (int i = 0; i < n; ++i) copy[i] = 0xff000000u | from[i];
    });
}

void Canvas::fine_clear(std::shared_ptr<const Image> image, const Image& small, const Rect& r, float alpha) {
    const Rect seen = intersect(r, clip_);
    if (small.empty() || alpha <= 0 || seen.w < 1 || seen.h < 1) return;
    if (!image || image->empty() || fines_.size() >= 255) return blend(small, r, alpha);
    if (holes_.size() != image_.px.size()) holes_.assign(image_.px.size(), 0), small_ = Image(w(), h());
    Fine f;
    f.image = std::move(image);
    f.x = float(r.x), f.y = float(r.y), f.w = float(r.w), f.h = float(r.h);
    // Keep what's below the image, so the glass is still visible around it and `stretch` can place
    // the layer on top of something else.
    auto under = std::make_shared<Image>(r.w, r.h);
    for (int y = seen.y; y < seen.bottom(); ++y) {
        const BackdropRow row = backdrop_row(y);
        for (int x = seen.x; x < seen.right(); ++x) under->at(x - r.x, y - r.y) = own_at(size_t(y) * size_t(image_.w) + size_t(x), x, row);
    }
    f.under = under;
    fines_.push_back(std::move(f));
    const uint8_t id = uint8_t(fines_.size());
    const uint32_t k = uint32_t(std::clamp(alpha, 0.f, 1.f) * 255 + 0.5f);
    std::vector<int> across(static_cast<size_t>(seen.w));
    for (int x = seen.x; x < seen.right(); ++x) across[size_t(x - seen.x)] = (x - r.x) * small.w / r.w;
    for (int y = seen.y; y < seen.bottom(); ++y) {
        const Color* from = &small.px[size_t((y - r.y) * small.h / r.h) * size_t(small.w)];
        const BackdropRow row = backdrop_row(y);
        for (int x = seen.x; x < seen.right(); ++x) {
            const size_t i = size_t(y) * size_t(image_.w) + size_t(x);
            const Color p = from[across[size_t(x - seen.x)]], U = whole_at(i, x, row);
            image_.px[i] = k == 255 ? 0 : (U & 0xffffffu) | (255 - k) << 24;
            hole_count_ += !holes_[i], holes_[i] = id, small_.px[i] = over(p, U);
        }
    }
}

template <class Hole, class Four>
void Canvas::stretch_with(const Image& src, const uint8_t* holes, const Rect& r, float size, float tall, float down, float alpha, Hole hole, Four four) {
    const Rect part = intersect(r, {0, 0, src.w, src.h});
    if (part.w < 1 || part.h < 1 || size < 0.02f || tall < 0.02f) return;
    const float cx = float(r.x) + float(r.w) / 2, cy = float(r.y) + float(r.h) / 2;
    auto first = [&](int at, float center, float by, float move) { return int(std::floor(center + (float(at) - center) * by + move)) - 1; };
    const int x0 = first(part.x, cx, size, 0), y0 = first(part.y, cy, tall, down);
    const Rect to = intersect({x0, y0, first(part.right(), cx, size, 0) + 3 - x0, first(part.bottom(), cy, tall, down) + 3 - y0}, clip_);
    if (to.w < 1 || to.h < 1) return;
    const uint32_t k = uint32_t(std::clamp(alpha, 0.f, 1.f) * 256);
    const int step = int(65536 / size), start = int(((float(to.x) + 0.5f - cx) / size + cx - 0.5f) * 65536);
    // Layers are mostly empty, so find the part of each source row that has something.
    struct Span {
        int from = -1, to = 0;
    };
    std::vector<Span> spans(static_cast<size_t>(part.h));
    std::vector<Color> made(static_cast<size_t>(to.w));
    auto span = [&](int sy) {
        if (sy < part.y || sy >= part.bottom()) return Span{part.right(), part.x};
        Span& s = spans[size_t(sy - part.y)];
        if (s.from >= 0) return s;
        const size_t row = size_t(sy) * size_t(src.w);
        auto empty = [&](int x) { return !(src.px[row + size_t(x)] >> 24) && !(holes && holes[row + size_t(x)]); };
        s = {part.x, part.right()};
        while (s.from < s.to && empty(s.from)) ++s.from;
        while (s.to > s.from && empty(s.to - 1)) --s.to;
        if (s.from == s.to) s = {part.right(), part.x};
        return s;
    };
    for (int y = to.y; y < to.bottom(); ++y) {
        const int v = int(((float(y) + 0.5f - down - cy) / tall + cy - 0.5f) * 256), sy = v >> 8;
        const uint32_t fy = uint32_t(v & 255);
        const Span one = span(sy), two = span(sy + 1), both{std::min(one.from, two.from), std::max(one.to, two.to)};
        if (both.from >= both.to) continue;
        int x = to.x, u = start;
        if (const int64_t before = (int64_t(both.from - 1) << 16) - u; before > step) {
            const int skipped = int(std::min<int64_t>(before / step, to.w));
            x += skipped, u += skipped * step;
        }
        const bool rows_in = sy >= part.y && sy + 1 < part.bottom();
        const Color *above = rows_in ? &src.px[size_t(sy) * size_t(src.w)] : nullptr, *below = rows_in ? above + src.w : nullptr;
        const int hy = sy + (fy >= 128);
        const uint8_t* const hole_row = holes && hy >= part.y && hy < part.bottom() ? holes + size_t(hy) * size_t(src.w) : nullptr;
        const BackdropRow under = holes ? backdrop_row(y) : BackdropRow{};
        // Pixels are blended together at the end of the row, or before something reads them.
        int began = x;
        auto blend_made = [&] {
            over_row(&image_.px[size_t(y) * size_t(image_.w) + size_t(began)], x - began, true, [&](int i, int n) { return some(&made[size_t(began - to.x + i)], n); });
            began = x;
        };
        auto pixel = [&] {
            Color& out = made[size_t(x - to.x)] = 0;
            // Average of 4 pixels, weighted by alpha.
            const int sx = u >> 16;
            const uint32_t fx = uint32_t(u >> 8 & 255);
            if (hole_row)
                if (const int hx = sx + (fx >= 128); hx >= part.x && hx < part.right() && hole_row[hx] && hole(x, y, size_t(hy) * size_t(src.w) + size_t(hx), under, blend_made)) return;
            uint32_t rb = 0, g = 0, a = 0;
            if (rows_in && sx >= part.x && sx + 1 < part.right()) {
                const Color *p = above + sx, *q = below + sx;
                const uint32_t same = p[0] >> 24;
                // Fast path, all 4 usually have the same alpha.
                if (p[1] >> 24 == same && q[0] >> 24 == same && q[1] >> 24 == same) {
                    const uint32_t cover = same * k >> 8;
                    if (!cover) return;
                    const Color c = p[0] == p[1] && p[0] == q[0] && p[0] == q[1] ? p[0]
                        : packed(between(between(lanes(p[0]), lanes(p[1]), fx), between(lanes(q[0]), lanes(q[1]), fx), fy));
                    out = (c & 0xffffffu) | cover << 24;
                    return;
                }
                auto add = [&](Color c, uint32_t by) {
                    const uint32_t w = (by >> 8) * (c >> 24) >> 8;  // Out of 255.
                    rb += (c & 0xff00ff) * w, g += (c >> 8 & 255) * w, a += w;
                };
                add(p[0], (256 - fx) * (256 - fy)), add(p[1], fx * (256 - fy)), add(q[0], (256 - fx) * fy), add(q[1], fx * fy);
            } else
                for (int i = 0; i < 4; ++i) {
                    const int px = sx + (i & 1), py = sy + (i >> 1);
                    if (px < part.x || py < part.y || px >= part.right() || py >= part.bottom()) continue;
                    const Color p = src.at(px, py);
                    const uint32_t w = ((i & 1 ? fx : 256 - fx) * (i >> 1 ? fy : 256 - fy) >> 8) * (p >> 24) >> 8;
                    rb += (p & 0xff00ff) * w, g += (p >> 8 & 255) * w, a += w;
                }
            if (!a) return;
            const uint32_t cover = std::min(255u, a + (a >= 250 ? 5 : 0)) * k >> 8;
            if (cover) out = (rb & 0xffff) / a | g / a << 8 | (rb >> 16) / a << 16 | cover << 24;
        };
        const int end = int(std::min<int64_t>(to.right(), x + std::max<int64_t>(0, ((int64_t(both.to) << 16) - u + step - 1) / step)));
        const bool plain = step == 65536 && !(u & 65535) && !fy;
        // Four pixels at a time, unless they're at the edge of something.
        auto group = [&] {
            const int at[4] = {u >> 16, (u + step) >> 16, (u + 2 * step) >> 16, (u + 3 * step) >> 16};
            if (!rows_in || at[0] < part.x || at[3] + 1 >= part.right()) return false;
            const Ints fx = Ints{u, u + step, u + 2 * step, u + 3 * step} >> 8 & 255;
            if (hole_row) {
                int near[4];
                for (int i = 0; i < 4; ++i) near[i] = at[i] + (fx[i] >= 128);
                const int first = hole_row[near[0]] != 0;
                for (int i = 1; i < 4; ++i)
                    if ((hole_row[near[i]] != 0) != first) return false;
                if (first) {
                    std::memset(&made[size_t(x - to.x)], 0, 16);
                    for (int& n : near) n += hy * src.w;
                    return four(x, y, near);
                }
            }
            Ints p, p2, q, q2;
            if (at[3] - at[0] == 3 && at[1] - at[0] == 1 && at[2] - at[0] == 2) p = load(above + at[0]), p2 = load(above + at[0] + 1), q = load(below + at[0]), q2 = load(below + at[0] + 1);
            else {
                auto from = [&](const Color* row) { return Ints{int(row[at[0]]), int(row[at[1]]), int(row[at[2]]), int(row[at[3]])}; };
                p = from(above), p2 = from(above + 1), q = from(below), q2 = from(below + 1);
            }
            const Ints a = alphas(p);
            // Without scaling only the first one is seen, except for the rounding of the average.
            const Ints same = plain && !any((a >= 250) & (a < 255)) ? ints(-1) : (a == alphas(p2)) & (a == alphas(q)) & (a == alphas(q2));
            Ints now{};
            if (any(same)) {
                const Ints color = plain ? p : between(between(p, p2, fx), between(q, q2, fx), ints(int(fy)));
                now = (color & 0xffffff) | Ints(Shorts(a) * uint16_t(k)) >> 8 << 24;
            }
            if (!all(same)) {
                // The same average as in `pixel`. The weights add up to 255, so the sums fit in 16 bits.
                const Shorts low = Shorts(ints(0xff00ff));
                Shorts rb{}, g{};
                Ints sum{};
                auto add = [&](Ints color, Ints across, uint32_t down) {
                    const Ints by = __builtin_convertvector(floats(across) * float(down), Ints) >> 8, w = Ints(Shorts(by) * Shorts(alphas(color))) >> 8;
                    const Shorts both = Shorts(w | w << 16);
                    rb += (Shorts(color) & low) * both, g += (Shorts(color >> 8) & low) * both, sum += w;
                };
                add(p, 256 - fx, 256 - fy), add(p2, fx, 256 - fy), add(q, 256 - fx, fy), add(q2, fx, fy);
                const Ints none = sum == 0, high = pick(sum >= 250, ints(255), sum);
                const Floats by = floats(pick(none, ints(1), sum));
                auto mean = [&](Ints n) { return __builtin_convertvector(floats(n) / by, Ints); };
                const Ints color = mean(Ints(rb) & 0xffff) | mean(Ints(g) & 0xffff) << 8 | mean(Ints(rb) >> 16 & 0xffff) << 16;
                now = pick(same, now, ~none & (color | Ints(Shorts(high) * uint16_t(k)) >> 8 << 24));
            }
            std::memcpy(&made[size_t(x - to.x)], &now, 16);
            return true;
        };
        while (x < end) {
            if (x + 4 <= end && group()) {
                x += 4, u += 4 * step;
                continue;
            }
            pixel(), ++x, u += step;
        }
        blend_made();
    }
}

void Canvas::stretch(const Image& src, const Rect& r, float size, float tall, float down, float alpha) {
    stretch_with(src, nullptr, r, size, tall, down, alpha, [](int, int, size_t, const BackdropRow&, const auto&) { return false; },
                 [](int, int, const int*) { return false; });
}

void Canvas::stretch(const Canvas& src, const Rect& r, float size, float tall, float down, float alpha) {
    const float cx = float(r.x) + float(r.w) / 2, cy = float(r.y) + float(r.h) / 2;
    for (const Glass& g : src.glasses_) {
        const Rect in = intersect(g.clip, r);
        const int x0 = int(std::floor(cx + (float(in.x) - cx) * size)), y0 = int(std::floor(cy + (float(in.y) - cy) * tall + down));
        const int x1 = int(std::ceil(cx + (float(in.right()) - cx) * size)), y1 = int(std::ceil(cy + (float(in.bottom()) - cy) * tall + down));
        const Rect clip = intersect({x0, y0, x1 - x0, y1 - y0}, clip_);
        if (clip.w < 1 || clip.h < 1 || glasses_.size() >= 64 || g.alpha * alpha <= 0) continue;
        glasses_.push_back({cx + (g.x - cx) * size, cy + (g.y - cy) * tall + down, g.w * size, g.h * tall, g.radius * std::min(size, tall), clip, g.alpha * alpha,
                            g.behind, cx + (g.bx - cx) * size, cy + (g.by - cy) * tall + down, g.bw * size, g.bh * tall,
                            g.melt.stretched(cx, cy, size, tall, down)});
    }
    if (src.fines_.empty()) return stretch(src.image_, r, size, tall, down, alpha);
    uint8_t to[256] = {};  // New index of each fine image, assigned when it's first used.
    // Pixel over a fine image. With layer opacity a and the layer's own color S: result = a*Sa*S +
    // a*(1-Sa)*image + (1-a)*current, so the canvas keeps 1 - a*(1-Sa) of S and of its current
    // color.
    const float a = float(uint32_t(std::clamp(alpha, 0.f, 1.f) * 256)) / 256;
    // Colors where the layer has none of its own, which is most of the image.
    std::array<uint8_t, 256> plain{};
    if (const float kept = 1 - a; kept > 0.002f)
        for (size_t i = 0; i < 256; ++i) plain[i] = uint8_t(std::clamp((kept * float(i)) / kept, 0.f, 255.f));
    const uint32_t plain_alpha = uint32_t((1 - a) * 255 + 0.5f) << 24;
    std::vector<Color> line(static_cast<size_t>(clip_.w));  // Below the row being drawn, once per row.
    int line_y = -1;
    stretch_with(src.image_, src.holes_.data(), r, size, tall, down, alpha, [&](int x, int y, size_t s, const BackdropRow& row, const auto& blend_made) {
        const uint8_t id = src.holes_[s];
        if (!to[id]) {
            if (fines_.size() >= 255) return false;
            if (holes_.size() != image_.px.size()) holes_.assign(image_.px.size(), 0), small_ = Image(w(), h());
            Fine f = src.fines_[size_t(id) - 1];
            f.x = cx + (f.x - cx) * size, f.y = cy + (f.y - cy) * tall + down, f.w *= size, f.h *= tall;
            f.melt = f.melt.stretched(cx, cy, size, tall, down);
            if (f.under) {  // Combine what's below the image in both canvases.
                blend_made();
                const Image& was = *f.under;
                auto under = std::make_shared<Image>(std::max(1, int(std::lround(f.w))), std::max(1, int(std::lround(f.h))));
                for (int j = 0; j < under->h; ++j) {
                    const int row_y = int(std::floor(f.y + (float(j) + 0.5f) * f.h / float(under->h)));
                    const BackdropRow row = row_y >= 0 && row_y < h() ? backdrop_row(row_y) : BackdropRow{};
                    for (int i = 0; i < under->w; ++i) {
                        const int hx = int(std::floor(f.x + (float(i) + 0.5f) * f.w / float(under->w)));
                        const Color U = was.at(i * was.w / under->w, j * was.h / under->h);
                        under->at(i, j) = U >> 24 == 255 || hx < 0 || row_y < 0 || hx >= w() || row_y >= h() ? U : over(U, own_at(size_t(row_y) * size_t(image_.w) + size_t(hx), hx, row));
                    }
                }
                f.under = under;
            }
            fines_.push_back(std::move(f));
            to[id] = uint8_t(fines_.size());
        }
        const size_t d = size_t(y) * size_t(image_.w) + size_t(x);
        const Color S = src.image_.px[s], below = src.small_.px[s];
        // What's here now is only seen while the layer fades.
        const Color D = a < 1 || below >> 24 != 255 ? whole_at(d, x, row) : 0;
        if (S >> 24) {
            const float sa = float(S >> 24) / 255, kept = 1 - a * (1 - sa);
            Color c = 0;
            if (kept > 0.002f)
                for (int i = 0; i < 24; i += 8)
                    c |= uint32_t(std::clamp((a * sa * float(S >> i & 255) + (1 - a) * float(D >> i & 255)) / kept, 0.f, 255.f)) << i;
            image_.px[d] = c | uint32_t(kept * 255 + 0.5f) << 24;
        } else image_.px[d] = uint32_t(plain[D & 255]) | uint32_t(plain[D >> 8 & 255]) << 8 | uint32_t(plain[D >> 16 & 255]) << 16 | plain_alpha;
        hole_count_ += !holes_[d], holes_[d] = to[id], small_.px[d] = below >> 24 == 255 ? below : over(below, D);
        return true;
    }, [&](int x, int y, const int* s) {
        for (int i = 0; i < 4; ++i)
            if (!to[src.holes_[size_t(s[i])]]) return false;
        auto from = [&](const Image& image) { return Ints{int(image.px[size_t(s[0])]), int(image.px[size_t(s[1])]), int(image.px[size_t(s[2])]), int(image.px[size_t(s[3])])}; };
        const size_t d = size_t(y) * size_t(image_.w) + size_t(x);
        const Ints S = from(src.image_), own = alphas(S);
        Ints below = from(src.small_), D{};
        if (a < 1 || !all(alphas(below) == 255)) {
            if (std::exchange(line_y, y) != y) below_row(clip_.x, y, clip_.w, line.data());
            D = over(load(&image_.px[d]), load(&line[size_t(x - clip_.x)])), below = over(below, D);
        }
        Ints now{};
        if (a < 1 || any(own != 0)) {  // The same as above.
            const Floats sa = floats(own) / 255, kept = 1 - a * (1 - sa);
            const Ints none = kept <= 0.002f;
            const Floats by = Floats(pick(none, Ints(Floats{} + 1), Ints(kept)));
            for (int i = 0; i < 24; i += 8) {
                const Ints v = __builtin_convertvector((a * sa * floats(S >> i & 255) + (1 - a) * floats(D >> i & 255)) / by, Ints);
                now |= pick(v > 255, ints(255), v) << i;
            }
            now = (now & ~none) | __builtin_convertvector(kept * 255 + 0.5f, Ints) << 24;
        }
        std::memcpy(&image_.px[d], &now, 16), std::memcpy(&small_.px[d], &below, 16);
        for (size_t i = 0; i < 4; ++i) hole_count_ += !holes_[d + i], holes_[d + i] = to[src.holes_[size_t(s[i])]];
        return true;
    });
}

void Canvas::frost(const Rect& r, int radius, float amount, int reach) {
    const int kReach = std::clamp(reach, 1, 24), kSide = 2 * kReach + 1;
    const Rect to = intersect(r, clip_), from = intersect(r.grown(kReach), bounds());
    const uint32_t k = uint32_t(std::clamp(amount, 0.f, 1.f) * 256);  // Blend factor out of 256.
    if (to.w <= 0 || to.h <= 0 || !k) return;
    // Box blur, horizontal and then vertical, weighted by alpha. Only the rows below the blur are
    // kept, so they stay in the cache.
    struct Sum { uint32_t r, g, b, a; };
    auto add = [](Sum& s, const Sum& in) { s.r += in.r, s.g += in.g, s.b += in.b, s.a += in.a; };
    auto move = [](Sum& s, const Sum& in, const Sum& out) { s.r += in.r - out.r, s.g += in.g - out.g, s.b += in.b - out.b, s.a += in.a - out.a; };
    const int w = from.w, h = from.h, left = to.x - from.x, turns = kSide + 1;
    std::vector<Sum> rows(size_t(to.w) * size_t(turns)), line(size_t(w) + size_t(kSide) + 1), down(static_cast<size_t>(to.w));
    std::vector<int> which(static_cast<size_t>(turns), -1);
    auto row = [&](int asked) -> const Sum* {
        const int y = std::clamp(asked, 0, h - 1), turn = y % turns, py = from.y + y;
        Sum* const out = &rows[size_t(turn) * size_t(to.w)];
        if (std::exchange(which[size_t(turn)], y) == y) return out;
        const size_t start = size_t(py) * size_t(image_.w) + size_t(from.x);
        const BackdropRow under = fines_.empty() ? BackdropRow{} : backdrop_row(py);
        Sum* const px = &line[size_t(kReach)];
        for (int x = 0; x < w; ++x) {
            const Color p = own_at(start + size_t(x), from.x + x, under);
            const uint32_t a = p >> 24;
            px[x] = {(p & 255) * a, (p >> 8 & 255) * a, (p >> 16 & 255) * a, a};
        }
        std::fill_n(line.begin(), kReach, px[0]), std::fill_n(px + w, kReach + 2, px[w - 1]);
        Sum s{};
        for (int x = left - kReach; x <= left + kReach; ++x) add(s, px[x]);
        for (int x = 0; x < to.w; ++x) out[x] = s, move(s, px[left + x + kReach + 1], px[left + x - kReach]);
        return out;
    };
    const int top = to.y - from.y;
    for (int y = top - kReach; y <= top + kReach; ++y) {
        const Sum* in = row(y);
        for (int x = 0; x < to.w; ++x) add(down[size_t(x)], in[x]);
    }
    Divider mean, area;
    for (int y = to.y; y < to.bottom(); ++y) {
        // Read before writing this row.
        const Sum *in = row(y - from.y + kReach + 1), *out = row(y - from.y - kReach);
        const int inset = row_inset(y - r.y, r, radius);
        Color* const px = &image_.px[size_t(y) * size_t(image_.w)];
        for (int x = std::max(to.x, r.x + inset); x < std::min(to.right(), r.right() - inset); ++x) {
            const Sum& s = down[size_t(x - to.x)];
            const Color blurred = s.a ? mean(s.r, s.a) | mean(s.g, s.a) << 8 | mean(s.b, s.a) << 16 | area(s.a, uint32_t(kSide * kSide)) << 24 : 0;
            px[x] = k >= 256 ? blurred : packed(between(lanes(px[x]), lanes(blurred), k));
        }
        for (int x = 0; x < to.w; ++x) move(down[size_t(x)], in[x], out[x]);
    }
}

void Canvas::blur(int size, bool keep_under) {
    if (keep_under) return blur_own(size);
    flatten();
    Image small((w() + size - 1) / size, (h() + size - 1) / size);
    std::vector<std::array<uint32_t, 3>> sums(static_cast<size_t>(small.w));
    Divider mean;
    for (int y = 0; y < small.h; ++y) {
        std::fill(sums.begin(), sums.end(), std::array<uint32_t, 3>{});
        const int rows = std::min(h(), (y + 1) * size) - y * size;
        for (int sy = y * size; sy < y * size + rows; ++sy) {
            const Color* p = &image_.px[size_t(sy) * size_t(image_.w)];
            for (int x = 0; x < small.w; ++x) {
                uint64_t sum = 0;  // A row of up to 256 pixels fits in the lanes.
                for (const Color* const end = p + std::min(size, w() - x * size); p < end; ++p) sum += lanes(*p);
                auto& s = sums[size_t(x)];
                s[0] += uint32_t(sum & 0xffff), s[1] += uint32_t(sum >> 32 & 0xffff), s[2] += uint32_t(sum >> 16 & 0xffff);
            }
        }
        for (int x = 0; x < small.w; ++x) {
            const uint32_t n = uint32_t(rows * std::min(size, w() - x * size));
            const auto& s = sums[size_t(x)];
            small.at(x, y) = 0xff000000u | mean(s[0], n) | mean(s[1], n) << 8 | mean(s[2], n) << 16;
        }
    }
    // Scale back up like `picture` does.
    sample(small, bounds(), clip_, 0, 1, 0, 0, [&](int x, int y, int n, const Color* from) { std::copy_n(from, n, &image_.px[size_t(y) * size_t(image_.w) + size_t(x)]); });
}

// Blurs only the canvas and keeps its alpha. Downscales weighted by alpha and scales back up with
// premultiplied colors, so transparent pixels don't add any.
void Canvas::blur_own(int size) {
    struct Sum { float r = 0, g = 0, b = 0, a = 0; };
    static const auto shares = [] {
        std::array<float, 256> t{};
        for (size_t i = 0; i < 256; ++i) t[i] = float(i) / 255;
        return t;
    }();
    const int sw = (w() + size - 1) / size, sh = (h() + size - 1) / size;
    std::vector<Sum> small(size_t(sw) * size_t(sh));
    for (int y = 0; y < sh; ++y) {
        Sum* const line = &small[size_t(y) * size_t(sw)];
        const int rows = std::min(h(), (y + 1) * size) - y * size;
        for (int sy = y * size; sy < y * size + rows; ++sy) {
            const Color* p = &image_.px[size_t(sy) * size_t(image_.w)];
            for (int x = 0; x < sw; ++x) {
                Sum& s = line[x];
                for (const Color* const end = p + std::min(size, w() - x * size); p < end; ++p) {
                    if (!(*p >> 24)) continue;
                    const float a = shares[*p >> 24];
                    s.r += float(*p & 255) * a, s.g += float(*p >> 8 & 255) * a, s.b += float(*p >> 16 & 255) * a, s.a += a;
                }
            }
        }
        for (int x = 0; x < sw; ++x) {
            const float n = float(rows * std::min(size, w() - x * size));
            line[x].r /= n, line[x].g /= n, line[x].b /= n, line[x].a /= n;
        }
    }
    const Rect a = clip_;
    if (a.w < 1 || a.h < 1) return;
    // Each small row is scaled across once, with its channels apart so the rest is done several
    // pixels at a time.
    const size_t n = size_t(a.w);
    std::vector<float> kept(n * 8);
    std::vector<uint8_t> clear(static_cast<size_t>(sh));
    for (int y = 0; y < sh; ++y) clear[size_t(y)] = std::all_of(&small[size_t(y) * size_t(sw)], &small[size_t(y) * size_t(sw)] + sw, [](const Sum& s) { return s.a == 0; });
    float* lines[2] = {&kept[0], &kept[n * 4]};
    int which[2] = {-1, -1};
    auto line = [&](int row, int other) -> const float* {
        for (int i = 0; i < 2; ++i)
            if (which[i] == row) return lines[i];
        const int to = which[0] == other ? 1 : 0;
        float* const out = lines[to];
        const Sum* from = &small[size_t(row) * size_t(sw)];
        for (size_t i = 0; i < n; ++i) {
            const float u = std::clamp((float(a.x + int(i)) + 0.5f) / float(size) - 0.5f, 0.f, float(sw - 1));
            const int x0 = int(u), x1 = std::min(sw - 1, x0 + 1);
            const float fx = u - float(x0);
            const Sum &p = from[x0], &q = from[x1];
            out[i] = p.r * (1 - fx) + q.r * fx, out[n + i] = p.g * (1 - fx) + q.g * fx;
            out[n * 2 + i] = p.b * (1 - fx) + q.b * fx, out[n * 3 + i] = p.a * (1 - fx) + q.a * fx;
        }
        which[to] = row;
        return out;
    };
    for (int y = a.y; y < a.bottom(); ++y) {
        const float v = std::clamp((float(y) + 0.5f) / float(size) - 0.5f, 0.f, float(sh - 1));
        const int y0 = int(v), y1 = std::min(sh - 1, y0 + 1);
        const float fy = v - float(y0), ky = 1 - fy;
        Color* const out = &image_.px[size_t(y) * size_t(image_.w) + size_t(a.x)];
        if (clear[size_t(y0)] && clear[size_t(y1)]) {
            std::fill_n(out, n, 0);
            continue;
        }
        const float *p = line(y0, y1), *q = line(y1, y0);
        // Four pixels at a time. The last ones are repeated in a full group.
        for (size_t at = 0; at < n; at += 4) {
            const size_t i = n < 4 ? 0 : std::min(at, n - 4);
            auto mixed = [&](size_t channel) {
                Floats a{}, b{};
                std::memcpy(&a, p + n * channel + i, std::min<size_t>(n, 4) * 4), std::memcpy(&b, q + n * channel + i, std::min<size_t>(n, 4) * 4);
                return a * ky + b * fy;
            };
            const Floats al = mixed(3), alpha = al * 255;
            const Ints none = al <= 0.002f;
            const Floats by = Floats((none & Ints(Floats{} + 1)) | (~none & Ints(al)));
            auto channel = [&](size_t c) {
                const Floats s = mixed(c) / by;
                const Ints high = s > 255;
                return __builtin_convertvector(Floats((high & Ints(Floats{} + 255)) | (~high & Ints(s))), Ints);
            };
            const Ints color = ~none & (channel(0) | channel(1) << 8 | channel(2) << 16 | rounded(alpha) << 24);
            std::memcpy(out + i, &color, std::min<size_t>(n, 4) * 4);
        }
    }
}

void Canvas::shimmer(const Image& mask, int x, int y, Color a, Color b, float phase, float alpha) {
    // Two waves of color along the edge of the mask, each with a bright head and a tail. Uses steps
    // much smaller than a pixel, so the movement is smooth.
    constexpr int kSteps = 1024;
    static Color colors[kSteps];
    static uint16_t boost[kSteps];  // Brighter near the head. 256 means unchanged.
    static Color made_a = 0, made_b = 0;
    static bool made = false;
    if (!made || made_a != a || made_b != b) {  // Only depends on the colors, so it can be reused.
        made = true, made_a = a, made_b = b;
        for (int i = 0; i < kSteps; ++i) {
            // Two heads, half a turn apart. Each tail reaches the next head.
            const float behind = float(i) / kSteps, f = behind * 2 - std::floor(behind * 2);
            const float tail = f > 0.92f ? (f - 0.92f) / 0.08f : (1 - f) * (1 - f);
            const Color base = mix(a, b, 0.5f - 0.5f * std::cos(behind * 2 * 6.2832f));
            colors[i] = mix(base, 0xffffffffu, tail * 0.45f) & 0xffffff;
            boost[i] = uint16_t(256 * (0.8f + 0.6f * tail));
        }
    }
    const uint32_t k = uint32_t(std::clamp(alpha, 0.f, 1.f) * 256);
    const int w = mask.w, h = mask.h;
    const uint32_t scale = uint32_t((uint64_t(kSteps) << 16) / uint64_t(std::max(1, 2 * (w + h))));
    const uint32_t head = uint32_t((phase - std::floor(phase)) * kSteps * 65536.f);
    const Rect r = intersect({x, y, w, h}, clip_);
    for (int dy = r.y; dy < r.bottom(); ++dy)
        for (int dx = r.x; dx < r.right(); ++dx) {
            const Color* const at = &mask.px[size_t(dy - y) * size_t(w) + size_t(dx - x)];
            if (!(*at >> 24)) {  // The inside of the mask is empty.
                for (int next = 1; dx + next + 4 <= r.right() && all(alphas(load(at + next)) == 0); next += 4) dx += 4;
                continue;
            }
            if (const uint32_t own = (mask.at(dx - x, dy - y) >> 24) * k >> 8) {
                const int u = dx - x, v = dy - y, left = u, right = w - 1 - u, top = v, bottom = h - 1 - v;
                // Closest side and position along the edge, clockwise.
                const int near = std::min({left, right, top, bottom});
                const int along = near == top ? u : near == right ? w + v : near == bottom ? w + h + (w - u) : 2 * w + h + (h - v);
                const int i = int((head - uint32_t(along) * scale) >> 16) & (kSteps - 1);
                image_.at(dx, dy) = over(colors[i] | std::min(255u, own * boost[i] >> 8) << 24, image_.at(dx, dy));
            }
        }
}

void Canvas::frame(const Sheet& s, int index, int x, int y, int scale) {
    if (s.frames.empty()) return;
    int f = s.frames[size_t(std::clamp(index, 0, s.count() - 1))];
    const Rect from{f % s.columns * s.w, f / s.columns * s.h, s.w, s.h};
    if (scale <= 1) return blit(s.image, from, x, y);
    const Rect a = intersect({x, y, s.w * scale, s.h * scale}, clip_);
    for (int dy = a.y; dy < a.bottom(); ++dy)
        for (int dx = a.x; dx < a.right(); ++dx) {
            const Color c = s.image.at(from.x + (dx - x) / scale, from.y + (dy - y) / scale);
            if (c >> 24) image_.at(dx, dy) = c;
        }
}

static float light_of(Color c) { return (0.299f * float(c & 255) + 0.587f * float(c >> 8 & 255) + 0.114f * float(c >> 16 & 255)) / 255; }

Color Canvas::adapt(const Rect& r, Color c, Color& rim) const {
    rim = 0;
    const Rect a = intersect(r, clip_);
    if (adaptive <= 0 || a.w <= 0 || a.h <= 0) return c;
    // How much of the background is the backdrop, and its average brightness.
    float seen = 0, light = 0;
    for (int y = a.y; y < a.bottom(); ++y)
        for (int x = a.x; x < a.right(); ++x) {
            float s = 0;
            light += light_of(behind(x, y, s)), seen += s;
        }
    const float n = float(a.w * a.h);
    seen /= n, light /= n;
    // Only adapt when the text is mostly over the backdrop, not over panels or images.
    if (seen < 0.6f) return c;
    // Use black or white, whichever has more contrast, with a faint outline in the other color.
    const bool dark_behind = light < 0.5f;
    const Color ink = (dark_behind ? rgb(0xffffff) : rgb(0x000000)) | (c & 0xff000000u);
    rim = see_through(dark_behind ? rgb(0x000000) : rgb(0xffffff), 0.3f * float(c >> 24) / 255);
    return ink;
}

void Canvas::rim_around(const Rect& r, const std::vector<uint8_t>& on, Color rim) {
    if (!(rim >> 24)) return;
    auto lit = [&](int x, int y) { return x >= 0 && y >= 0 && x < r.w && y < r.h && on[size_t(y) * size_t(r.w) + size_t(x)]; };
    for (int y = -1; y <= r.h; ++y)
        for (int x = -1; x <= r.w; ++x)
            if (!lit(x, y) && (lit(x - 1, y) || lit(x + 1, y) || lit(x, y - 1) || lit(x, y + 1))) dot(r.x + x, r.y + y, rim);
}

void Canvas::mask(const char* const* rows, int count, int x, int y, Color c) {
    int w = 0;
    for (int r = 0; r < count; ++r) w = std::max(w, int(std::strlen(rows[r])));
    Color rim = 0;
    const Color ink = adapt({x, y, w, count}, c, rim);
    if (rim >> 24) {
        std::vector<uint8_t> on(size_t(w) * size_t(count), 0);
        for (int r = 0; r < count; ++r)
            for (int i = 0; rows[r][i]; ++i) on[size_t(r) * size_t(w) + size_t(i)] = rows[r][i] == '#';
        rim_around({x, y, w, count}, on, rim);
    }
    for (int r = 0; r < count; ++r)
        for (int i = 0; rows[r][i]; ++i)
            if (rows[r][i] == '#') dot(x + i, y + r, ink);
}

namespace {
struct Glyph {
    int w = 0, h = 0, left = 0, top = 0, advance = 0;
    std::vector<uint8_t> on;
};
struct Face {
    std::vector<uint8_t> file;
    stbtt_fontinfo info{};
    float scale = 0;
    int capitals = 0;
    std::unordered_map<int, Glyph> glyphs;

    Face(const char* asset, float size) {
        if (auto data = read_file(asset_path(asset))) file = std::move(*data);
        if (file.empty() || !stbtt_InitFont(&info, file.data(), 0)) {
            log("missing font %s", asset);
            file.clear();
            return;
        }
        scale = stbtt_ScaleForMappingEmToPixels(&info, size);
        capitals = -get('H').top;
        if (std::string_view(asset).find("Silkscreen") != std::string_view::npos) at_sign(int(size) / 8);
    }
    // The @ of the font is as small as a capital letter and looks like an E, so draw our own.
    void at_sign(int k) {
        static constexpr const char* kAt[] = {".#####.", "#.....#", "#.###.#", "#.#.#.#", "#.####.", "#......", ".#####."};
        Glyph g{7 * k, 7 * k, 0, -capitals - k, 8 * k, std::vector<uint8_t>(size_t(49 * k * k))};
        for (int y = 0; y < g.h; ++y)
            for (int x = 0; x < g.w; ++x) g.on[size_t(y * g.w + x)] = kAt[y / k][x / k] == '#' ? 255 : 0;
        glyphs['@'] = std::move(g);
    }
    const Glyph& get(int code) {
        auto [it, fresh] = glyphs.try_emplace(code);
        Glyph& g = it->second;
        if (!fresh || file.empty()) return g;
        int advance, bearing;
        stbtt_GetCodepointHMetrics(&info, code, &advance, &bearing);
        g.advance = int(std::lround(advance * scale));
        if (uint8_t* bits = stbtt_GetCodepointBitmap(&info, scale, scale, code, &g.w, &g.h, &g.left, &g.top)) {
            g.on.assign(bits, bits + g.w * g.h);
            stbtt_FreeBitmap(bits, nullptr);
        }
        return g;
    }
};
Face& face(Font f) {
    static Face small("fonts/Silkscreen-Bold.ttf", 8), big("fonts/Silkscreen-Bold.ttf", 16), thin("fonts/Silkscreen-Regular.ttf", 8), cased("fonts/PressStart2P-Regular.ttf", 8), cased_big("fonts/PressStart2P-Regular.ttf", 16);
    return f == Font::Cased ? cased : f == Font::CasedBig ? cased_big : f == Font::Small ? small : f == Font::Thin ? thin : big;
}
int next_code(std::string_view s, size_t& i) {
    uint8_t c = uint8_t(s[i++]);
    int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0, code = extra == 3 ? c & 7 : extra == 2 ? c & 15 : extra ? c & 31 : c;
    while (extra-- && i < s.size()) code = code << 6 | (uint8_t(s[i++]) & 63);
    return code;
}
}  // namespace

int Canvas::text_width(std::string_view s, Font font) {
    int w = 0;
    for (size_t i = 0; i < s.size();) w += face(font).get(next_code(s, i)).advance;
    // Don't count the spacing after the last letter.
    return w ? w - (font == Font::Big || font == Font::CasedBig ? 2 : 1) : 0;
}

void Canvas::text(int x, int y, std::string_view s, Color c, Font font) {
    Face& f = face(font);
    for (size_t i = 0; i < s.size();) {
        const Glyph& g = f.get(next_code(s, i));
        const Rect at{x + g.left, y + f.capitals + g.top, g.w, g.h};
        Color rim = 0;
        const Color ink = g.w > 0 ? adapt(at, c, rim) : c;
        if (rim >> 24) {
            std::vector<uint8_t> on(g.on.size());
            for (size_t k = 0; k < on.size(); ++k) on[k] = g.on[k] > 127;
            rim_around(at, on, rim);
        }
        for (int gy = 0; gy < g.h; ++gy)
            for (int gx = 0; gx < g.w; ++gx)
                if (g.on[size_t(gy) * g.w + gx] > 127) dot(at.x + gx, at.y + gy, ink);
        x += g.advance;
    }
}

void Canvas::text_center(int cx, int y, std::string_view s, Color c, Font font) { text(cx - text_width(s, font) / 2, y, s, c, font); }

std::string ellipsis(std::string_view s, int width, Font font) {
    if (Canvas::text_width(s, font) <= width) return std::string(s);
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t from = i;
        next_code(s, i);
        std::string longer = out + std::string(s.substr(from, i - from));
        if (Canvas::text_width(longer + "...", font) > width) break;
        out = longer;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out + "...";
}

std::vector<std::string> wrap(std::string_view s, int width, Font font) {
    std::vector<std::string> lines;
    std::string line;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find_first_of(" \n", at), s.size());
        std::string word(s.substr(at, end - at));
        // Break long words, so nothing the user wrote gets lost.
        while (font == Font::Cased && Canvas::text_width(word, font) > width) {
            size_t fits = 0, next = 0;
            next_code(word, next);
            do fits = next, next < word.size() ? void(next_code(word, next)) : void();
            while (next > fits && Canvas::text_width(std::string_view(word).substr(0, next), font) <= width);
            if (fits == word.size()) break;
            if (!line.empty()) lines.push_back(line), line.clear();
            lines.push_back(word.substr(0, fits)), word.erase(0, fits);
        }
        word = ellipsis(word, width, font);
        if (!word.empty()) {
            if (!line.empty() && Canvas::text_width(line + " " + word, font) > width) lines.push_back(line), line.clear();
            line += (line.empty() ? "" : " ") + word;
        }
        if (end < s.size() && s[end] == '\n' && !line.empty()) lines.push_back(line), line.clear();
        at = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void drop_first_letter(std::string& s) {
    size_t n = s.empty() ? 0 : 1;
    while (n < s.size() && (static_cast<unsigned char>(s[n]) & 0xc0) == 0x80) ++n;
    s.erase(0, n);
}

void drop_last_letter(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xc0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}

void EdgeMelt::keep(const Canvas& c, const Rect& r) {
    band_ = intersect(r, c.bounds()), glasses_ = c.glasses().size(), fines_ = c.fines().size();
    behind_ = Image(std::max(0, band_.w), std::max(0, band_.h));
    for (int y = 0; y < behind_.h; ++y) std::copy_n(&c.image().px[size_t(band_.y + y) * size_t(c.w()) + size_t(band_.x)], behind_.w, &behind_.px[size_t(y) * size_t(behind_.w)]);
}

void EdgeMelt::draw(Canvas& c, int above, int below, bool sides, int most) const {
    const int deep = std::min(most, (sides ? band_.w : band_.h) / 4);
    if (deep <= 0 || behind_.empty()) return;
    // Reaches full strength after 6 pixels, otherwise a slightly cut row looks broken.
    auto whole_at = [](int left) {
        const float k = std::clamp(float(left) / 6.f, 0.f, 1.f);
        return k * k * (3 - 2 * k);
    };
    c.melt(glasses_, fines_, {float(band_.x), float(band_.y), float(band_.w), float(band_.h), float(deep), whole_at(above), whole_at(below), sides}, float(behind_.at(band_.w / 2, band_.h / 2) >> 24) / 255);
    if (sides) {
        // By rows, which is much faster than by columns.
        std::vector<float> amounts(size_t(band_.w), 0);
        for (int i = 0; i < deep; ++i) {
            const float d = 1 - float(i) / float(deep), depth = d * d * (3 - 2 * d);
            amounts[size_t(i)] = depth * whole_at(above), amounts[size_t(band_.w - 1 - i)] = depth * whole_at(below);
        }
        return c.toward(behind_, band_.x, band_.y, amounts);
    }
    Image line(band_.w, 1);
    auto melt = [&](bool top, int left) {
        const float strength = whole_at(left);
        if (strength <= 0) return;
        for (int i = 0; i < deep; ++i) {
            const int y = top ? i : band_.h - 1 - i;
            const float d = 1 - float(i) / float(deep), depth = d * d * (3 - 2 * d);
            std::copy_n(behind_.px.begin() + ptrdiff_t(y) * band_.w, band_.w, line.px.begin());
            c.toward(line, band_.x, band_.y + y, depth * strength);
        }
    };
    melt(true, above), melt(false, below);
}

}  // namespace catui
