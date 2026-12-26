// Media tile editor: files, scaling, repeat mode, speed, slideshow duration and label. Files can
// come from the games (GameMedia), the file picker or drag and drop. Changes are applied
// immediately. Animated files need ffmpeg, so if it's missing the editor offers to install it.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "library/animated.hpp"
#include "ui/add_home.hpp"
#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/game_media.hpp"
#include "ui/media_grid.hpp"
#include "ui/tiles.hpp"

namespace catui {

class MediaEdit {
public:
    using Done = std::function<void(const Media& media, Detail detail)>;
    // w and h are the size of the tile in cells. `done` is called after every change.
    void open(App& app, const Media& media, Detail detail, int w, int h, Done done);
    bool typing() const { return open_ && page_ == Games && games_.typing(); }
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Row { Files, Fit, Loop, Speed, Each, Details, kRows };
    bool moves() const;  // True if any file is animated.
    bool quiet(int row) const { return ((row == Loop || row == Speed) && !moves()) || (row == Each && media_.files.size() < 2); }
    bool needs_tool(App& app) const;
    void changed(App& app);
    void change(App& app, int way);
    std::string value(Row row) const;

    enum Page { Rows, List, Games };
    int count() const { return int(media_.files.size()); }
    void open_list(App& app);
    void act_list(App& app, Act a);
    void add(App& app, const std::filesystem::path& file);
    // Replaces the selected file, or adds a new one.
    void take(App& app, const std::filesystem::path& file);
    void remove(App& app, int i);
    void move(App& app, int way);
    int in_sequence(const std::filesystem::path& file) const;  // Returns -1 if it's not in the list.

    void draw_rows(App& app, Canvas& c, const Rect& r);
    void draw_list(App& app, Canvas& c, const Rect& r);

    Media media_;
    Done done_;
    Detail detail_ = Detail::Detailed;
    int cells_w_ = 1, cells_h_ = 1, row_ = 0, way_ = 1;
    bool open_ = false, waiting_file_ = false;
    float out_ = 0, focus_ = 0, since_ = 1e9f, held_ = 0;
    Entrance rows_in_, files_in_;
    MediaShown preview_;
    Tiles tiles_;
    KindCards kinds_;
    Canvas layer_;

    Page page_ = Rows;
    // pick_ also covers the two import options at the end. replacing_ is the file being replaced,
    // or -1.
    int pick_ = 0, replacing_ = -1;
    MediaGrid grid_;
    struct Glide {
        float dx = 0, dy = 0;  // Offset from its final position.
        float pop = 1e9f;
    };
    std::vector<Glide> at_;
    std::vector<MediaShown> thumbs_;
    GameMedia games_;
};

}  // namespace catui
