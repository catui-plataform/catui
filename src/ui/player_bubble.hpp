// Bubble in the top left corner with the player's avatar, experience ring, status and party
// members. Always visible on the home. On other screens it appears along with the dock or when
// something happens. It expands to show events such as experience gained or friends joining.
// Notifications are separate (Notices).
#pragma once
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "core/party.hpp"
#include "gfx/canvas.hpp"
#include "library/achievements.hpp"

namespace catui {

class App;

const char* status_name(Status s);
Color status_color(App& app, Status s);

struct News {
    std::optional<Friend> from = {};
    std::string text;
    const char* sound = "";
    int xp = 0;
    int level = 0;
    bool said = false;  // The text was typed by the user, so keep its case.
    bool alone = false;  // Only for the player, not for the whole party.
    // An achievement: text goes below its title, or its progress if there is none. Also a leaderboard, which has no badge. count: of the open game.
    std::optional<Achievement> what = {};
    AchievementCount count = {};
    bool hardcore = false;
    static News of_achievement(const Achievement& what, std::string text) {
        News n;
        return n.what = what, n.text = std::move(text), n;
    }
    static News of_game(const AchievementCount& count, bool hardcore) {
        News n;
        return n.count = count, n.hardcore = hardcore, n;
    }
    bool earning() const { return what || count.of; }
    bool own() const { return xp || level || earning(); }  // About the player, so it's also shown while busy.
};

class PlayerBubble {
public:
    // Queues an event. While the player is busy only their own are shown.
    void tell(App& app, News news);
    void update(App& app, double dt);
    void frame() { drawn_ = false; }  // Call at the start of a frame.
    // Screens that always show it (Screen::player) draw it below their popups. For the others, the
    // app draws it on top.
    void draw(App& app, Canvas& c);
    bool drawn() const { return drawn_; }
    // How far the content in that corner has to move to make room: `under` is downwards, `above`
    // upwards.
    int under() const;
    int above() const;
    void draw_me(App& app, Canvas& c, int x, int y, int size);
    float shown_xp() const { return shown_ < 0 ? 0 : shown_; }  // Animated value shown by the ring.

private:
    struct Seat {
        Friend who;
        float in = 0;
        bool here = true;
        bool handed = false;
    };
    bool quiet(const App& app, const News& n) const;
    float down() const;  // Position of the opening animation, from 0 to 1.
    int friends_end(const App& app, int room, std::vector<std::pair<int, const Seat*>>* sit = nullptr) const;
    void experience(App& app, double dt);
    int needs(const News& n) const;
    void draw_said(App& app, Canvas& c, int x, int y);
    void draw_talk(App& app, Canvas& c, int x, int y);
    void draw_news(App& app, Canvas& c, const News& n, int x, int y, int room, float since, int behind);
    // Closing animation where the friend moves to their seat.
    bool handing() const { return now_ && now_->from && close_ > 0; }

    std::deque<News> coming_;
    std::optional<News> now_, was_;
    float open_ = 0, close_ = 0, since_ = 0;
    float out_ = 0, wide_ = 0;
    float here_ = 0;
    bool leaves_ = false, drawn_ = false;
    std::vector<Seat> seats_;
    struct Ring {
        std::vector<int> key;
        Image image;
    } rings_[2];
    float shown_ = -1;
    int known_ = 0;
    std::string who_;  // Changing the profile resets the ring without an animation.
    float up_ = 9;
    int count_ = 0;
    double counted_ = -10;
    int messages_ = 0;
    double wrote_ = -9;
};

void draw_friend(App& app, Canvas& c, int cx, int cy, int size, const Friend& f, bool status = true);
void draw_own(App& app, Canvas& c, int cx, int cy, int size);  // The same for the player.

}  // namespace catui
