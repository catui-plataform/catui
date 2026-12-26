// Settings page to assign controllers to players 1 to 4, including the keyboard. Ok picks one up
// and drops it in another position, Back cancels. X makes the controllers with a held button jump,
// to tell them apart. Saved immediately (Settings::pad_order).
#pragma once
#include <map>
#include <string>
#include <vector>

#include "ui/own_page.hpp"

namespace catui {

class PlayerOrder final : public OwnPage {
public:
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    std::vector<Hint> hints(App& app) const override;
    bool takes_x() const override { return true; }

private:
    void carry(App& app, int to);
    void keep(App& app, const std::vector<std::string>& ids);
    int focus_ = 0;
    int held_ = -1;  // Position of the controller being moved, or -1.
    std::vector<std::string> before_;
    struct Spot {
        float x = 0, y = 0;  // In grid units.
    };
    static Spot spot(int place) { return {float(place % 2), float(place / 2)}; }
    // By id and index, since identical controllers share the same id.
    std::map<std::string, Spot> at_;
    std::map<std::string, float> hop_;
    Spot light_;
    float time_ = 0, lift_ = 0, moved_ = 1;
};

}  // namespace catui
