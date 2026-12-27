// Tags shown on a profile, given by the server.
#pragma once
#include <string>
#include <vector>

#include "gfx/canvas.hpp"

namespace catui {

class App;

constexpr int kBadge = 19;
int badges_width(const std::vector<std::string>& ids, bool named = true);
// drops the names if they don't fit in `room`, then the last tags
void draw_badges(App& app, Canvas& c, int x, int y, int room, const std::vector<std::string>& ids);

}  // namespace catui
