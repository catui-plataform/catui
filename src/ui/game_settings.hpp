// Settings of the running game, opened from its quick menu on the dock. A side panel with tabs for
// the screen, the core or emulator, frame generation, the performance stats, the party
// and the panel itself.
// The core options come from the core (Session::options), so nothing is hardcoded here.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "gfx/canvas.hpp"
#include "input/input.hpp"
#include "ui/spots.hpp"

namespace catui {

class App;
struct Game;
struct GameOption;
struct Emulator;
class Screen;

class GameSettings {
public:
    void open(App& app);
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || in_ > 0; }
    bool blurs(const App& app) const;
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Tab { kTouch, kScreen, kRunner, kLossless, kStats, kParty, kPanel, kTabs };
    struct Row {
        // Note: text only, uses as many lines as needed.
        enum Kind { Choice, Switch, Slider, Header, Note } kind;
        std::string label, value;
        std::string info;
        bool on = false;
        float amount = 0;
        std::function<void(App&, int)> change = nullptr;  // -1 and 1 for left and right, 0 for Ok.
        bool chosen() const { return kind != Header && kind != Note; }
    };
    std::vector<Row> rows(App& app) const;
    // The touch tab is only there with a touch screen.
    static int first_tab(const App& app);
    void touch_rows(App& app, const Game& g, std::vector<Row>& out) const;
    void screen_rows(App& app, Screen* game, const Game* g, std::vector<Row>& out) const;
    void runner_rows(App& app, Screen* game, const Game* g, std::vector<Row>& out) const;
    void lossless_rows(App& app, Screen* game, const Game& g, std::vector<Row>& out) const;
    void stats_rows(App& app, std::vector<Row>& out) const;
    void party_rows(App& app, std::vector<Row>& out) const;
    void panel_rows(App& app, std::vector<Row>& out) const;
    // nullptr if the game uses a core or is a PC game.
    const Emulator* own_emulator(App& app) const;
    // Long names and values are wrapped, up to 3 lines.
    struct Layout {
        std::vector<std::string> name, value;
        int control = 0;  // Width of the control on the right.
        int h = 0;
    };
    Layout layout(const Row& r) const;
    struct Place {
        int y = 0, h = 0;
    };
    std::vector<Place> places(const std::vector<Row>& all) const;
    static constexpr int kHeaderPitch = 13, kApart = 5, kLine = 9, kPad = 7, kArrow = 10;
    Row option_row(App& app, const GameOption& o) const;
    void defaults(App& app);  // Restores the defaults of the current tab.
    void turn(App& app, int way);
    void move(App& app, int way, int count);
    bool later(App& app) const;  // True if changes only apply after restarting the game.
    int help_height(App& app) const;
    void draw_tabs(App& app, Canvas& c, const Rect& r);
    void draw_row(App& app, Canvas& c, const Row& row, const Rect& at, bool on) const;

    bool open_ = false;
    int tab_ = kScreen, row_ = 0;
    // in_: opening animation, from 0 to 1. page_t_ and since_: time since the tab and a value
    // changed.
    float in_ = 0, page_t_ = 0, since_ = 1e9f;
    int way_ = 0;
    float mark_ = 0, focus_ = 0, focus_h_ = 17, scroll_ = 0;
    float side_ = 1, w_ = 0, h_ = 0, alpha_ = 1;
    int list_h_ = 0, list_w_ = 200;
    EdgeMelt melt_;
    ListRoll roll_;
};

}  // namespace catui
