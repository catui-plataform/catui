// Screen filters for games. Each one is a GLSL file in assets/filters (see its README) and is
// applied by the presenter. They are loaded on first use.
#pragma once
#include <string>
#include <vector>

namespace catui {

struct ScreenFilter {
    std::string id;
    std::string pt, en;
    std::string source;  // Defines `vec3 effect(vec2 uv)`.
    int order = 99;
};
const std::vector<ScreenFilter>& screen_filters();
const ScreenFilter* screen_filter(const std::string& id);  // Returns nullptr if it doesn't exist.

struct GameFilter {  // Filter selected for a game (empty for none) and its strength from 0 to 1.
    std::string id;
    float strength = 0.75f;
    bool operator==(const GameFilter&) const = default;
};

}  // namespace catui
