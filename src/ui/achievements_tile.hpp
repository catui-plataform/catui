// Tile of the home with the achievements of the last game played that has any.
#pragma once
#include <array>

#include "ui/app.hpp"

namespace catui {

class AchievementsTile {
public:
    bool update(App& app);  // True if it has to be drawn again.
    const Game* game(App& app) const;  // Null without an account, or if no game has achievements.
    // Returns false, drawing nothing, without a game.
    bool draw(App& app, Canvas& c, const Rect& r, int radius) const;

private:
    int game_ = -1;  // Index in the library.
    std::array<unsigned, 5> seen_{~0u};
};

}  // namespace catui
