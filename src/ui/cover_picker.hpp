// Grid of profile covers (ui/banner). The focused one is applied immediately. An imported image has
// its own place, before the one that imports another, and Edit removes it.
#pragma once
#include <vector>

#include "ui/app.hpp"
#include "ui/banner.hpp"

namespace catui {

struct Hint;

class CoverPicker {
public:
    enum class Went { Stay, Down, Done };
    int banner = 0;  // Index into profile_banners, or kOwnBanner.
    Image own;
    void start(int now, const Image& picture);
    Went act(App& app, Act a);
    void update(App& app, double dt);
    float changed() const { return changed_; }
    std::vector<Hint> hints() const;
    void draw_cover(App& app, Canvas& c, const Rect& r, float alpha = 1, bool still = false, int radius = -1) { shown_.draw(app, c, r, banner, alpha, &own, still, radius); }
    // since: time since it was opened, for the animation.
    void draw(App& app, Canvas& c, const Rect& r, bool focus, float since);

private:
    static constexpr int kColumns = 5;
    static int covers() { return int(profile_banners().size()); }
    void go(App& app, int to);
    void take(App& app, const std::string& file);
    int import_place() const { return covers() + !own.empty(); }
    bool removes() const { return slot_ == covers() && !own.empty(); }
    int slot_ = 0;
    float changed_ = 1;
    BannerView shown_;
    std::vector<BannerView> thumbs_;
};

}  // namespace catui
