#include "ui/avatar.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "ui/app.hpp"

namespace catui {
namespace {

enum class Eye { Dot, Star, Happy, Sleepy, Round, Wink };
enum class Mouth { Cat, Open, O, Tongue, Fang, Smirk };
struct Face {
    Named name;
    Eye left, right;
    Mouth mouth;
    bool blush = false, shades = false, bitten = false;
};
const Face kFaces[] = {
    {{"estrela", "star"}, Eye::Dot, Eye::Star, Mouth::Fang, true},
    {{"feliz", "happy"}, Eye::Happy, Eye::Happy, Mouth::Open, true},
    {{"sono", "sleepy"}, Eye::Sleepy, Eye::Sleepy, Mouth::Cat},
    {{"surpreso", "surprised"}, Eye::Round, Eye::Round, Mouth::O},
    {{"piscadinha", "wink"}, Eye::Dot, Eye::Wink, Mouth::Tongue, true},
    {{"marrento", "cool"}, Eye::Dot, Eye::Dot, Mouth::Smirk, false, true},
    {{"orelha mordida", "bitten ear"}, Eye::Dot, Eye::Dot, Mouth::Cat, false, false, true},
};
constexpr int kCats = int(std::size(kFaces));

bool disc(float x, float y, float cx, float cy, float rx, float ry) { return (x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry) <= 1; }
bool polygon(float x, float y, std::initializer_list<std::pair<float, float>> points) {
    bool in = false;
    const auto* p = points.begin();
    for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
        if ((p[i].second > y) != (p[j].second > y) && x < (p[j].first - p[i].first) * (y - p[i].second) / (p[j].second - p[i].second) + p[i].first) in = !in;
    return in;
}
bool star(float x, float y) {
    const float a = std::atan2(y, x) + 1.5708f, d = std::hypot(x, y), k = 0.5f + 0.5f * std::cos(5 * a);
    return d <= 0.42f + 0.52f * k * k;
}
bool heart(float x, float y) {
    x *= 1.2f, y = -y * 1.25f + 0.3f;
    const float q = x * x + y * y - 1;
    return q * q * q - x * x * y * y * y <= 0;
}
bool paw(float x, float y) {
    return disc(x, y, 0, 0.38f, 0.45f, 0.36f) || disc(x, y, -0.64f, -0.12f, 0.2f, 0.25f) || disc(x, y, -0.23f, -0.55f, 0.2f, 0.25f) ||
           disc(x, y, 0.23f, -0.55f, 0.2f, 0.25f) || disc(x, y, 0.64f, -0.12f, 0.2f, 0.25f);
}
bool bolt(float x, float y) { return polygon(x, y, {{0.2f, -0.95f}, {-0.55f, 0.12f}, {-0.02f, 0.12f}, {-0.25f, 0.95f}, {0.58f, -0.2f}, {0.04f, -0.2f}}); }
bool moon(float x, float y) { return disc(x, y, 0, 0, 0.82f, 0.82f) && !disc(x, y, 0.4f, -0.28f, 0.66f, 0.66f); }
bool crown(float x, float y) {
    return polygon(x, y, {{-0.85f, 0.55f}, {-0.85f, -0.45f}, {-0.42f, 0.05f}, {0, -0.7f}, {0.42f, 0.05f}, {0.85f, -0.45f}, {0.85f, 0.55f}});
}
bool controller(float x, float y) {
    const float ax = std::fabs(x);
    const bool body = std::fabs(y + 0.06f) <= 0.32f && ax <= 0.5f;
    return (body || disc(ax, y, 0.46f, -0.08f, 0.3f, 0.36f) || disc(ax, y, 0.54f, 0.2f, 0.23f, 0.34f)) && !disc(x, y, 0, 0.42f, 0.34f, 0.26f) &&
           !(std::fabs(x + 0.38f) <= 0.17f && std::fabs(y + 0.1f) <= 0.06f) && !(std::fabs(x + 0.38f) <= 0.06f && std::fabs(y + 0.1f) <= 0.17f) &&
           !disc(x, y, 0.28f, -0.02f, 0.08f, 0.08f) && !disc(x, y, 0.47f, -0.18f, 0.08f, 0.08f);
}
bool cup(float x, float y) {
    const float ax = std::fabs(x);
    const bool bowl = (std::fabs(y + 0.42f) <= 0.24f && ax <= 0.44f) || (y > -0.2f && disc(x, y, 0, -0.2f, 0.44f, 0.42f));
    const bool handle = disc(ax, y, 0.48f, -0.34f, 0.28f, 0.26f) && !disc(ax, y, 0.48f, -0.34f, 0.15f, 0.13f);
    return (bowl || handle) || (ax <= 0.1f && std::fabs(y - 0.35f) <= 0.2f) || (ax <= 0.34f && std::fabs(y - 0.56f) <= 0.1f);
}
using Shape = bool (*)(float, float);
struct Icon {
    Named name;
    Shape shape;
};
const Icon kIcons[] = {{{"controle", "pad"}, controller}, {{"estrela", "star"}, star}, {{"coração", "heart"}, heart}, {{"patinha", "paw"}, paw},
                       {{"raio", "bolt"}, bolt},          {{"lua", "moon"}, moon},     {{"coroa", "crown"}, crown},   {{"troféu", "cup"}, cup}};

constexpr int kSide = 20;  // Cats are 18 x 14 with their outline, icons 16 x 16.
struct Grid {
    std::array<std::array<Color, kSide>, kSide> at{};
    int w = 0, h = 0;
    void set(int x, int y, Color c) {
        if (x >= 0 && y >= 0 && x < w && y < h) at[size_t(y)][size_t(x)] = c;
    }
    bool on(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && at[size_t(y)][size_t(x)]; }
    void outline(Color rim) {
        Grid g = *this;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (!on(x, y) && (on(x - 1, y) || on(x + 1, y) || on(x, y - 1) || on(x, y + 1))) g.at[size_t(y)][size_t(x)] = rim;
        *this = g;
    }
};

float lightness(Color c) { return (0.3f * float(c & 255) + 0.59f * float(c >> 8 & 255) + 0.11f * float(c >> 16 & 255)) / 255.f; }

const char* const kCat[] = {"..##..........##..", ".####........####.", ".#####......#####.", ".################.", "##################",
                            "##################", "##################", "##################", "##################", "##################",
                            "##################", ".################.", "..##############..", "....##########...."};

Grid cat_cells(const Face& f, Color fur, int marks) {
    Grid g;
    g.w = 20, g.h = 16;
    const Color ink = brand::ink, cream = brand::cream, dark = mix(fur, ink, 0.32f), pink = rgb(0xff9fb5);
    auto put = [&](int x, int y, Color c) { g.set(x + 1, y + 1, c); };
    auto inside = [&](int x, int y) { return g.on(x + 1, y + 1); };
    for (int y = 0; y < 14; ++y)
        for (int x = 0; x < 18; ++x)
            if (kCat[y][x] == '#') put(x, y, fur);
    if (f.bitten) put(15, 0, 0), put(16, 1, 0), put(16, 2, 0);
    auto patch = [&](int x0, int y0, int x1, int y1, Color c) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (inside(x, y)) put(x, y, c);
    };
    switch (marks) {
        case 1:
            for (auto [x, y] : {std::pair{6, 4}, {7, 3}, {8, 4}, {9, 4}, {10, 3}, {11, 4}, {0, 7}, {1, 7}, {0, 9}, {1, 9}, {16, 7}, {17, 7}, {16, 9}, {17, 9}})
                put(x, y, dark);
            break;
        case 2: patch(2, 3, 5, 6, dark), patch(12, 3, 13, 4, dark); break;
        case 3:
            patch(5, 9, 12, 13, cream), patch(8, 3, 9, 8, cream);
            break;
        case 4: patch(0, 0, 6, 4, brand::orange), patch(12, 8, 17, 12, rgb(0x3a3a46)); break;
    }
    put(2, 1, pink), put(2, 2, pink), put(3, 2, pink);
    put(15, 1, pink), put(15, 2, pink), put(14, 2, pink);
    // Dark eyes with a white highlight. Use a darker shade on dark fur, so they stay visible.
    const Color eye = lightness(fur) < 0.3f ? rgb(0x0b0806) : ink, shine = rgb(0xffffff);
    auto draw_eye = [&](Eye e, int bx, int by) {
        switch (e) {
            case Eye::Dot: put(bx + 1, by + 1, shine), put(bx + 2, by + 1, eye), put(bx + 1, by + 2, eye), put(bx + 2, by + 2, eye); break;
            case Eye::Happy: put(bx, by + 2, eye), put(bx + 1, by + 1, eye), put(bx + 2, by + 1, eye), put(bx + 3, by + 2, eye); break;
            case Eye::Sleepy: put(bx, by + 2, eye), put(bx + 1, by + 2, eye), put(bx + 2, by + 2, eye), put(bx + 3, by + 2, eye); break;
            case Eye::Wink: put(bx, by + 1, eye), put(bx + 1, by + 2, eye), put(bx + 2, by + 2, eye), put(bx + 3, by + 1, eye); break;
            case Eye::Round:
                for (auto [x, y] : {std::pair{1, 0}, {2, 0}, {0, 1}, {3, 1}, {0, 2}, {3, 2}, {1, 3}, {2, 3}}) put(bx + x, by + y, eye);
                put(bx + 1, by + 1, cream), put(bx + 2, by + 1, cream), put(bx + 1, by + 2, cream), put(bx + 2, by + 2, eye);
                break;
            case Eye::Star: {
                static const char* const kStar[] = {"..#..", "#####", ".###.", "##.##"};
                // Add a shadow below the teeth on light fur.
                if (lightness(fur) > 0.75f)
                    for (int y = 0; y < 4; ++y)
                        for (int x = 0; x < 5; ++x)
                            if (kStar[y][x] == '#') put(bx - 1 + x, by + y + 1, mix(fur, ink, 0.4f));
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 5; ++x)
                        if (kStar[y][x] == '#') put(bx - 1 + x, by + y, rgb(0xffffff));
                break;
            }
        }
    };
    if (f.shades) {
        patch(3, 6, 6, 7, ink), patch(11, 6, 14, 7, ink), patch(7, 6, 10, 6, ink), put(2, 6, ink), put(15, 6, ink);
        put(4, 6, cream), put(12, 6, cream);
    } else draw_eye(f.left, 3, 5), draw_eye(f.right, 11, 5);
    const Color inside_red = rgb(0x8a1f2c);
    put(8, 9, pink), put(9, 9, pink);
    auto w = [&] { put(8, 10, ink), put(9, 10, ink), put(7, 11, ink), put(10, 11, ink), put(6, 10, ink), put(11, 10, ink); };
    switch (f.mouth) {
        case Mouth::Cat: w(); break;
        case Mouth::Fang:
        case Mouth::Tongue: w(), put(10, 12, lightness(fur) > 0.8f ? mix(cream, ink, 0.15f) : cream); break;
        case Mouth::Open:
            for (int x = 6; x <= 11; ++x) put(x, 10, ink);
            put(6, 11, ink), put(11, 11, ink), put(7, 11, inside_red), put(8, 11, inside_red), put(9, 11, inside_red), put(10, 11, inside_red);
            put(7, 12, ink), put(8, 12, ink), put(9, 12, ink), put(10, 12, ink);
            break;
        case Mouth::O: put(8, 10, ink), put(9, 10, ink), put(7, 11, ink), put(8, 11, inside_red), put(9, 11, inside_red), put(10, 11, ink), put(8, 12, ink), put(9, 12, ink); break;
        case Mouth::Smirk: put(8, 10, ink), put(9, 10, ink), put(10, 10, ink), put(11, 10, ink), put(12, 9, ink); break;
    }
    if (f.blush) put(2, 9, pink), put(3, 9, pink), put(14, 9, pink), put(15, 9, pink);
    g.outline(mix(ink, fur, 0.2f));
    return g;
}

