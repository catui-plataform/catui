// Settings page with its own layout and input, instead of a list of options (Option::own).
#pragma once
#include <vector>

#include "gfx/canvas.hpp"
#include "input/input.hpp"
#include "ui/widgets.hpp"

namespace catui {

class App;

class OwnPage {
public:
    enum class Went { Stay, Back };
    virtual ~OwnPage() = default;
    virtual void start(App& app) = 0;
    virtual Went act(App& app, Act a) = 0;
    virtual void update(App& app, double dt) = 0;
    virtual void draw(App& app, Canvas& c, const Rect& r) = 0;
    virtual void draw_over(App&, Canvas&) {}
    virtual std::vector<Hint> hints(App& app) const = 0;
    virtual bool done() { return false; }  // Returns true once when the page should close.
    virtual bool takes_x() const { return false; }  // The page uses X (Act::Notices).
    // The page handles every button, including the menu.
    virtual bool captures() const { return false; }
    virtual bool typing() const { return false; }
    // The page uses Edit, which otherwise opens the language list.
    virtual bool takes_edit() const { return false; }
    virtual bool takes_pages() const { return false; }
    // Files that are chosen or dropped go to this page instead of being imported.
    virtual bool takes_files() const { return false; }
    virtual int above() const { return 0; }  // Hidden pixels at each end, for EdgeMelt.
    virtual int below() const { return 0; }
};

}  // namespace catui
