// Dock used to switch between screens. If a game is open, it's the first item: Ok returns to it,
// and Edit opens its quick menu, based on quick_menu.gd.
#pragma once
#include "ui/game_settings.hpp"
#include "ui/menu.hpp"

namespace catui {

class Dock {
public:
    void open(App& app);
    void close() { open_ = false, quick_open_ = false, panel_.close(); }
    void open_game_settings(App& app) { panel_.open(app); }
    bool in_settings() const { return panel_.is_open(); }
    bool is_open() const { return open_; }
    // Switches to the previous (-1) or next (1) screen without opening the dock. Skips screens that
    // don't exist yet and stops at the ends.
    void step(App& app, int way);
    // Stays true during the closing animation, when the dock no longer handles input.
    bool is_seen() const { return open_ || veil_ > 0 || bar_ > 0 || panel_.is_seen(); }
    int top() const { return top_; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    void choose(App& app);
    static void go(App& app, int place);
    // Space of each icon on the bar. The others move aside for the one that grows.
    struct Slot {
        float x, w;
    };
    void draw_icon(App& app, Canvas& c, int i, const Rect& bar, const Slot& slot);
    void quick_act(App& app, Act a);
    void draw_quick(App& app, Canvas& c);
    void draw_slots(App& app, Canvas& c, int slide);
    int count() const { return int(order_.size()); }
    std::vector<int> order_;  // kGame for the open game, otherwise an index into kPlaces.
    Image picture_;
    std::shared_ptr<const Image> fine_;
    Crop crop_;
    // quick_under_ is the parent menu while choosing a save slot, otherwise empty.
    std::vector<Menu::Item> quick_, quick_under_;
    int pick_ = 0, pick_under_ = 0;
    float slot_x_ = 0;
    std::vector<Image> faces_;
    int faces_w_ = 0;
    float quick_t_ = 1;
    bool quick_open_ = false;
    Rect game_at_;
    GameSettings panel_;
    Still rest_;
    bool open_ = false;
    int at_ = 0, top_ = 0;
    Image soft_;
    float shown_ = 0, veil_ = 0, bar_ = 0, punch_ = 0;
    std::vector<float> out_;
};

}  // namespace catui
