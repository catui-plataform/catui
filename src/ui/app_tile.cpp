#include "ui/app_tile.hpp"

#include <algorithm>

#include "ui/widgets.hpp"

namespace catui {

bool AppTile::wear(App& app, const launcher::DeviceApp& one, const Rect& r) {
    const AppArt::Found& found = app.app_art.of(one);
    const fs::path key = app.app_art.as_game(one).path, chosen = app.art.worn(ArtPlace::Library, key);
    const std::optional<fs::path> chosen_logo = app.art.chosen_logo(key);
    fs::path back, logo;
    if (chosen == Game::kCoverChosen) back = one.picture;
    else if (!chosen.empty()) {
        back = chosen;
        // Only these leave room for a logo. Box art already has one.
        const std::string name = chosen.filename().string();
        if (name.starts_with("banner") || name.starts_with("hero") || name.starts_with("screenshot")) logo = chosen_logo.value_or(found.logo);
    } else if (const fs::path automatic = chosen_logo.value_or(found.logo); !found.banner.empty() && (!automatic.empty() || chosen_logo)) back = found.banner, logo = automatic;
    else back = found.icon.empty() ? one.picture : found.icon;

    back_ = front_ = nullptr, named_ = true, clear_ = false;
    if (back.empty()) return true;
    back_ = app.art.image(back), front_ = logo.empty() ? nullptr : app.art.image(logo);
    if (!back_ || (!logo.empty() && !front_)) return back_ = front_ = nullptr, false;
    clear_ = back_->see_through();
    const bool wide = back_->w * 4 > back_->h * 5;
    if (!wide && (clear_ || back == one.picture)) {  // An icon.
        front_ = std::move(back_), back_ = nullptr;
        front_small_ = fit_inside(*front_, r.h - 22, r.h - 22);
        return true;
    }
    back_small_ = cover_fit(*back_, r.w, r.h);
    if (front_) front_small_ = fit_inside(*front_, r.w * 7 / 10, r.h / 2);
    // The banner of the app has its name, and so does box art.
    named_ = !front_ && back != one.picture && wide;
    return true;
}

void AppTile::draw(App& app, Canvas& c, const launcher::DeviceApp& one, const Rect& r, int radius, float near) {
    const Theme& t = app.theme();
    if (w_ != r.w || h_ != r.h) {
        if (wear(app, one, r)) w_ = r.w, h_ = r.h;
        else w_ = 0;
    }
    if (back_ && !clear_) c.fine(back_, back_small_, r, radius, 1 + app.look.zoom * near, 0, 0);
    else {
        c.fill_round(r, mix(t.panel_light, t.panel, 0.35f), radius);
        if (back_) c.fine_clear(back_, back_small_, r);
    }
    if (back_ && (front_ || named_)) c.fill_round(r, see_through(brand::black, 0.4f), radius);
    if (front_) {
        const int w = front_small_.w, h = front_small_.h;
        c.fine_clear(front_, front_small_, {r.cx() - w / 2, back_ ? r.cy() - h / 2 : r.y + 5, w, h});
    }
    if (!named_) return;
    const std::string name = ellipsis(one.name, r.w - 8, Font::Thin);
    c.text(r.cx() - Canvas::text_width(name, Font::Thin) / 2, r.bottom() - 11, name, back_ ? brand::cream : near > 0 ? t.text : t.dim, Font::Thin);
}

}  // namespace catui