Grid icon_cells(Shape shape, Color fur) {
    Grid g;
    g.w = g.h = 18;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            if (shape((float(x) + 0.5f) / 8 - 1, (float(y) + 0.5f) / 8 - 1)) g.set(x + 1, y + 1, fur);
    Grid lit = g;
    for (int y = 1; y < 17; ++y)
        for (int x = 1; x < 17; ++x)
            if (g.on(x, y)) {
                if (!g.on(x, y - 1)) lit.set(x, y, mix(fur, brand::cream, 0.4f));
                else if (!g.on(x, y + 1)) lit.set(x, y, mix(fur, brand::ink, 0.25f));
            }
    lit.outline(mix(brand::ink, fur, 0.2f));
    return lit;
}

// Horizontal inset of a rounded rectangle on row y.
int inset(int y, int h, int radius) {
    const int from = std::min(y, h - 1 - y);
    if (from >= radius) return 0;
    const float d = float(radius) - float(from) - 0.5f;
    return int(std::ceil(float(radius) - std::sqrt(std::max(0.f, float(radius * radius) - d * d)) - 0.01f));
}

}  // namespace

const std::vector<Named>& avatar_faces() {
    static const std::vector<Named> all = [] {
        std::vector<Named> out;
        for (const Face& f : kFaces) out.push_back(f.name);
        for (const Icon& i : kIcons) out.push_back(i.name);
        return out;
    }();
    return all;
}
int avatar_cats() { return kCats; }

