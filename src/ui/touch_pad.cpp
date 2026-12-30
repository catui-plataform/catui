#include "ui/touch_pad.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/haptics.hpp"
#include "ui/app.hpp"

namespace catui {
namespace {

using Mask = const char* const*;
const char* const kHome[] = {"....#....", "...###.#.", "..######.", ".#######.", "#########", ".#######.", ".##...##.", ".##...##.", ".##...##."};
const char* const kHurry[] = {".........", "#...#....", "##..##...", "###.###..", "#######..", "###.###..", "##..##...", "#...#....", "........."};
const char* const kTriangle[] = {"......#......", ".....###.....", ".....#.#.....", "....##.##....", "....#...#....", "...##...##...", "...#.....#...",
                                 "..##.....##..", "..#.......#..", ".##.......##.", ".###########.", ".............", "............."};
const char* const kCircle[] = {"....#####....", "..###...###..", ".##.......##.", ".#.........#.", "##.........##", "#...........#", "#...........#",
                               "#...........#", "##.........##", ".#.........#.", ".##.......##.", "..###...###..", "....#####...."};
const char* const kCross[] = {".............", ".##.......##.", ".###.....###.", "..###...###..", "...###.###...", "....#####....", ".....###.....",
                              "....#####....", "...###.###...", "..###...###..", ".###.....###.", ".##.......##.", "............."};
const char* const kSquare[] = {".............", ".###########.", ".#.........#.", ".#.........#.", ".#.........#.", ".#.........#.", ".#.........#.",
                               ".#.........#.", ".#.........#.", ".#.........#.", ".#.........#.", ".###########.", "............."};

struct Face {
    Pad pad;
    float dx, dy;  // In distances from the center.
    const char* label;
    Mask icon;
    Color color;
};
constexpr Color kWhite = rgb(0xffffff);
const std::vector<Face> kNintendo{{Pad::X, 0, -1, "X", nullptr, kWhite}, {Pad::B, 0, 1, "B", nullptr, kWhite}, {Pad::Y, -1, 0, "Y", nullptr, kWhite}, {Pad::A, 1, 0, "A", nullptr, kWhite}};
const std::vector<Face> kXbox{{Pad::X, 0, -1, "Y", nullptr, kWhite}, {Pad::B, 0, 1, "A", nullptr, kWhite}, {Pad::Y, -1, 0, "X", nullptr, kWhite}, {Pad::A, 1, 0, "B", nullptr, kWhite}};
const std::vector<Face> kSymbols{{Pad::X, 0, -1, "", kTriangle, rgb(0x35b58d)}, {Pad::B, 0, 1, "", kCross, rgb(0x6f9be8)}, {Pad::Y, -1, 0, "", kSquare, rgb(0xdb7fb4)}, {Pad::A, 1, 0, "", kCircle, rgb(0xe2514f)}};

enum class Buttons { Two, Six, Nintendo, Xbox, Symbols, N64 };
struct Kit {
    const char* system;
    Buttons buttons;
    bool shoulders = false, triggers = false;
    int sticks = 0;
    bool stick_first = false;  // The left stick is above the cross.
    const char *select = "SELECT", *start = "START";
    const char* names[4] = {"L", "R", "L2", "R2"};
};
const Kit kKits[] = {
    {"gba", Buttons::Two, true},
    {"gb", Buttons::Two},
    {"nes", Buttons::Two},
    {"snes", Buttons::Nintendo, true},
    {"megadrive", Buttons::Six, false, false, 0, false, "MODE"},
    {"n64", Buttons::N64, true, true, 1, true, "", "START", {"L", "R", "Z", ""}},
    {"nds", Buttons::Nintendo, true},
    {"3ds", Buttons::Nintendo, true, false, 1, true},
    {"gamecube", Buttons::Nintendo, true, true, 2, true, "", "START", {"", "Z", "L", "R"}},
    {"wii", Buttons::Nintendo, true, true, 2, true, "-", "+"},
    {"dreamcast", Buttons::Xbox, false, true, 1, true, "", "START", {"", "", "L", "R"}},
    {"ps1", Buttons::Symbols, true, true, 2, false, "SELECT", "START", {"L1", "R1", "L2", "R2"}},
    {"psp", Buttons::Symbols, true, false, 1},
    {"ps2", Buttons::Symbols, true, true, 2, false, "SELECT", "START", {"L1", "R1", "L2", "R2"}},
    {"ps3", Buttons::Symbols, true, true, 2, false, "SELECT", "START", {"L1", "R1", "L2", "R2"}},
    {"ps4", Buttons::Symbols, true, true, 2, false, "SHARE", "OPTIONS", {"L1", "R1", "L2", "R2"}},
    {"switch", Buttons::Nintendo, true, true, 2, true, "-", "+", {"L", "R", "ZL", "ZR"}},
    {"switch2", Buttons::Nintendo, true, true, 2, true, "-", "+", {"L", "R", "ZL", "ZR"}},
    {"wiiu", Buttons::Nintendo, true, true, 2, true, "-", "+", {"L", "R", "ZL", "ZR"}},
};
const Kit* kit_of(const System* system) {
    for (const Kit& k : kKits)
        if (system && std::strcmp(system->id, k.system) == 0) return &k;
    return nullptr;
}

constexpr float kTall = 360;  // The layouts are made for this height, and scaled to the one of the canvas.
constexpr float kNarrowest = 600;  // A body needs this much at that height.
constexpr float kNear = 9;  // Reach of a button around it. Between two of them, a finger presses both.
constexpr float kInset = 28;  // A finger this close to the edge of the screen is read as this far in, so the corners always answer.
constexpr double kShown = 0.12;  // Seconds that button stays down after a tap, so it is seen.
constexpr int kWays[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
constexpr Pad kArms[4] = {Pad::Up, Pad::Down, Pad::Left, Pad::Right};

// Draws text or an icon on an image that starts at `area` of the canvas.
template <class Draw>
void write_on(Image& image, const Rect& area, Draw draw) {
    Canvas c;
    c.resize(area.w, area.h), c.restore(image);
    draw(c, -area.x, -area.y);
    image = c.image();
}

}  // namespace

// Makes the keys of a layout, in units of a screen of kTall.
class PadMaker {
public:
    PadMaker(TouchPad& pad, int w, int h, Color light, float opacity) : pad_(pad), k_(float(h) / kTall), w(float(w) / k_), light_(light), opacity_(opacity), plate_({0, 0, w, h}) {}

