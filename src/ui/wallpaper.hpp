// Wallpaper (Settings::wallpaper) and its settings page. It can be an image, or an animation
// converted by ffmpeg (library/animated), and is covered with a layer of the theme color to keep
// the interface readable. The page has a grid to choose one and a second tab with the scaling,
// opacity and playback options.
#pragma once
#include <vector>

#include "ui/game_media.hpp"
#include "ui/media_grid.hpp"
#include "ui/own_page.hpp"
#include "ui/tiles.hpp"

namespace catui {

// Backdrop for screens with backdrop() set: the wallpaper, or the waves while it's loading or if
// there is none.
Backdrop backdrop_of(App& app);
// Draws a small preview. Returns false if there is no wallpaper or it isn't ready.
bool draw_wallpaper(App& app, Canvas& c, const Rect& r, int radius, const Theme& th);

class WallpaperPage final : public OwnPage {
public:
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    void draw_over(App& app, Canvas& c) override;
    std::vector<Hint> hints(App& app) const override;
    bool takes_files() const override { return true; }
    bool takes_edit() const override { return true; }
    bool takes_pages() const override { return true; }
    bool typing() const override { return tab_ == Pictures && games_open_ && games_.typing(); }

private:
    enum Row { Fit, Veil, Loop, Speed, kRows };
    enum Tab { Pictures, Adjust, kTabs };
    // First items of the grid: import from a game, import from a file, and the default waves.
    static constexpr int kGames = 0, kComputer = 1, kWaves = 2, kAdds = 3;
    void turn(App& app, int tab);
    int rows(App& app) const;  // Number of options that apply to the current wallpaper.
    fs::path file_at(App& app, int i) const;  // Empty for the default waves.
    std::string value(App& app, Row row) const;
    void change(App& app, int way);
    // Offers to install ffmpeg first if the file needs it.
    void wear(App& app, const fs::path& file);
    void wear_now(App& app, const fs::path& file);
    fs::path asking_ffmpeg_;  // File to use once ffmpeg has been installed.
    void bring(App& app, const fs::path& file);
    void draw_grid(App& app, Canvas& c, const Rect& r);
    void draw_adjust(App& app, Canvas& c, const Rect& r);
    void draw_rows(App& app, Canvas& c, const Rect& r);

    int tab_ = Pictures;
    bool waiting_file_ = false, games_open_ = false;
    int row_ = 0, way_ = 1, pick_ = kWaves;
    float since_ = 1, opened_ = 0;
    float row_y_ = 0, tab_x_ = 0;
    int colors_[7] = {};
    std::vector<MediaShown> thumbs_;
    Tiles tiles_;
    MediaGrid grid_;
    GameMedia games_;
};

}  // namespace catui