const std::vector<Swatch>& avatar_furs() {
    static const std::vector<Swatch> all = {
        {brand::orange, "laranja", "orange"}, {rgb(0x3a3a46), "preto", "black"},  {rgb(0xf6f0e4), "branco", "white"},
        {rgb(0xa3a9b5), "cinza", "grey"},     {rgb(0x9a6236), "marrom", "brown"}, {rgb(0xffd8a0), "creme", "cream"},
        {rgb(0xff9ec7), "rosa", "pink"},      {rgb(0x86b8ff), "azul", "blue"},    {rgb(0xd9661f), "gengibre", "ginger"},
        {rgb(0xffd24a), "dourado", "golden"}, {rgb(0x5c3a24), "chocolate", "chocolate"}, {rgb(0xd3d8e0), "prata", "silver"},
        {rgb(0xc9a8e8), "lilás", "lilac"},    {rgb(0x9fe0bf), "menta", "mint"},   {rgb(0xe0504a), "vermelho", "red"},
        {rgb(0x6f7fa8), "ardósia", "slate"},
    };
    return all;
}
const std::vector<Named>& avatar_marks() {
    static const std::vector<Named> all = {{"liso", "plain"}, {"listrado", "tabby"}, {"manchas", "spots"}, {"smoking", "tuxedo"}, {"malhado", "calico"}};
    return all;
}
const std::vector<Swatch>& avatar_colors() {
    static const std::vector<Swatch> all = {
        {brand::leaf, "verde", "green"},    {rgb(0x3f67d8), "azul", "blue"},      {rgb(0x8b52d9), "roxo", "purple"},
        {rgb(0xd9486a), "vermelho", "red"}, {rgb(0xe5862a), "laranja", "orange"}, {rgb(0x24a89c), "turquesa", "teal"},
        {rgb(0x4b4f5e), "cinza", "grey"},   {rgb(0xd8b21e), "amarelo", "yellow"}, {rgb(0xf27ab0), "rosa", "pink"},
        {rgb(0x5fc2f0), "céu", "sky"},      {rgb(0x6fd6a0), "menta", "mint"},     {rgb(0xb89cf0), "lilás", "lilac"},
        {rgb(0xffb38a), "pêssego", "peach"}, {rgb(0x2a3566), "marinho", "navy"},   {rgb(0x7a2a4a), "vinho", "wine"},
        {rgb(0x1d1f27), "noite", "night"},
    };
    return all;
}
const std::vector<Named>& avatar_backs() {
    static const std::vector<Named> all = {{"liso", "plain"}, {"bolinhas", "dots"}, {"listras", "stripes"}, {"estrelinhas", "stars"}};
    return all;
}