    void gba() {
        const Color body = rgb(0x4a45a8), button = rgb(0xc9c6e0), ink = rgb(0x4a4870), print = rgb(0xd6d4f5);
        body_ = true;
        case_of(body);
        lens({142, 6, w - 284, 346}, {16, 16, 32, 32}, rgb(0x14141b));
        room({160, 19, w - 320, 320});
        plate_.recess(circle(70, 152, 62), body, 0.12f), plate_.recess(pill(w - 72, 158, 136, 66, -32), body, 0.12f);
        holes(w - 110, 236, 7, 11, body), lamp(151, 179);
        print_left(58, 256, "START", print), print_left(58, 288, "SELECT", print);
        ready();
        key(Pad::L, box(8, 6, 118, 30, {24, 8, 8, 6}), button, 4, false, "L", nullptr, ink), key(Pad::R, box(w - 126, 6, 118, 30, {8, 24, 6, 8}), button, 4, false, "R", nullptr, ink);
        cross(70, 152, 108, 36, button);
        key(Pad::B, circle(w - 100, 176, 25), button, 4, true, "B", nullptr, ink), key(Pad::A, circle(w - 43, 140, 25), button, 4, true, "A", nullptr, ink);
        key(Pad::Start, circle(40, 256, 10), button, 3, true), key(Pad::Select, circle(40, 288, 10), button, 3, true);
        const Color small = mix(body, kWhite, 0.16f);
        key(TouchPad::Kind::Menu, pill(44, 326, 44, 26), small, kHome), key(TouchPad::Kind::Hurry, pill(96, 326, 44, 26), small, kHurry);
    }

    void psp() {
        const Color body = rgb(0x23242a), button = rgb(0x3f414b), grey = rgb(0x565964), print = rgb(0xb9bcc8);
        body_ = true;
        case_of(body, 0.18f, -0.3f);
        lens({114, 4, w - 228, 326}, {10, 10, 10, 10}, rgb(0x0b0b0e));
        room({120, 8, w - 240, 316});
        plate_.recess(circle(w - 56, 116, 49), body, 0.2f, 0.2f), plate_.recess(circle(56, 232, 33), rgb(0x15151a), 0.55f);
        holes(w - 76, 212, 5, 10, body), lamp(244, 345);
        print_right(w - 248, 345, "SELECT", print), print_right(w - 160, 345, "START", print);
        ready();
        key(Pad::L, box(8, 8, 96, 26, {20, 6, 6, 6}), grey, 4, false, "L"), key(Pad::R, box(w - 104, 8, 96, 26, {6, 20, 6, 6}), grey, 4, false, "R");
        split_cross(56, 116, 31, 30, button);
        for (const Face& f : kSymbols) key(f.pad, circle(w - 56 + f.dx * 30, 116 + f.dy * 30, 16.5f), button, 4, true, "", f.icon, f.color);
        stick(Pad::L3, 56, 232, 25, 33, rgb(0x4a4c57));
        key(Pad::Select, pill(w - 226, 345, 32, 13), grey, 2, false), key(Pad::Start, pill(w - 138, 345, 32, 13), grey, 2, false);
        key(TouchPad::Kind::Menu, pill(146, 345, 48, 20), grey, kHome, 2), key(TouchPad::Kind::Hurry, pill(202, 345, 48, 20), grey, kHurry, 2);
    }

    // Gray in the light theme and graphite in the dark one.
    void ps1(bool wide, bool dark) {
        if (dark) dual_shock({rgb(0x46474d), rgb(0x4e4f56), rgb(0x3a3b41), rgb(0x202024), rgb(0x65666e), rgb(0x2f3036), rgb(0x73747c), rgb(0x73747c), rgb(0x1d1e22), rgb(0xb3b4bb), rgb(0x5cf06a), -0.16f, 0.12f, 0.3f}, wide);
        else dual_shock({rgb(0xc6c5c3), rgb(0xb9b8b7), rgb(0xa9a8a8), rgb(0x5d5c5c), rgb(0x4b4c52), rgb(0x4b4c52), rgb(0x6d6e74), rgb(0x5a5b62), rgb(0x2a2b30), rgb(0x5c5c62), rgb(0x5cf06a), -0.16f, 0.12f, 0.3f}, wide);
    }
    void ps2(bool wide) { dual_shock({rgb(0x202126), rgb(0x272932), rgb(0x202126), rgb(0x0c0d11), rgb(0x363a45), rgb(0x363a45), rgb(0x585a62), rgb(0x484b56), rgb(0x121318), rgb(0x9599a8), rgb(0x5b86ff), -0.3f, 0.3f, 0.15f}, wide); }

