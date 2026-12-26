#include "ui/pad_preview.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "core/json.hpp"
#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

// SDL_GamepadButton and SDL_GamepadAxis.
enum : int { South, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, Up, Down, Left, Right };
enum : int { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger };

// Animated parts in drawing order, with the button or axes that control them.
struct Live {
    const char* name;
    int button, x = -1, y = -1, trigger = -1;
};
const Live kParts[] = {
    {"left_trigger", -1, -1, -1, LeftTrigger}, {"right_trigger", -1, -1, -1, RightTrigger}, {"left_shoulder", LeftShoulder}, {"right_shoulder", RightShoulder},
    {"left_stick", LeftStick, LeftX, LeftY}, {"right_stick", RightStick, RightX, RightY}, {"up", Up}, {"down", Down}, {"left", Left}, {"right", Right},
    {"back", Back}, {"start", Start}, {"guide", Guide}, {"a", South}, {"b", East}, {"x", West}, {"y", North},
};

struct Art {
    Image body;
    std::map<std::string, std::pair<Image, Image>> parts;
    std::map<std::string, std::pair<int, int>> at;
    Color lit_with = 0;
};

const Art& art(const std::string& family, const std::string& size, Color accent) {
    static std::map<std::string, Art> kept;
    const std::string name = "pads/" + family + "/" + size;
    auto [it, fresh] = kept.try_emplace(name);
    Art& a = it->second;
    if (fresh) {
        const Image sheet = load_image(asset_path(name + ".png").string());
        Json places;
        try {
            places = Json::parse(read_text(asset_path(name + ".json")));
        } catch (const std::exception& e) {
            log("%s.json: %s", name.c_str(), e.what());
        }
        auto number = [](const Json& list, size_t i) { return list.is_array() && i < list.arr().size() ? int(list.arr()[i].as_int()) : 0; };
        auto cut = [&](const Json& from) {
            const int x = number(from, 0), y = number(from, 1), w = number(from, 2), h = number(from, 3);
            Image out(std::max(0, w), std::max(0, h));
            for (int j = 0; j < out.h; ++j)
                for (int i = 0; i < out.w; ++i)
                    if (x + i < sheet.w && y + j < sheet.h) out.at(i, j) = sheet.at(x + i, y + j);
            return out;
        };
        if (!sheet.empty() && places.is_object())
            for (auto& [part, place] : places.obj()) {
                if (part == "body") a.body = cut(place["from"]);
                else a.parts[part].first = cut(place["from"]), a.at[part] = {number(place["at"], 0), number(place["at"], 1)};
            }
    }
    if (a.lit_with != accent) {  // The accent color changed.
        a.lit_with = accent;
        for (auto& [part, images] : a.parts) {
            images.second = images.first;
            for (Color& px : images.second.px)
                if (px >> 24) px = (px & 0xff000000u) | (mix(px, accent, 0.7f) & 0xffffff);
        }
    }
    return a;
}

const std::string family_of(PadKind kind) { return kind == PadKind::PlayStation ? "playstation" : "xbox"; }

void draw_pad(App& app, Canvas& c, const Art& a, int x, int y, float alpha, bool live) {
    c.blend(a.body, x, y, alpha);
    const Input& in = app.input;
    for (const Live& p : kParts) {
        const auto images = a.parts.find(p.name);
        if (images == a.parts.end()) continue;
        const auto [px, py] = a.at.at(p.name);
        float lit = 0;
        int dx = 0, dy = 0;
        if (live) {
            if (p.trigger >= 0) lit = std::clamp(float(in.axis(p.trigger)) / 32767.f, 0.f, 1.f), dy = int(std::lround(lit * 2));
            else lit = in.button(p.button) ? 1.f : 0.f, dy = p.x < 0 && lit > 0 ? 1 : 0;
            if (p.x >= 0) {
                const float reach = float(std::max(2, a.body.w / 64));
                dx = int(std::lround(float(in.axis(p.x)) / 32767.f * reach)), dy = int(std::lround(float(in.axis(p.y)) / 32767.f * reach));
            }
        }
        c.blend(images->second.first, x + px + dx, y + py + dy, alpha);
        if (lit > 0) c.blend(images->second.second, x + px + dx, y + py + dy, alpha * lit);
    }
}

