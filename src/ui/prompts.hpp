// Images of keys and gamepad buttons, using the names returned by `Input::prompt` ("key:return",
// "xbox:a", "playstation:cross"...). A pack is a folder with a sprite sheet and a pack.json:
//   {"name": "...", "by": "...", "license": "...", "image": "tilemap.png", "tile": 16,
//    "glyphs": {"key:escape": 17, "key:return": [134, 2, 1]}}
// Each glyph is a tile index, or the first tile of a block with its columns and rows. Packs can
// also have one file per image, like xbox_a.png (library/mods, docs/mods.md). Images up to 32
// pixels tall are treated as pixel art, larger ones are drawn at full resolution.
// Images are searched in the player's own files (mods/inputs), the selected pack (inputs/<id> in
// the data folder or in assets) and the default pack. If there is none, `draw_key` draws a button
// with its name.
#pragma once
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/platform.hpp"
#include "gfx/canvas.hpp"

namespace catui {

inline constexpr const char* kDefaultPrompts = "kenney-input-prompts-pixel";

// `fine` is the full resolution version, unless it's pixel art.
struct Glyph {
    Image image;
    std::shared_ptr<const Image> fine;
    int w() const { return image.w; }
    int h() const { return image.h; }
};
void draw_glyph(Canvas& c, const Glyph& g, int x, int y);

class Prompts {
public:
    // own is the folder with individual replacements.
    void load(const std::string& id, const fs::path& own = {});
    // Returns nullptr if no pack has it. down returns the pressed version, only for pixel art.
    // Files are loaded on first use.
    const Glyph* glyph(const std::string& name, bool down = false) const;
    // Names used by the interface for a device, like "xbox" or "key".
    static const std::vector<std::string>& names(std::string_view device);
    // Scale for all images, in steps of 0.05. Changing it clears the cache.
    void size(float scale);
    // Text to use when there is no image, like "ENTER".
    static std::string label(const std::string& name);

private:
    struct Pack {
        std::map<std::string, Image> tiles;
        std::map<std::string, fs::path> files;
    };
    static Pack read(const fs::path& folder);
    std::optional<Glyph> make(const Pack& pack, const std::string& name, bool down) const;
    Pack own_, chosen_, fallback_;  // In order of priority.
    int size_ = 100;  // In percent.
    // Cache for the current size. Also remembers the missing ones.
    mutable std::map<std::string, std::optional<Glyph>> made_;
};

}  // namespace catui
