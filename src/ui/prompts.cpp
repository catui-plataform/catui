#include "ui/prompts.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "core/json.hpp"
#include "input/input.hpp"
#include "library/mods.hpp"

namespace catui {

namespace {

Image drawn_part(const Image& sheet, int x0, int y0, int w, int h) {  // Crops the empty borders.
    int left = w, top = h, right = -1, bottom = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (sheet.at(x0 + x, y0 + y) >> 24) left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
    if (right < 0) return {};
    Image out(right - left + 1, bottom - top + 1);
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x) out.at(x - left, y - top) = sheet.at(x0 + x, y0 + y);
    return out;
}

Image cut(const Image& sheet, int tile, int index, int columns, int rows) {
    const int per_row = std::max(1, sheet.w / tile);
    const int x0 = index % per_row * tile, y0 = index / per_row * tile, w = columns * tile, h = rows * tile;
    if (index < 0 || x0 + w > sheet.w || y0 + h > sheet.h) return {};
    return drawn_part(sheet, x0, y0, w, h);
}

constexpr int kPixelArt = 32;  // Maximum height of images treated as pixel art.
constexpr int kFinest = 256;  // Maximum size kept for larger images.
constexpr float kFineHigh = 14;

// Scale by the whole image instead of the visible part, so the relative sizes and positions within
// the pack are kept.
Glyph fine_glyph(Image all, int frame, int size) {
    const float high = kFineHigh * float(size) / 100;
    const float scale = std::min({high * 1.3f / float(frame), high * 1.1f / float(all.h), high * 2.4f / float(all.w)});
    Glyph g;
    g.image = cover_fit(all, std::max(1, int(std::lround(float(all.w) * scale))), std::max(1, int(std::lround(float(all.h) * scale))));
    if (std::max(all.w, all.h) > kFinest) all = fit_inside(all, kFinest, kFinest);
    g.fine = std::make_shared<const Image>(std::move(all));
    return g;
}

// PlayStation symbols, drawn on a blank button for packs that don't include them.
struct Mark {
    const char* name;
    Color color;
    const char* rows[7];
};
constexpr Mark kMarks[] = {
    {"cross", rgb(0x7ca8f0), {"#.....#", ".#...#.", "..#.#..", "...#...", "..#.#..", ".#...#.", "#.....#"}},
    {"circle", rgb(0xf0566a), {"..###..", ".#...#.", "#.....#", "#.....#", "#.....#", ".#...#.", "..###.."}},
    {"square", rgb(0xe07ad0), {"#######", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#######"}},
    {"triangle", rgb(0x2ec99a), {"...#...", "...#...", "..#.#..", "..#.#..", ".#...#.", ".#...#.", "#######"}},
};

// Pressed version: moves the face down over the side, which is drawn at the bottom of the image.
Image sunk(const Image& g) {
    if (g.h < 6) return g;
    Image out = g;
    for (int y = g.h - 3; y >= 1; --y)
        for (int x = 0; x < g.w; ++x) out.at(x, y) = g.at(x, y - 1);
    return out;
}

}  // namespace

Prompts::Pack Prompts::read(const fs::path& folder) {
    Pack pack;
    for (auto& [name, file] : pieces_in(folder, Mod::Buttons)) {  // xbox_a.png becomes xbox:a.
        std::string of = name;
        if (const size_t at = of.find('_'); at != std::string::npos) of[at] = ':', pack.files[of] = file;
    }
    std::error_code e;
    if (!fs::exists(folder / "pack.json", e)) return pack;
    try {
        const Json j = Json::parse(read_text(folder / "pack.json"));
        if (!j["glyphs"].is_object()) return pack;
        const Image sheet = load_image((folder / j["image"].str_or("tilemap.png")).string());
        const int tile = int(j["tile"].as_int(16));
        if (sheet.empty() || tile < 1) return log("%s: no picture", folder.string().c_str()), pack;
        for (const auto& [name, where] : j["glyphs"].obj()) {
            const bool block = where.is_array() && where.size() == 3;
            Image g = block ? cut(sheet, tile, int(where.arr()[0].as_int()), int(where.arr()[1].as_int()), int(where.arr()[2].as_int()))
                            : cut(sheet, tile, int(where.as_int(-1)), 1, 1);
            if (!g.empty()) pack.tiles[name] = std::move(g);
        }
    } catch (const std::exception& error) {
        log("%s: %s", (folder / "pack.json").string().c_str(), error.what());
    }
    if (auto blank = pack.tiles.find("playstation:blank"); blank != pack.tiles.end())
        for (const Mark& m : kMarks) {
            const std::string name = std::string("playstation:") + m.name;
            if (pack.tiles.count(name)) continue;
            Canvas on;
            on.resize(blank->second.w, blank->second.h), on.clear(0), on.blend(blank->second, 0, 0);
            on.mask(m.rows, 7, (on.w() - 7) / 2, (on.h() - 9) / 2, m.color);
            pack.tiles[name] = on.image();
        }
    return pack;
}

void Prompts::load(const std::string& id, const fs::path& own) {
    made_.clear();
    fallback_ = read(asset_path(std::string("inputs/") + kDefaultPrompts));
    own_ = own.empty() ? Pack{} : read(own);
    chosen_ = {};
    if (id.empty() || id == kDefaultPrompts) return;
    std::error_code e;
    const fs::path mine = mod_folder(Mod::Buttons, id);
    chosen_ = read(fs::exists(mine, e) ? mine : asset_path("inputs/" + id));
}

std::optional<Glyph> Prompts::make(const Pack& pack, const std::string& name, bool down) const {
    Image art;
    if (auto file = pack.files.find(name); file != pack.files.end()) {
        const Image all = load_image(file->second.string());
        if (!all.empty()) art = drawn_part(all, 0, 0, all.w, all.h);
        if (art.empty()) log("cannot read %s", file->second.string().c_str());
        else if (all.h > kPixelArt) return fine_glyph(std::move(art), all.h, size_);
    }
    if (art.empty()) {
        auto tile = pack.tiles.find(name);
        if (tile == pack.tiles.end()) return std::nullopt;
        art = tile->second;
    }
    if (down) art = sunk(art);
    if (size_ == 100) return Glyph{std::move(art), nullptr};
    Image out(std::max(1, (art.w * size_ + 50) / 100), std::max(1, (art.h * size_ + 50) / 100));
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) out.at(x, y) = art.at(std::min(art.w - 1, x * 100 / size_), std::min(art.h - 1, y * 100 / size_));
    return Glyph{std::move(out), nullptr};
}

const Glyph* Prompts::glyph(const std::string& name, bool down) const {
    auto [it, fresh] = made_.try_emplace(down ? name + "#down" : name);
    if (fresh)
        for (const Pack* pack : {&own_, &chosen_, &fallback_})
            if ((it->second = make(*pack, name, down))) break;
    return it->second ? &*it->second : nullptr;
}

void Prompts::size(float scale) {
    const int now = std::clamp(int(std::lround(scale * 20)) * 5, 100, 400);
    if (now != size_) size_ = now, made_.clear();
}

void draw_glyph(Canvas& c, const Glyph& g, int x, int y) {
    if (g.fine) c.fine_clear(g.fine, g.image, {x, y, g.w(), g.h()});
    else c.blend(g.image, x, y);
}

const std::vector<std::string>& Prompts::names(std::string_view device) {
    static const std::map<std::string, std::vector<std::string>, std::less<>> all = [] {
        std::map<std::string, std::vector<std::string>, std::less<>> out;
        const std::map<std::string, std::vector<const char*>> pads{
            {"xbox", {"a", "b", "x", "y", "lb", "rb", "lt", "rt", "ls", "rs", "menu", "view", "xbox"}},
            {"playstation", {"cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "options", "share", "ps"}},
            {"nintendo", {"a", "b", "x", "y", "l", "r", "zl", "zr", "ls", "rs", "plus", "minus", "home"}}};
        for (const auto& [pad, buttons] : pads) {
            for (const char* b : buttons) out[pad].push_back(pad + ":" + b);
            for (const char* way : {"up", "down", "left", "right", "horizontal", "vertical"}) out[pad].push_back(pad + ":dpad_" + way);
        }
        for (const Binding& b : bindings())
            if (!b.keys.empty() && b.act != Act::Debug) out["key"].push_back(Input::key_prompt(b.keys[0]));
        return out;
    }();
    static const std::vector<std::string> none;
    const auto it = all.find(device);
    return it == all.end() ? none : it->second;
}

std::string Prompts::label(const std::string& name) {
    std::string what = name.substr(name.find(':') + 1);
    static const std::map<std::string, std::string> shorter{
        {"return", "enter"}, {"keypad_enter", "enter"}, {"backspace", "bksp"}, {"escape", "esc"}, {"pageup", "pgup"},
        {"pagedown", "pgdn"}, {"left_shift", "shift"}, {"left_ctrl", "ctrl"}, {"left_alt", "alt"}, {"dpad_up", "up"},
        {"dpad_down", "down"}, {"dpad_left", "left"}, {"dpad_right", "right"}};
    if (auto it = shorter.find(what); it != shorter.end()) what = it->second;
    for (char& c : what) c = char(std::toupper(uint8_t(c)));
    return what.empty() ? "+" : what;
}

}  // namespace catui
