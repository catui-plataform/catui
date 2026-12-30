// Editor for the look of the interface: language, theme, panel color, glass, accent color, corners
// and the pages of the home. Used by the first-time setup and the settings. Changes are applied immediately, but the
// caller decides when to save them.
#pragma once
#include "ui/app.hpp"
#include "ui/spots.hpp"
#include "ui/widgets.hpp"

namespace catui {

class LookPicker {
public:
    enum Part { Language, Mode, Panels, Glass, GlassTune, Focus, Corner, Pages, kParts };
    // Done after the last part, Back before the first one.
    enum class Went { Stay, Changed, Done, Back };
    // first is the initial part. chance is the seed for the simulated games in the preview.
    LookPicker(Part first, uint32_t chance);
    void start();
    void update(double dt);
    Went act(App& app, Act a);
    void draw(App& app, Canvas& c, const Rect& r);
    bool last() const { return row_ == kParts - 1; }
    int part() const { return row_; }

private:
    int tune_ = 0;
    int first_, row_ = 0, was_ = 0, before_ = 0;
    int colors_[7] = {};
    float since_[kParts] = {};
    int asked_ = -1;  // Item clicked with the mouse, until its Ok is processed.
    float changed_ = 1, scroll_ = 0, scroll_to_ = 0;
    ListRoll roll_;
    EdgeMelt melt_;
};

}  // namespace catui