// Positions and sizes are in quarters of a key.
struct Key {
    int code, from, w;
    const char* label;
};
struct KeyRow {
    int row;
    std::vector<Key> keys;
};
const std::vector<KeyRow>& keyboard() {
    static const std::vector<KeyRow> rows = [] {
        std::vector<KeyRow> out;
        auto run = [](int row, int from, std::initializer_list<std::pair<int, const char*>> keys, int w = 4) {
            KeyRow r{row, {}};
            for (auto [code, label] : keys) r.keys.push_back({code, from, w, label}), from += w;
            return r;
        };
        KeyRow f = run(0, 0, {{41, "esc"}});
        for (int k = 0; k < 12; ++k) f.keys.push_back({58 + k, 8 + k * 4 + k / 4 * 2, 4, ""});
        out.push_back(f);
        KeyRow n = run(1, 0, {{53, "`"}, {30, "1"}, {31, "2"}, {32, "3"}, {33, "4"}, {34, "5"}, {35, "6"}, {36, "7"}, {37, "8"}, {38, "9"}, {39, "0"}, {45, "-"}, {46, "="}});
        n.keys.push_back({42, 52, 8, "<"});
        out.push_back(n);
        KeyRow q{2, {{43, 0, 6, "tab"}}};
        for (const Key& k : run(2, 6, {{20, "q"}, {26, "w"}, {8, "e"}, {21, "r"}, {23, "t"}, {28, "y"}, {24, "u"}, {12, "i"}, {18, "o"}, {19, "p"}, {47, "["}, {48, "]"}}).keys) q.keys.push_back(k);
        q.keys.push_back({49, 54, 6, "\\"});
        out.push_back(q);
        KeyRow a{3, {{57, 0, 7, "caps"}}};
        for (const Key& k : run(3, 7, {{4, "a"}, {22, "s"}, {7, "d"}, {9, "f"}, {10, "g"}, {11, "h"}, {13, "j"}, {14, "k"}, {15, "l"}, {51, ";"}, {52, "'"}}).keys) a.keys.push_back(k);
        a.keys.push_back({40, 51, 9, "enter"});
        out.push_back(a);
        KeyRow z{4, {{225, 0, 9, "shift"}}};
        for (const Key& k : run(4, 9, {{29, "z"}, {27, "x"}, {6, "c"}, {25, "v"}, {5, "b"}, {17, "n"}, {16, "m"}, {54, ","}, {55, "."}, {56, "/"}}).keys) z.keys.push_back(k);
        z.keys.push_back({229, 49, 11, "shift"});
        z.keys.push_back({82, 66, 4, "^"});
        out.push_back(z);
        out.push_back({5, {{224, 0, 5, "ctrl"}, {227, 5, 5, ""}, {226, 10, 5, "alt"}, {44, 15, 25, ""}, {230, 40, 5, "alt"}, {231, 45, 5, ""}, {101, 50, 5, ""},
                           {228, 55, 5, "ctrl"}, {80, 62, 4, "<"}, {81, 66, 4, "v"}, {79, 70, 4, ">"}}});
        return out;
    }();
    return rows;
}
constexpr int kBoardQuarters = 74, kBoardRows = 6;


float smooth(float k) { return k * k * (3 - 2 * k); }

}  // namespace

// Key positions are rounded one by one, so the keyboard can scale smoothly.
void draw_keyboard(App& app, Canvas& c, int cx, int cy, float q, bool live, const std::vector<int>& marked) {
    const Theme& t = app.theme();
    const bool big = q >= 2.5f;
    const float x0 = float(cx) - float(kBoardQuarters) * q / 2, y0 = float(cy) - float(kBoardRows) * q * 2;
    auto at = [](float v) { return int(std::lround(v)); };
    const Rect board{at(x0 - q * 2), at(y0 - q * 2), at(float(kBoardQuarters) * q + q * 4) - 1, at(float(kBoardRows) * q * 4 + q * 4) - 1};
    c.fill_round(board, mix(t.panel, t.back, 0.45f), big ? 4 : 2);
    const Color face = mix(t.panel_light, t.text, 0.12f);
    for (const KeyRow& row : keyboard())
        for (const Key& k : row.keys) {
            const int left = at(x0 + float(k.from) * q), top = at(y0 + float(row.row) * q * 4);
            const Rect key{left, top, at(x0 + float(k.from + k.w) * q) - left - 1, at(y0 + float(row.row + 1) * q * 4) - top - 1};
            const bool held = (live && k.code < int(app.input.keys.size()) && app.input.keys[size_t(k.code)]) ||
                              std::find(marked.begin(), marked.end(), k.code) != marked.end();
            const Rect place = held && big ? Rect{key.x, key.y + 1, key.w, key.h - 1} : key;
            c.fill_round(place, held ? app.look.accent : face, big ? 2 : 1);
            if (big && !held) c.fill({place.x + 2, place.bottom() - 1, place.w - 4, 1}, mix(face, t.back, 0.35f));
            if (big && *k.label && Canvas::text_width(k.label) <= place.w - 3)
                c.text_center(place.cx(), place.y + (place.h - 6) / 2, k.label, held ? brand::ink : t.dim);
        }
}

