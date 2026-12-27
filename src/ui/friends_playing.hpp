// Pictures of the friends who are playing a game, on the corner of its tile on the home.
#pragma once
#include "ui/app.hpp"

namespace catui {

class FriendsPlaying {
public:
    void update(App& app, double dt);
    bool shows(int game) const { return of(game); }
    // r is the tile. small: the tiles are too small for a face, so only draw a dot for each friend.
    void draw(App& app, Canvas& c, int game, const Rect& r, bool small);

private:
    struct Group {
        std::string key;  // search_key of the name, all we know about the game of a friend.
        std::vector<int> games;  // Library indices. Can be on more than one console.
        std::vector<Friend> friends;
        bool here = true;
        float in = 0;
    };
    const Group* of(int game) const;
    std::vector<Group> groups_;
    std::vector<std::pair<std::string, std::string>> known_;  // Friend and the name of the game.
    unsigned library_ = 0;
    Canvas layer_;
};

}  // namespace catui