    struct Dress {
        Color body, dish, well, arrow, button, face, shoulder, cap, gate, print, lamp;
        float bottom, depth, rim;  // Light at the bottom of the body, depth of the wells and light of their edges.
    };
    void dual_shock(const Dress& d, bool wide) {
        constexpr float kMargin = 8;
        // The sides take what a 4:3 or a 16:9 screen leaves.
        const float side = std::max(150.f, (w - (wide ? 580 : 438)) / 2), edge = side - 9, inner = edge - kMargin;
        const float cross_x = edge / 2, m = std::min(1.f, (cross_x - 10) / 77);
        const float cross_y = 188 - 44 * m, stick_x = cross_x + 28 * m, stick_y = cross_y + 122 * m;
        body_ = true;
        case_of(d.body, 0.12f, d.bottom);
        for (const bool right : {false, true}) {
            auto x = [&](float v) { return right ? w - v : v; };
            plate_.plastic(circle(x(cross_x), cross_y, 77 * m), d.dish, {0.12f, -0.16f, 6, 0.4f, d.rim});
            plate_.recess(Solid::cross(x(cross_x) * k_, cross_y * k_, 138 * m * k_, 50 * m * k_, 7 * k_), d.well, d.depth, d.rim);
            plate_.recess(circle(x(stick_x), stick_y, 35 * m), d.gate, 0.55f);
            ribs(right ? w - inner : 60, 316, inner - 60, 7, d.body);
        }
        for (const auto& way : kWays) plate_.triangle((cross_x + float(way[0]) * 59 * m) * k_, (cross_y + float(way[1]) * 59 * m) * k_, 10 * m * k_, way[0], way[1], d.arrow, 1);
        lens({side - 7, 10, w - 2 * side + 14, 340}, {10, 10, 10, 10}, rgb(0x0b0b0e));
        room({side, 17, w - 2 * side, 326});
        print_at(28, 339, "SELECT", d.print), print_at(w - 28, 339, "START", d.print);
        lamp(w - 18, 70, d.lamp);
        ready();
        const float third = std::min(40.f, stick_x - 35 * m - 2 * kMargin);
        const float half = (inner - kMargin - 4) / 2, second = kMargin + half + 4;
        key(Pad::L2, box(kMargin, kMargin, half, 34, {22, 3, 3, 10}), d.shoulder, 4, false, "L2"), key(Pad::R2, box(w - kMargin - half, kMargin, half, 34, {3, 22, 10, 3}), d.shoulder, 4, false, "R2");
        key(Pad::L, box(second, kMargin, half, 34, {3, 6, 17, 3}), d.shoulder, 4, false, "L1"), key(Pad::R, box(w - second - half, kMargin, half, 34, {6, 3, 3, 17}), d.shoulder, 4, false, "R1");
        split_cross(cross_x, cross_y, 31 * m, 27 * m, d.button, false);
        for (const Face& f : kSymbols) key(f.pad, circle(w - cross_x + f.dx * 43 * m, cross_y + f.dy * 43 * m, 20 * m), d.face, 4, true, "", f.icon, f.color);
        stick(Pad::L3, stick_x, stick_y, 27 * m, 35 * m, d.cap), stick(Pad::R3, w - stick_x, stick_y, 27 * m, 35 * m, d.cap);
        key(Pad::L3, box(kMargin, stick_y - 13, third, 26, 8), d.button, 3, false, "L3"), key(Pad::R3, box(w - kMargin - third, stick_y - 13, third, 26, 8), d.button, 3, false, "R3");
        key(Pad::Select, box(13, 311, 30, 16, 3), d.button, 3, false), key(Pad::Start, box(w - 43, 311, 30, 16, 3), d.button, 3, false);
        key(TouchPad::Kind::Menu, circle(inner - 15, 70, 15), d.button, kHome), key(TouchPad::Kind::Hurry, circle(w - inner + 15, 70, 15), d.button, kHurry);
    }

    // Light gray or graphite, with the four colors of the Super Famicom.
    void snes(bool dark) {
        const Color body = dark ? rgb(0x3a3a41) : rgb(0xd3d2d6), dish = dark ? rgb(0x47474f) : rgb(0x9b9aa3), well = dark ? rgb(0x2c2c32) : rgb(0xc4c3c9);
        const Color pad = dark ? rgb(0x5e5e68) : rgb(0x45464d), shoulder = dark ? rgb(0x66666f) : rgb(0x7f7e88), small = dark ? rgb(0x66666f) : rgb(0x5b5b64), print = dark ? rgb(0xb0b0ba) : rgb(0x5f5e68);
        constexpr float kMargin = 8, kHigh = 190;
        const float side = std::max(150.f, (w - 438) / 2), edge = side - 9, inner = edge - kMargin, left = edge / 2, right = w - left;
        const float m = std::min(1.f, (left - 10) / 77), apart = 41 * m;
        body_ = true;
        case_of(body, 0.14f, -0.16f);
        for (const float x : {left, right}) plate_.plastic(circle(x, kHigh, 77 * m), dish, {0.1f, -0.12f, 6, 0.4f, 0.3f});
        plate_.recess(circle(left, kHigh, 66 * m), dish, 0.08f, 0.2f);
        for (const float s : {-0.5f, 0.5f}) plate_.recess(pill(right + s * apart, kHigh + s * apart, 110 * m, 52 * m, -45), well, 0.06f, 0.35f);
        lens({side - 7, 10, w - 2 * side + 14, 340}, {10, 10, 10, 10}, rgb(0x141418));
        room({side, 17, w - 2 * side, 326});
        print_at(left, 332, "SELECT", print), print_at(right, 332, "START", print);
        lamp(w - 18, 70, rgb(0xff5a4a));
        ready();
        key(Pad::L, box(kMargin, kMargin, inner - kMargin, 34, {22, 6, 17, 10}), shoulder, 4, false, "L"), key(Pad::R, box(w - inner, kMargin, inner - kMargin, 34, {6, 22, 10, 17}), shoulder, 4, false, "R");
        cross(left, kHigh, 116 * m, 38 * m, pad);
        for (const Face& f : kNintendo) {
            const Color c = f.pad == Pad::X ? rgb(0x3f6fd1) : f.pad == Pad::A ? rgb(0xd8433f) : f.pad == Pad::B ? rgb(0xe3b32e) : rgb(0x2f9e63);
            key(f.pad, circle(right + f.dx * apart, kHigh + f.dy * apart, 21 * m), c, 4, true, f.label);
        }
        key(Pad::Select, pill(left, 306, 46, 17, -28), small, 3, false), key(Pad::Start, pill(right, 306, 46, 17, -28), small, 3, false);
        key(TouchPad::Kind::Menu, circle(inner - 15, 70, 15), small, kHome), key(TouchPad::Kind::Hurry, circle(w - inner + 15, 70, 15), small, kHurry);
    }

