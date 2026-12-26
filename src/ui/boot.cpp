// Boot animation. When it ends, the first screen is already loaded behind it (App::uncover). The
// sprites come from the Orbitrei project "CATui guide", exported at 25 fps.
#include "ui/widgets.hpp"

namespace catui {
namespace {

class Boot final : public Screen {
public:
    const char* name() const override { return "boot"; }
    bool outside() const override { return true; }
    bool pointer() const override { return false; }
    explicit Boot(App& app) {
        sheet_.load(app.settings.dark ? "sprites/boot_dark" : "sprites/boot_light");
        app.mixer.sfx("boot");
    }
    int lines() const override { return 108; }  // One canvas pixel for each pixel of the sprites.
    // Only Ok skips it, so it isn't skipped by accident. It can't be skipped on the first start.
    void act(App& app, Act a) override {
        if (a == Act::Ok && !app.profiles.empty()) leave(app);
    }
    void update(App& app, double dt) override {
        time_ += dt;
        if (time_ * 25 >= sheet_.count()) leave(app);
    }
    void draw(App& app, Canvas& c) override { draw_frame(c, sheet_, time_), app.spots.add(c, c.bounds(), nullptr); }

private:
    static void draw_frame(Canvas& c, const Sheet& sheet, double time) {
        int f = std::min(int(time * 25), sheet.count() - 1), x = (c.w() - sheet.w) / 2, y = (c.h() - sheet.h) / 2;
        c.clear(brand::black);
        if (f < 0) return;
        c.frame(sheet, f, x, y);
        if (x > 0) c.fill({0, 0, x, c.h()}, c.image().at(x, c.h() / 2)), c.fill({x + sheet.w, 0, c.w(), c.h()}, c.image().at(x + sheet.w - 1, c.h() / 2));
        if (y > 0) c.fill({0, 0, c.w(), y}, c.image().at(c.w() / 2, y)), c.fill({0, y + sheet.h, c.w(), c.h()}, c.image().at(c.w() / 2, y + sheet.h - 1));
    }
    void leave(App& app) {
        if (gone_) return;
        gone_ = true;
        app.mixer.stop_sfx();
        app.uncover(lines(), [sheet = sheet_, time = time_](Canvas& c) { draw_frame(c, sheet, time); });
        app.show(app.profiles.empty() ? make_welcome(app, true) : make_profiles(app, true));
    }
    Sheet sheet_;
    double time_ = 0;
    bool gone_ = false;
};

}  // namespace

std::unique_ptr<Screen> make_boot(App& app) { return std::make_unique<Boot>(app); }

}  // namespace catui
