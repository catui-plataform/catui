// Header of the profile page (ProfileHead) and its editor popup, which changes the picture, name,
// account name, status text, cover, color and song. Changes are saved immediately.
#pragma once
#include <string>
#include <vector>

#include "library/home_layout.hpp"
#include "ui/account_page.hpp"
#include "ui/avatar_picker.hpp"
#include "ui/cover_picker.hpp"
#include "ui/entrance.hpp"
#include "ui/tune_edit.hpp"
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
    // Tags and song, apart from the rest because they are animated.
    void draw_over(App& app, Canvas& c, const PageLook& page) const;

private:
    Rect tags_, song_;
    Color ground_ = 0;
    BannerView cover_;
    Image own_, veil_;
    int of_ = -1;
};

class ProfileEdit {
public:
    void open(App& app, PageLook& page);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const { return open_ && (page_ == Name || page_ == Phrase || (page_ == Handle && handle_.typing()) || (page_ == Song && song_.typing())); }
    int changes() const { return changes_; }
    bool composing() const { return open_ && page_ == Song; }
    bool edits_song() const { return composing() && song_.edits(); }
    // Song to play now: the one of the page, or the one being composed once it's started.
    const Tune* tune() const { return !composing() ? &show_->song : song_.playing() ? &song_.tune : nullptr; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Row { Photo, Name, Handle, Phrase, Cover, Colour, Song, kRows };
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
    TuneEdit song_;
    float large_ = 0;  // 1 when the popup has the size of the song editor.
    PageColor color_;
    Entrance rows_in_;
    Canvas layer_;
};

}  // namespace catui