    void megadrive() {
        const Color body = rgb(0x1f1f23), dish = rgb(0x29292e), well = rgb(0x1a1a1e), button = rgb(0x3b3b42), small = rgb(0x46464e), red = rgb(0xc9302c), print = rgb(0xb4b4bc);
        constexpr float kMargin = 8, kHigh = 178;
        const float side = std::max(150.f, (w - 438) / 2), edge = side - 9, inner = edge - kMargin, left = edge / 2, right = w - left, m = std::min(1.f, (left - 10) / 77);
        // Two slanted rows, A B C under X Y Z. i goes from -1 to 1.
        auto lower = [&](int i) { return std::pair{right + float(i) * 48 * m, kHigh + (21 - float(i) * 22) * m}; };
        auto upper = [&](int i) { return std::pair{right + (float(i) * 45 - 9) * m, kHigh - (31 + float(i) * 20.5f) * m}; };
        body_ = true;
        case_of(body, 0.16f, -0.24f);
        ribs(30, 13, inner - 68, 7, body), ribs(w - inner + 38, 13, inner - 72, 7, body);
        plate_.fill(circle(left, kHigh, 78 * m), red, 1);
        plate_.plastic(circle(left, kHigh, 75.5f * m), dish, {0.14f, -0.16f, 6, 0.4f, 0.25f}), plate_.recess(circle(left, kHigh, 65 * m), dish, 0.16f, 0.2f);
        plate_.recess(pill(lower(0).first, lower(0).second, 158 * m, 54 * m, -24.6f), well, 0.2f, 0.22f), plate_.recess(pill(upper(0).first, upper(0).second, 138 * m, 41 * m, -24.5f), well, 0.2f, 0.22f);
        lens({side - 7, 10, w - 2 * side + 14, 340}, {10, 10, 10, 10}, rgb(0x0e0e11));
        room({side, 17, w - 2 * side, 326});
        print_at(left, 332, "MODE", print), print_at(right, 332, "START", print);
        lamp(w - 18, 25, rgb(0xff4a3f));
        ready();
        cross(left, kHigh, 112 * m, 37 * m, button);
        // Where genesis_plus_gx and picodrive read them.
        constexpr struct { Pad low, high; const char *low_name, *high_name; } kColumns[] = {{Pad::Y, Pad::L, "A", "X"}, {Pad::B, Pad::X, "B", "Y"}, {Pad::A, Pad::R, "C", "Z"}};
        for (int i = 0; i < 3; ++i) {
            const auto [x, y] = lower(i - 1);
            const auto [high_x, high_y] = upper(i - 1);
            key(kColumns[i].low, circle(x, y, 22 * m), red, 4, true, kColumns[i].low_name), key(kColumns[i].high, circle(high_x, high_y, 16 * m), small, 4, true, kColumns[i].high_name);
        }
        key(Pad::Select, pill(left, 306, 46, 17), small, 3, false), key(Pad::Start, pill(right, 306, 46, 17), small, 3, false);
        key(TouchPad::Kind::Menu, circle(inner - 15, 25, 15), small, kHome), key(TouchPad::Kind::Hurry, circle(w - inner + 15, 25, 15), small, kHurry);
    }

    // The Switch and the Switch 2. They follow the theme: black with a color around each stick, or white.
    void joycons(bool dark) {
        const Color body = dark ? rgb(0x2a2b31) : rgb(0xdfe1e6), button = dark ? rgb(0x3a3c45) : rgb(0x24252b), shoulder = dark ? rgb(0x474952) : rgb(0x34363e);
        const Color sink = rgb(0x17181d), cap = mix(sink, kWhite, 0.24f);
        // Narrower on a narrow screen, to leave room for the game.
        const float wide = std::clamp(w * 0.16f, 108.f, 132.f), m = std::min(1.f, wide / 128), left = wide / 2, right = w - left;
        const float high = 56 + 52 * m, low = high + 110 * m, last = (low + 52 * m + 352) / 2, apart = 34 * m, r = 18 * m;
        body_ = true;
        plate_.fill(box(0, 0, w, kTall, 0), rgb(0), 1);
        plate_.plastic(box(wide - 1, 4, w - 2 * wide + 2, 352, 4), dark ? rgb(0x131418) : rgb(0x1c1d22), {0.14f, -0.2f, 4, 0.4f, 0.3f});
        plate_.plastic(box(0, 0, wide, kTall, {30, 5, 5, 30}), body, {0.12f, -0.18f, 7}), plate_.plastic(box(w - wide, 0, wide, kTall, {5, 30, 30, 5}), body, {0.12f, -0.18f, 7});
        room({wide + 8, 18, w - 2 * wide - 16, 324});
        if (dark) plate_.fill(circle(left, high, 36 * m + 3), rgb(0x2fa8dc), 1), plate_.fill(circle(right, low, 36 * m + 3), rgb(0xf2604c), 1);
        plate_.recess(circle(left, high, 36 * m), sink, 0.55f), plate_.recess(circle(right, low, 36 * m), sink, 0.55f);
        if (!hurry_)  // The player lights take its place.
            for (int i = 0; i < 4; ++i) plate_.fill(circle(left + 16 + float(i) * 8, last, 1.6f), i ? mix(body, rgb(0), 0.45f) : rgb(0x5cf06a), 1);
        ready();
        const float half = (wide - 22) / 2, second = 12 + half;
        key(Pad::L2, box(8, 8, half, 28, {20, 3, 3, 8}), shoulder, 4, false, "ZL"), key(Pad::L, box(second, 8, half, 28, {3, 6, 8, 3}), shoulder, 4, false, "L");
        key(Pad::R, box(w - second - half, 8, half, 28, {6, 3, 3, 8}), shoulder, 4, false, "R"), key(Pad::R2, box(w - 8 - half, 8, half, 28, {3, 20, 8, 3}), shoulder, 4, false, "ZR");
        key(Pad::Select, circle(wide - 22, 60, 10), button, 3, false, "-"), key(Pad::Start, circle(w - wide + 22, 60, 10), button, 3, false, "+");
        round_cross(left, low, apart, r, button);
        for (const Face& f : kNintendo) key(f.pad, circle(right + f.dx * apart, high + f.dy * apart, r), button, 4, true, f.label);
        stick(Pad::L3, left, high, 27 * m, 36 * m, cap), stick(Pad::R3, right, low, 27 * m, 36 * m, cap);
        key(Pad::L3, box(left - 42, last - 13, 42, 26, 8), button, 3, false, "L3"), key(Pad::R3, box(right, last - 13, 42, 26, 8), button, 3, false, "R3");
        key(TouchPad::Kind::Hurry, box(left + 13, last - 14, 28, 28, 7), button, kHurry), key(TouchPad::Kind::Menu, circle(right - 27, last, 15), button, kHome);
    }

