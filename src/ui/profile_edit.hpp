// Header of the profile page (ProfileHead) and its editor popup, which changes the picture, name,
// account name, status text, cover and color. Changes are saved immediately.
#pragma once
#include <string>
#include <vector>

#include "library/home_layout.hpp"
#include "ui/account_page.hpp"
#include "ui/avatar_picker.hpp"
#include "ui/cover_picker.hpp"
#include "ui/entrance.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Background gradient in the page color, fading out towards the bottom.
struct PageColor {
    Image image;
    Color made = 0;
    void draw(App& app, Canvas& c, const Rect& r, const std::string& tint, int radius = 0);
};

// Blends a theme color with the page color.
Color tinted(const std::string& tint, Color base, float much);

class ProfileHead {
public:
    // Change `change` whenever the profile is edited, to update the cached image.
    void draw(App& app, Canvas& c, const Rect& r, const PageLook& page, int change);
    // apart from the rest, they are animated
    void draw_tags(App& app, Canvas& c) const;

private:
    Rect tags_;
    BannerView cover_;
    Image own_, veil_;
    int of_ = -1;
};

class ProfileEdit {
public:
    void open(App& app, PageLook& page);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const { return open_ && (page_ == Name || page_ == Phrase || (page_ == Handle && handle_.typing())); }
    int changes() const { return changes_; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Row { Photo, Name, Handle, Phrase, Cover, Colour, kRows };
    void wear_colour(App& app, int tint);
    void open_page(App& app, Row row);
    void leave_page(App& app, const char* sound);
    void draw_card(App& app, Canvas& c, const Rect& r);
    void draw_rows(App& app, Canvas& c, const Rect& r);
    PageLook* show_ = nullptr;
    bool open_ = false;
    int page_ = kRows, row_ = 0;  // kRows when no page is open.
    float out_ = 0, focus_ = 0, since_ = 9;
    int changes_ = 0;
    AvatarPicker photo_;
    CoverPicker cover_;
    BannerView card_cover_;
    Image own_;
    TextEntry entry_;
    AccountPage handle_{AccountPage::Of::Rename};
    float small_ = 0;  // 1 when the popup only has the account name form.
    bool wants_small() const { return page_ == Handle && !handle_.on_keyboard(); }
    PageColor color_;
    Entrance rows_in_;
    Canvas layer_;
};

}  // namespace catui