Image pixel_picture(const Image& photo) {
    Image out = cover_fit(photo, kPictureSide, kPictureSide);
    for (Color& p : out.px) p |= 0xff000000u;
    return out;
}

static std::map<std::string, Image>& kept_pictures() {
    static std::map<std::string, Image> all;
    return all;
}
const Image& profile_picture(const Profile& p) {
    static const Image none;
    if (!p.avatar.picture) return none;
    const fs::path file = profile_folder(p) / "avatar.png";
    auto& all = kept_pictures();
    auto it = all.find(file.string());
    if (it == all.end()) it = all.emplace(file.string(), load_image(file.string())).first;
    return it->second;
}
Image picture_from(const std::string& pixels) {
    Image out(kPictureSide, kPictureSide, 0);
    if (pixels.size() != out.px.size() * 3) return {};
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = rgb(uint32_t(uint8_t(pixels[i * 3])) << 16 | uint32_t(uint8_t(pixels[i * 3 + 1])) << 8 | uint8_t(pixels[i * 3 + 2]));
    return out;
}
void forget_profile_pictures() { kept_pictures().clear(); }

static Grid cells_of(const Avatar& a) {
    const auto& furs = avatar_furs();
    const Color fur = furs[size_t(std::clamp(a.fur, 0, int(furs.size()) - 1))].color;
    const int face = std::clamp(a.face, 0, int(avatar_faces().size()) - 1);
    return face < kCats ? cat_cells(kFaces[face], fur, a.marks) : icon_cells(kIcons[face - kCats].shape, fur);
}