    // Only the buttons. The groups grow from the edges of the screen.
    void glass(const Kit& kit, float size) {
        constexpr float kEdge = 12;
        auto left = [&](float x) { return kEdge + (x - kEdge) * size; };
        auto right = [&](float x) { return w - left(x); };
        if (kit.triggers) {
            pane(Pad::L2, box(12, 10, 78, 28, 8), kit.names[2]), pane(Pad::R2, box(w - 90, 10, 78, 28, 8), kit.names[3]);
            if (kit.shoulders) pane(Pad::L, box(98, 10, 62, 28, 8), kit.names[0]), pane(Pad::R, box(w - 160, 10, 62, 28, 8), kit.names[1]);
        } else if (kit.shoulders) pane(Pad::L, box(14, 14, 104, 30, 8), kit.names[0]), pane(Pad::R, box(w - 118, 14, 104, 30, 8), kit.names[1]);
        const bool sticks = kit.sticks > 0;
        const float faces_y = sticks ? 116 : 196;
        if (!sticks) cross(left(82), 196, 124 * size, 42 * size, light_);
        else cross(left(80), kit.stick_first ? 248.f : 116.f, 104 * size, 36 * size, light_), stick(Pad::L3, left(80), kit.stick_first ? 124.f : 238.f, 23 * size, 42 * size, kWhite);
        if (kit.sticks > 1) stick(Pad::R3, right(80), 238, 23 * size, 42 * size, kWhite);
        auto face = [&](Pad pad, float x, float y, float r, const char* label) { pane(pad, circle(right(x), faces_y + (y - faces_y) * size, r * size), label); };
        switch (kit.buttons) {
            case Buttons::Two: face(Pad::B, 118, 214, 29, "B"), face(Pad::A, 50, 176, 29, "A"); break;
            case Buttons::Six:  // Where genesis_plus_gx and picodrive read them.
                face(Pad::Y, 132, 228, 22, "A"), face(Pad::B, 84, 206, 22, "B"), face(Pad::A, 36, 184, 22, "C");
                face(Pad::L, 140, 176, 16, "X"), face(Pad::X, 95, 155, 16, "Y"), face(Pad::R, 50, 135, 16, "Z");
                break;
            case Buttons::N64:
                for (const auto& way : kWays) aim(way[0], way[1], circle(right(80) + float(way[0]) * 33 * size, 116 + float(way[1]) * 33 * size, 17 * size));
                pane(Pad::Y, circle(right(116), 222, 23 * size), "B"), pane(Pad::B, circle(right(58), 252, 25 * size), "A");
                break;
            default: {
                const float apart = (sticks ? 37.f : 42.f) * size, r = (sticks ? 21.f : 24.f) * size;
                for (const Face& f : kit.buttons == Buttons::Symbols ? kSymbols : kit.buttons == Buttons::Xbox ? kXbox : kNintendo)
                    pane(f.pad, circle(right(sticks ? 80 : 82) + f.dx * apart, faces_y + f.dy * apart, r), f.label, f.icon, mix(f.color, kWhite, 0.35f));
            }
        }
        const float under = sticks ? 330 : 303, x = sticks ? 46 : 82;
        if (*kit.select) pane(Pad::Select, box(x - 33, under - 10, 66, 21, 7), kit.select, nullptr, kWhite, Font::Small);
        if (*kit.start) pane(Pad::Start, box(w - x - 33, under - 10, 66, 21, 7), kit.start, nullptr, kWhite, Font::Small);
        const float ax = sticks ? 108 : 82, ay = sticks ? 330 : 336;
        pane(TouchPad::Kind::Menu, box(ax - 24, ay - 12, 48, 25, 8), kHome), pane(TouchPad::Kind::Hurry, box(w - ax - 24, ay - 12, 48, 25, 8), kHurry);
    }

    void leave_out_hurry() { hurry_ = false; }
    void done() {
        if (body_) pad_.plate_ = plate_.image();
    }

private:
    using Key = TouchPad::Key;
    using Kind = TouchPad::Kind;
    struct Area {
        float x, y, w, h;
    };
    Solid box(float x, float y, float bw, float bh, std::array<float, 4> radii) const {
        for (float& r : radii) r *= k_;
        return Solid::box(x * k_, y * k_, bw * k_, bh * k_, radii);
    }
    Solid box(float x, float y, float bw, float bh, float r) const { return box(x, y, bw, bh, {r, r, r, r}); }
    Solid circle(float cx, float cy, float r) const { return Solid::circle(cx * k_, cy * k_, r * k_); }
    Solid pill(float cx, float cy, float bw, float bh, float degrees = 0) const { return Solid::pill(cx * k_, cy * k_, bw * k_, bh * k_, degrees); }
    int px(float v) const { return int(std::lround(v * k_)); }

    void case_of(Color c, float top = 0.16f, float bottom = -0.22f) { plate_.fill(box(0, 0, w, kTall, 0), rgb(0), 1), plate_.plastic(box(0, 0, w, kTall, 30), c, {top, bottom, 9}); }
    void lens(const Area& a, const std::array<float, 4>& radii, Color c) {
        plate_.recess(box(a.x - 2, a.y - 2, a.w + 4, a.h + 4, radii), c, 0.7f, 0.35f);
        plate_.plastic(box(a.x, a.y, a.w, a.h, radii), c, {0.1f, -0.25f, 3, 0.3f, 0.22f});
    }
    void room(const Area& a) { pad_.screen_ = {px(a.x), px(a.y), px(a.x + a.w) - px(a.x), px(a.y + a.h) - px(a.y)}; }
    void holes(float x, float y, int n, float step, Color c) {
        const float middle = float(n - 1) / 2;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (std::hypot(float(i) - middle, float(j) - middle) <= float(n) / 2) plate_.recess(circle(x + float(i) * step, y + float(j) * step, 2.1f), c, 0.75f);
    }
    void ribs(float x, float y, float width, int n, Color c) {
        for (int i = 0; i < n; ++i) plate_.recess(box(x, y + float(i) * 4, width, 1.6f, 0.8f), c, 0.7f, 0.12f);
    }
    void lamp(float x, float y, Color c = rgb(0x5cf06a)) {
        plate_.fill(circle(x, y, 6), c, 0.22f), plate_.fill(circle(x, y, 3.2f), c, 1), plate_.fill(circle(x - 1, y - 1, 1.1f), kWhite, 0.8f);
    }
    struct Print {
        int x, y, side;  // side: -1 starts at x, 0 is centered, 1 ends at x.
        std::string text;
        Color color;
    };
    void print_at(float x, float y, const char* text, Color c) { prints_.push_back({px(x), px(y), 0, text, c}); }
    void print_left(float x, float y, const char* text, Color c) { prints_.push_back({px(x), px(y), -1, text, c}); }
    void print_right(float x, float y, const char* text, Color c) { prints_.push_back({px(x), px(y), 1, text, c}); }
    // The body is finished, and the buttons go on it.
    void ready() {
        Image all = plate_.image();
        const Rect area{0, 0, all.w, all.h};
        write_on(all, area, [&](Canvas& c, int, int) {
            for (const Print& p : prints_) c.text(p.side ? p.x - Canvas::text_width(p.text) * (p.side + 1) / 2 : centered(p.x, p.text, Font::Small), p.y - 2, p.text, p.color);
        });
        plate_ = Mould(all, area);
    }

    // Where a text starts to look centered: its first letter has an empty column before it.
    static int centered(int x, const std::string& text, Font font) { return x - (Canvas::text_width(text, font) + (font == Font::Big ? 2 : 1)) / 2; }