void draw_pad_marked(App& app, Canvas& c, PadKind kind, int width, int x, int y, const std::vector<int>& codes, float lit) {
    const std::string family = family_of(kind);
    const std::string size = std::to_string(width);
    const Art& a = art(family, size, app.look.accent);
    c.blend(a.body, x, y);
    for (const Live& p : kParts) {
        const auto images = a.parts.find(p.name);
        if (images == a.parts.end()) continue;
        const auto [px, py] = a.at.at(p.name);
        const int code = p.trigger >= 0 ? (p.trigger == LeftTrigger ? kLeftTrigger : kRightTrigger) : p.button;
        c.blend(images->second.first, x + px, y + py);
        if (std::find(codes.begin(), codes.end(), code) != codes.end()) c.blend(images->second.second, x + px, y + py, lit);
    }
}

const Image& pad_still(App& app, PadKind kind, int width) {
    static std::map<std::string, Image> kept;
    const std::string family = family_of(kind);
    auto [it, fresh] = kept.try_emplace(family + std::to_string(width));
    if (fresh) {
        const std::string size = std::to_string(width);
        const Art& a = art(family, size, app.look.accent);
        Image out = a.body;
        for (const Live& p : kParts) {
            const auto images = a.parts.find(p.name);
            if (images == a.parts.end()) continue;
            const auto [px, py] = a.at.at(p.name);
            const Image& part = images->second.first;
            for (int y = 0; y < part.h; ++y)
                for (int x = 0; x < part.w; ++x)
                    if (part.at(x, y) >> 24 && px + x >= 0 && py + y >= 0 && px + x < out.w && py + y < out.h) out.at(px + x, py + y) = part.at(x, y);
        }
        it->second = std::move(out);
    }
    return it->second;
}

void PadPreview::start(App& app) {
    testing_ = true, tapped_ = -1;
    app.mixer.sfx("open");
}

void PadPreview::stop(App& app) {
    if (!testing_) return;
    testing_ = false, tapped_ = -1;
    app.mixer.sfx("back");
}

void PadPreview::act(App& app, Act a) {
    if (!testing_ || a != Act::Back) return;
    if (tapped_ >= 0) return stop(app);
    tapped_ = 0;
    app.mixer.sfx("nav");
}

void PadPreview::update(App&, double dt) {
    open_ = std::clamp(open_ + float(dt) / (testing_ ? 0.32f : -0.26f), 0.f, 1.f);
    if (tapped_ >= 0 && (tapped_ += float(dt)) > 0.65f) tapped_ = -1;
}

int PadPreview::height() const { return kClosed + int(std::lround(float(kOpen - kClosed) * smooth(open_))); }

void PadPreview::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Input& in = app.input;
    const bool keys = !in.using_gamepad();
    const std::string family = family_of(in.pad_kind());
    const float k = smooth(open_);
    const int hint_h = 13;
    const Rect stage{r.x + 6, r.y + 6, r.w - 12, r.h - 6 - 2 - hint_h - 6};
    const Rect was = c.clip();
    c.set_clip(intersect(stage, was));
    if (keys) {
        const float large = float(std::clamp((stage.w - 8) / (kBoardQuarters + 4), 2, 4));
        draw_keyboard(app, c, stage.cx(), stage.cy(), 2 + (large - 2) * k, testing_ && k >= 1);
    } else if (k <= 0 || k >= 1) {  // Closed or fully open, so no scaling is needed.
        const std::string size = k >= 1 ? "216" : "96";
        const Art& a = art(family, size, app.look.accent);
        if (!a.body.empty()) draw_pad(app, c, a, stage.cx() - a.body.w / 2, stage.cy() - a.body.h / 2, 1, testing_);
    } else {
        const Image& big = pad_still(app, in.pad_kind(), 216);
        const float w = 96 + (216 - 96) * k;
        const int pw = int(std::lround(w)), ph = int(std::lround(w * float(big.h) / float(std::max(1, big.w))));
        if (!big.empty()) c.blend(big, {stage.cx() - pw / 2, stage.cy() - ph / 2, pw, ph});
    }
    c.set_clip(was);
    std::vector<Hint> hints;
    std::string alone;
    if (!testing_) hints.push_back({Act::Notices, keys ? tr("testar teclado", "test keyboard") : tr("testar controle", "test controller")});
    else if (!keys && in.controllers().size() <= 1) alone = tr("nenhum controle ligado", "no controller connected");
    else hints.push_back({Act::Back, tapped_ >= 0 ? tr("aperte de novo para sair", "press again to leave") : tr("aperte duas vezes para sair do teste", "press twice to leave the test")});
    const int y = r.bottom() - 6 - hint_h;
    if (!alone.empty()) c.text_center(r.cx(), y + 4, alone, t.dim);
    else draw_hint_row(app, c, hints, r.cx() - (hints_width(app, hints) - 16) / 2 - 8, y - 6, hint_h + 12);
}

}  // namespace catui
