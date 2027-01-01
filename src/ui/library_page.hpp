// Settings page to choose how the library shows the games (LibraryMode), with a preview that moves by itself.
// It has drawings instead of games, so it's only about the shape of each mode.
#pragma once
#include "ui/cover_row.hpp"
#include "ui/own_page.hpp"

namespace catui {

class LibraryPage final : public OwnPage {
public:
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    std::vector<Hint> hints(App& app) const override;

private:
    void turn(App& app, int to);
    void choose(App& app);
    void draw_orbs(App& app, Canvas& c, const Rect& r);
    int at_ = 0;
    float shown_ = 1;  // Seconds since the preview changed.
    double next_ = 0;
    CoverRow rows_[int(LibraryMode::Count)] = {CoverRow(LibraryMode::Classic), CoverRow(LibraryMode::Accordion), CoverRow(LibraryMode::Horizontal)};
    std::vector<Image> pictures_;
    std::map<int, Image> scenes_;
    int step_ = 0;
    float walk_ = 0;  // Follows step_.
    EdgeMelt melt_;
};

}  // namespace catui