    struct Mark {
        const char* text = "";
        Mask icon = nullptr;
        int icon_rows = 0;
        Color color = kWhite;
        Font font = Font::Big;
    };
    static void mark_on(Image& image, const Rect& area, const Mark& m, int cx, int cy) {
        write_on(image, area, [&](Canvas& c, int dx, int dy) {
            const int x = cx + dx, y = cy + dy;
            if (m.icon) return c.mask(m.icon, m.icon_rows, x - int(std::strlen(m.icon[0])) / 2, y - m.icon_rows / 2, m.color);
            if (*m.text) c.text(centered(x, m.text, m.font), y - (m.font == Font::Big ? 5 : 2), m.text, m.color, m.font);
        });
    }
    Key& add(Kind kind, Pad pad, const Solid& s, const Rect& at) {
        const Rect b = s.bounds();
        Key k;
        k.kind = kind, k.pad = pad, k.shape = s, k.at = at;
        k.cx = float(b.x) + float(b.w) / 2, k.cy = float(b.y) + float(b.h) / 2, k.reach = float(std::max(b.w, b.h)) / 2;
        pad_.keys_.push_back(std::move(k));
        return pad_.keys_.back();
    }

    void moulded(Kind kind, Pad pad, const Solid& s, Color c, int tall, bool dome, const Mark& mark) {
        if (kind == Kind::Hurry && !hurry_) return;
        const Rect b = s.bounds(), at{b.x - 5, b.y - 5, b.w + 10, b.h + 10 + tall};
        Key& k = add(kind, pad, s, at);
        const Image under = plate_.image();
        for (const bool pressed : {true, false}) {
            Mould m(under, at);
            m.button(s, c, tall, pressed, dome);
            if (pressed) m.keep_button(s, tall);
            Image out = m.image();
            mark_on(out, at, mark, b.cx(), b.cy() + (pressed ? tall - 1 : 0));
            if (pressed) k.down = std::move(out);
            else paste(out, at);
        }
    }
    void key(Pad pad, const Solid& s, Color c, int tall, bool dome, const char* text = "", Mask icon = nullptr, Color ink = kWhite) { moulded(Kind::Button, pad, s, c, tall, dome, {text, icon, 13, ink}); }
    void key(Kind kind, const Solid& s, Color c, Mask icon, int tall = 3) { moulded(kind, Pad::Count, s, c, tall, false, {"", icon, 9, kWhite}); }

    void pane(Kind kind, Pad pad, const Solid& s, const Mark& mark, int aim_x = 0, int aim_y = 0) {
        if (kind == Kind::Hurry && !hurry_) return;
        const Rect b = s.bounds(), at = b.grown(10);
        Key& k = add(kind, pad, s, at);
        k.aim_x = aim_x, k.aim_y = aim_y;
        for (const bool pressed : {true, false}) {
            Mould m(at);
            m.glass(s, opacity_, pressed, light_);
            if (aim_x || aim_y) m.triangle(k.cx, k.cy, 12 * k_, aim_x, aim_y, kWhite, 0.9f);
            Image out = m.image();
            Mark seen = mark;
            seen.color = see_through(pressed ? kWhite : mark.color, pressed ? 1 : 0.55f + 0.45f * std::min(1.f, opacity_ / 0.6f));
            mark_on(out, at, seen, b.cx(), b.cy());
            (pressed ? k.down : k.up) = std::move(out);
        }
    }
    void pane(Pad pad, const Solid& s, const char* text, Mask icon = nullptr, Color color = kWhite, Font font = Font::Big) {
        if (*text || icon) pane(Kind::Button, pad, s, {text, icon, 13, color, font});
    }
    void pane(Kind kind, const Solid& s, Mask icon) { pane(kind, Pad::Count, s, {"", icon, 9}); }
    void aim(int dx, int dy, const Solid& s) { pane(Kind::Button, Pad::Count, s, {}, dx, dy); }

