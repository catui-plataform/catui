// Asks before a game closes the one that is open. Drawn over any screen (App::switch_game).
#pragma once
#include "library/library.hpp"
#include "ui/tiles.hpp"

namespace catui {

class SwitchGame {
public:
    // False if nothing is open, so the game can go on. The open one again only goes back to it.
    bool asks(App& app, const Game& next);
    bool is_open() const { return open_; }
    void act(App& app, Act a);
    void update(double dt);
    void draw(App& app, Canvas& c);

private:
    bool open_ = false;
    int at_ = 0;  // 0 for ok, 1 for cancel.
    float out_ = 0;
    Game now_, next_;
    Tiles tiles_;
    Canvas layer_;
};

}  // namespace catui
