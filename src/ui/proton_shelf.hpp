// Settings page with the available Proton versions: the one in use, the installed ones and the
// GE-Proton releases that can be downloaded.
#pragma once
#include <algorithm>
#include <cmath>

#include "ui/app.hpp"
#include "ui/own_page.hpp"
#include "ui/widgets.hpp"

namespace catui {

extern const char* const kPenguin[];

class ProtonShelf final : public OwnPage {
public:
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    std::vector<Hint> hints(App& app) const override;
    int above() const override { return int(std::lround(scroll_)); }
    int below() const override { return std::max(0, most_ - above()); }

private:
    struct Item {
        enum Kind { Installed, Release, Search, Waiting } kind;
        std::string name;
        // Index into app.protons for Installed, or into the store's releases for Release.
        int index = -1;
    };
    std::vector<Item> items(const App& app) const;
    int focused(const std::vector<Item>& all) const;

    std::string focus_name_;  // Keep the focus by name, since the list changes after an install.
    struct Grid {
        int columns = 4, w = 96, h = 96, rows_seen = 2;
    };
    static Grid grid(const Rect& r);
    int focus_ = 0;
    Rect area_{0, 0, 400, 200};
    bool armed_ = false;  // Waiting for a second press to delete.
    float time_ = 0, scroll_ = 0, focus_x_ = 0, focus_y_ = 0, changed_ = 1;
    ListRoll roll_;
    bool snap_ = true;
    int most_ = 0;
};

}  // namespace catui