    // Solid of one arm of a cross.
    Solid arm(float cx, float cy, float size, float thick, int way) const {
        const float along = (size - thick) / 2, x = float(kWays[way][0]), y = float(kWays[way][1]), out = (thick + along) / 2;
        const float aw = x != 0 ? along : thick, ah = y != 0 ? along : thick;
        return box(cx + x * out - aw / 2, cy + y * out - ah / 2, aw, ah, 4);
    }
    void cross(float cx, float cy, float size, float thick, Color c) {
        const Solid s = Solid::cross(cx * k_, cy * k_, size * k_, thick * k_, 4 * k_);
        const Rect b = s.bounds();
        const Rect at = body_ ? Rect{b.x - 5, b.y - 5, b.w + 10, b.h + 14} : b.grown(10);
        Key& k = add(Kind::Cross, Pad::Count, s, at);
        const float out = size / 2 - thick * 0.4f, arrow = thick * 0.34f * k_;
        auto arrow_on = [&](Mould& m, int way, Color ink, float alpha) {
            m.triangle((cx + float(kWays[way][0]) * out) * k_, (cy + float(kWays[way][1]) * out) * k_, arrow, kWays[way][0], kWays[way][1], ink, alpha);
        };
        Mould up = body_ ? Mould(plate_.image(), at) : Mould(at);
        if (body_) up.button(s, c, 4, false, false), up.recess(circle(cx, cy, thick * 0.3f), c, 0.16f, 0.22f);
        else up.glass(s, opacity_, false, light_);
        for (int way = 0; way < 4; ++way) arrow_on(up, way, body_ ? mix(c, rgb(0), 0.35f) : kWhite, body_ ? 1 : 0.9f);
        for (int way = 0; way < 4; ++way) {
            Mould m(at);
            if (body_) m.fill(arm(cx, cy, size, thick, way), rgb(0), 0.28f);
            else m.glass(arm(cx, cy, size, thick, way), opacity_, true, light_), arrow_on(m, way, kWhite, 1);
            k.arms[size_t(way)] = m.image();
        }
        if (body_) paste(up.image(), at);
        else k.up = up.image();
    }
    // Four separate buttons that point to the middle.
    // Four separate buttons, each made by shape(dx, dy, x, y) at `apart` from the middle. arrow: its size, 0 for none.
    template <class Shape>
    void directions(float cx, float cy, float apart, float size, Color c, bool dome, float arrow, float arrow_out, Color ink, Shape shape) {
        const Rect at = Solid(circle(cx, cy, size / 2 + 6)).bounds();
        Key& k = add(Kind::Cross, Pad::Count, circle(cx, cy, size / 2), at);
        const Image under = plate_.image();
        for (int way = 0; way < 4; ++way) {
            const float dx = float(kWays[way][0]), dy = float(kWays[way][1]), x = cx + dx * apart, y = cy + dy * apart;
            const Solid s = shape(dx, dy, x, y);
            for (const bool pressed : {true, false}) {
                Mould m(pressed ? under : plate_.image(), at);
                m.button(s, c, 4, pressed, dome);
                if (arrow > 0) m.triangle((x + dx * arrow_out) * k_, (y + dy * arrow_out) * k_ + (pressed ? 3.f : 0.f), arrow * k_, kWays[way][0], kWays[way][1], ink, 1);
                if (pressed) m.keep_button(s, 4), k.arms[size_t(way)] = m.image();
                else paste(m.image(), at);
            }
        }
    }
    // They point to the middle.
    void split_cross(float cx, float cy, float apart, float thick, Color c, bool arrows = true) {
        const float l = thick * 1.12f, tip = thick * 0.71f;
        directions(cx, cy, apart, 2 * apart + l, c, false, arrows ? thick * 0.36f : 0, 4, mix(c, kWhite, 0.35f), [&](float dx, float dy, float x, float y) {
            const float bw = dx != 0 ? l : thick, bh = dy != 0 ? l : thick;
            return box(x - bw / 2, y - bh / 2, bw, bh, 5).add(box(x - dx * l / 2 - tip / 2, y - dy * l / 2 - tip / 2, tip, tip, 2).turned(45));
        });
    }
    void round_cross(float cx, float cy, float apart, float r, Color c) {
        directions(cx, cy, apart, 2 * (apart + r), c, true, 9, 0, kWhite, [&](float, float, float x, float y) { return circle(x, y, r); });
    }
    void stick(Pad pad, float cx, float cy, float r, float gate, Color c) {
        const Solid s = circle(cx, cy, gate);
        const float x = cx * k_, y = cy * k_, cap = r * k_;
        const int half = int(std::ceil(cap)) + 6;
        const Rect at{int(std::lround(x)) - half, int(std::lround(y)) - half, 2 * half, 2 * half};
        Mould m(at);
        if (body_) {
            m.fill(Solid::circle(x, y + 4, cap + 1), rgb(0), 0.45f);
            m.plastic(Solid::circle(x, y, cap), c, {0.2f, -0.25f, 5}), m.recess(Solid::circle(x, y, cap * 0.68f), c, 0.1f, 0.22f);
        } else {
            m.glass(Solid::circle(x, y, cap), opacity_, false, light_), m.fill(Solid::circle(x, y, cap - 1), kWhite, 0.27f * opacity_);
            pane(Kind::Stick, pad, s, {});
        }
        Key& k = body_ ? add(Kind::Stick, pad, s, at) : pad_.keys_.back();
        k.at = at, k.reach = gate * k_, k.down = m.image();
        if (!body_) base_at(k);
    }
    // The base of a stick is larger than its cap, so it's kept in the first arm.
    static void base_at(Key& k) { k.arms[0] = std::move(k.up), k.up = {}; }
    void paste(const Image& image, const Rect& at) {
        Canvas c;
        const Image& all = plate_.image();
        c.resize(all.w, all.h), c.restore(all), c.blend(image, at.x, at.y);
        plate_ = Mould(c.image(), {0, 0, all.w, all.h});
    }