void draw_head(Canvas& c, int cx, int cy, const Avatar& a) {
    const Grid g = cells_of(a);
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x)
            if (const Color p = g.at[size_t(y)][size_t(x)]) c.fill({cx - g.w / 2 + x, cy - g.h / 2 + y, 1, 1}, p);
}

void draw_avatar(Canvas& c, const Rect& r, const Avatar& a, int radius, const Image* picture, bool rim) {
    radius = std::min(radius, std::min(r.w, r.h) / 2);
    if (a.picture && picture && !picture->empty() && !rim) return c.picture(cover_fit(*picture, r.w, r.h), r, radius, 1, 0, 0);
    if (a.picture && picture && !picture->empty()) {
        Image big(r.w, r.h);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) big.at(x, y) = picture->at(x * picture->w / r.w, y * picture->h / r.h);
        c.fill_round(r, mix(big.at(r.w / 2, r.h / 2), brand::cream, 0.3f), radius);
        c.picture(big, r.grown(-1), std::max(0, radius - 1), 1, 0, 0);
        return;
    }
    const auto& colors = avatar_colors();
    const Color back = colors[size_t(std::clamp(a.color, 0, int(colors.size()) - 1))].color;
    c.fill_round(r, rim ? mix(back, brand::cream, 0.25f) : back, radius);
    if (rim) c.fill_round(r.grown(-1), back, std::max(0, radius - 1));
    if (a.back > 0) {
        const Color print = mix(back, lightness(back) > 0.5f ? brand::ink : brand::cream, 0.14f);
        for (int y = 1; y < r.h - 1; ++y) {
            const int in = std::max(1, inset(y, r.h, radius));
            for (int x = in; x < r.w - in; ++x) {
                bool on = false;
                if (a.back == 1) on = y % 6 == 2 && (x + (y / 6 % 2) * 3) % 6 == 2;
                else if (a.back == 2) on = (x + y) % 8 < 3;
                else {
                    const int sx = (x + (y / 10 % 2) * 5) % 10, sy = y % 10;
                    on = (sx == 5 && sy >= 4 && sy <= 6) || (sy == 5 && sx >= 4 && sx <= 6);
                }
                if (on) c.fill({r.x + x, r.y + y, 1, 1}, print);
            }
        }
    }
    const int face = std::clamp(a.face, 0, int(avatar_faces().size()) - 1);
    const Grid g = cells_of(a);
    const int s = std::max(1, std::min((r.w - 2) * 4 / 5 / g.w, (r.h - 2) * 4 / 5 / g.h));
    const int x0 = r.x + (r.w - g.w * s) / 2, y0 = r.y + (r.h - g.h * s) / 2 + (face < kCats ? s : 0);
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x)
            if (const Color p = g.at[size_t(y)][size_t(x)]) c.fill({x0 + x * s, y0 + y * s, s, s}, p);
}

}  // namespace catui