    TouchPad& pad_;
    float k_;

public:
    const float w;

private:
    Color light_;
    float opacity_;
    bool body_ = false, hurry_ = true;
    Mould plate_;
    std::vector<Print> prints_;
};

const char* name_of(TouchLook::Show show) {
    static constexpr const char* kNames[] = {"auto", "always", "never"};
    return kNames[size_t(show)];
}

bool TouchPad::has_body(const System* system) {
    static constexpr const char* kBodies[] = {"snes", "megadrive", "gba", "psp", "ps1", "ps2", "switch", "switch2"};
    return system && std::any_of(std::begin(kBodies), std::end(kBodies), [&](const char* id) { return std::strcmp(system->id, id) == 0; });
}
bool TouchPad::plays(const System* system) { return kit_of(system) != nullptr; }

void TouchPad::make(const System* system, const Wear& wear, const TouchLook& look, Color light, int w, int h) {
    keys_.clear(), holds_.clear(), plate_ = {}, screen_ = {};
    const Kit* kit = kit_of(system);
    if (!kit) return;
    PadMaker maker(*this, w, h, light, float(look.opacity) / 100);
    if (!wear.hurry) maker.leave_out_hurry();
    if (!wear.body || !has_body(system) || maker.w < kNarrowest) maker.glass(*kit, float(look.size) / 100);
    else if (std::strcmp(system->id, "gba") == 0) maker.gba();
    else if (std::strcmp(system->id, "psp") == 0) maker.psp();
    else if (std::strcmp(system->id, "snes") == 0) maker.snes(wear.dark);
    else if (std::strcmp(system->id, "megadrive") == 0) maker.megadrive();
    else if (std::strcmp(system->id, "ps1") == 0) maker.ps1(wear.wide, wear.dark);
    else if (std::strcmp(system->id, "ps2") == 0) maker.ps2(wear.wide);
    else maker.joycons(wear.dark);
    maker.done();
}

void TouchPad::update(App& app, const Game& game, bool listens, bool hurry, float shape) {
    const TouchLook& look = app.settings.touch;
    seen_ = plays(game.system) && (look.show == TouchLook::Show::Always || (look.show == TouchLook::Show::Auto && app.input.touching()));
    if (!seen_ || app.canvas.w() < 1) return void((hurries_ = false, was_ = 0, holds_.clear()));
    // With a controller the body only takes room from the game, and handhelds always have one. In the
    // grid there is no room for it.
    const bool body = app.settings.console_body(game) && !app.input.has_gamepad() && !app.party_grid.on(app);
    const Wear wear{body, hurry, body && shape > 1.5f, !body || app.settings.dark};
    const Look now{app.canvas.w(), app.canvas.h(), body, look.opacity, look.size, hurry, wear.wide, wear.dark, int(app.look.accent)};
    if (now != made_) make(game.system, wear, look, app.look.accent, app.canvas.w(), app.canvas.h()), made_ = now;
    if (!hurry) hurries_ = false;
    if (listens) return read(app);
    for (Key& k : keys_) k.held = k.kind == Kind::Menu && app.time - k.tapped < kShown, k.clicked = false, k.pressed = 0, k.x = k.y = 0;
    holds_.clear(), was_ = 0;
}

void TouchPad::read(App& app) {
    const float scale = float(app.window_h) / float(app.canvas.h()), near = kNear * float(app.canvas.h()) / kTall;
    const float edge = kInset * float(app.canvas.h()) / kTall, far_x = float(app.canvas.w()) - edge, far_y = float(app.canvas.h()) - edge;
    PadState pad;
    for (Key& k : keys_) {
        k.held = false, k.pressed = 0, k.x = k.y = 0;
        Rect r = k.shape.bounds().grown(int(near));
        if (float(r.right()) > far_x) r.w = app.canvas.w() - r.x;
        if (float(r.bottom()) > far_y) r.h = app.canvas.h() - r.y;
        if (float(r.x) < edge) r.w = r.right(), r.x = 0;
        if (float(r.y) < edge) r.h = r.bottom(), r.y = 0;
        app.input.pad_areas.push_back({int(float(r.x) * scale), int(float(r.y) * scale), int(float(r.w) * scale), int(float(r.h) * scale)});
    }
    std::map<uint64_t, int> holds;
    auto lifted = [&](int on) {
        if (on < 0) return;
        Key& k = keys_[size_t(on)];
        if (k.kind == Kind::Menu) app.input.push(Act::Menu), k.tapped = app.time;
        if (k.kind == Kind::Hurry) hurries_ = !hurries_;
    };
    for (const Finger& f : app.input.fingers) {
        if (!f.on_pad) continue;
        const float x = f.x / scale, y = f.y / scale, in_x = std::clamp(x, edge, far_x), in_y = std::clamp(y, edge, far_y);
        const auto was = holds_.find(f.id);
        int on = was == holds_.end() ? -1 : was->second;
        for (size_t i = 0; i < keys_.size(); ++i) {
            Key& k = keys_[i];
            const bool touched = k.shape.at(in_x, in_y) < near;
            if (k.kind == Kind::Button) k.held = k.held || (on < 0 && touched);
            else if (was == holds_.end() && touched && on < 0) {
                // Two quick taps press the stick.
                if (k.kind == Kind::Stick) k.clicked = app.time - k.tapped < 0.3, k.tapped = app.time;
                if (k.kind == Kind::Menu || k.kind == Kind::Hurry) haptics::play(haptics::Feel::Press, app.settings.vibration);
                on = int(i);
            }
        }
        // Sliding away from one of the two buttons of CATui gives up on it.
        if (on >= 0 && (keys_[size_t(on)].kind == Kind::Menu || keys_[size_t(on)].kind == Kind::Hurry) && keys_[size_t(on)].shape.at(in_x, in_y) > edge) on = -1;
        holds[f.id] = on;
        if (on < 0) continue;
        Key& k = keys_[size_t(on)];
        if (k.kind == Kind::Menu || k.kind == Kind::Hurry) k.held = true;
        const float dx = (x - k.cx) / k.reach, dy = (y - k.cy) / k.reach, far = std::hypot(dx, dy);
        if (k.kind == Kind::Cross && far > 0.2f) {
            // Eight directions of the same width.
            constexpr float kSlope = 0.4142f;
            if (std::fabs(dy) > std::fabs(dx) * kSlope) k.pressed |= dy < 0 ? 1 : 2;
            if (std::fabs(dx) > std::fabs(dy) * kSlope) k.pressed |= dx < 0 ? 4 : 8;
        }
        if (k.kind == Kind::Stick) k.held = true, k.x = dx / std::max(1.f, far), k.y = dy / std::max(1.f, far);
    }
    for (const auto& [id, on] : holds_)
        if (!holds.count(id)) lifted(on);
    for (const Finger& f : app.input.fingers)
        if (const auto it = holds.find(f.id); f.gone && it != holds.end()) lifted(it->second), holds.erase(it);
    holds_ = std::move(holds);
    for (Key& k : keys_) {
        if (k.kind == Kind::Button && k.held && k.pad != Pad::Count) pad.set(k.pad, true);
        if (k.kind == Kind::Button && k.held && (k.aim_x || k.aim_y)) pad.sticks[2] = int16_t(pad.sticks[2] + k.aim_x * 32767), pad.sticks[3] = int16_t(pad.sticks[3] + k.aim_y * 32767);
        for (int way = 0; way < 4; ++way)
            if (k.pressed >> way & 1) pad.set(kArms[way], true);
        if (k.kind == Kind::Stick) {
            const size_t first = k.pad == Pad::R3 ? 2 : 0;
            if (k.held) pad.sticks[first] = int16_t(k.x * 32767), pad.sticks[first + 1] = int16_t(k.y * 32767);
            else k.clicked = false;
            if (k.clicked) pad.set(k.pad, true);
        }
        if (k.kind == Kind::Hurry) k.held = k.held || hurries_;
        if (k.kind == Kind::Menu) k.held = k.held || app.time - k.tapped < kShown;
    }
    if (pad.buttons & ~was_) haptics::play(haptics::Feel::Press, app.settings.vibration);
    was_ = pad.buttons;
    app.input.screen_pad = pad;
}

void TouchPad::draw(Canvas& c) const {
    for (const Key& k : keys_) {
        if (k.kind == Kind::Stick) {
            const Image& base = k.arms[0];
            if (!base.empty()) c.blend(base, int(std::lround(k.cx)) - base.w / 2, int(std::lround(k.cy)) - base.h / 2);
            const float room = k.reach - float(k.down.w) / 2 + 6;
            c.blend(k.down, k.at.x + int(std::lround(k.x * room)), k.at.y + int(std::lround(k.y * room)));
            continue;
        }
        const bool lit = k.held && k.kind != Kind::Cross;
        if (const Image& image = lit ? k.down : k.up; !image.empty()) c.blend(image, k.at.x, k.at.y);
        for (int way = 0; way < 4 && k.kind == Kind::Cross; ++way)
            if (k.pressed >> way & 1) c.blend(k.arms[size_t(way)], k.at.x, k.at.y);
    }
}

Image TouchPad::picture(const System* system, bool body, const TouchLook& look, Color light, int w, int h) {
    TouchPad pad;
    pad.make(system, {body}, look, light, w, h);
    Canvas c;
    c.resize(w, h);
    if (!pad.plate_.empty()) c.restore(pad.plate_), c.fill_round(pad.screen_, 0, 2);
    pad.draw(c);
    return c.image();
}

}  // namespace catui
