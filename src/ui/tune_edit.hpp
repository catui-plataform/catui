// Page of the profile editor where the player composes the song of their profile page (core/tune).
// The three tracks are always visible, one above the other, and every step is a little creature that
// sings a higher note the higher it is.
#pragma once
#include <array>
#include <utility>
#include <vector>

#include "core/tune.hpp"
#include "ui/friend_picker.hpp"
#include "ui/own_page.hpp"
#include "ui/widgets.hpp"

namespace catui {

// Notes floating up from a point, shown on the profile pages that have a song.
void draw_tune_notes(App& app, Canvas& c, int x, int y);
// A song in small, one part at a time. now: step that is playing, or -1.
void draw_tune_small(Canvas& c, const Rect& r, const Tune& tune, int now, Color ink);

class TuneEdit final : public OwnPage {
public:
    static constexpr int kW = 366, kH = 206;  // Size of the popup without its hints.
    Tune tune;  // Set it before start().
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    std::vector<Hint> hints(App& app) const override;
    bool playing() const { return playing_; }
    bool typing() const { return sharing_ && friends_.typing(); }
    // The buttons of the editor work, instead of those of the list of friends.
    bool edits() const { return !sharing_; }
    bool take_change() { return std::exchange(changed_, false); }  // True once after each change.

private:
    enum Tool { Play, Speed, Share, Paste, Clear, kTools };
    struct Grid {
        Rect r;  // Without the names of the tracks.
        int w = 1, h = 1, gap = 0;  // Size of a step, and space between the tracks.
        int first = 0, count = Tune::kPart;  // Visible steps.
        Rect cell(int track, int step) const { return {r.x + (step - first) * w, r.y + track * (h + gap), w, h}; }
    };
    uint8_t& note() { return tune.notes[size_t(track_)][size_t(step_)]; }
    uint8_t note() const { return tune.notes[size_t(track_)][size_t(step_)]; }
    bool can_undo() const { return !(before_ == tune) && !before_.empty(); }
    static Act button_of(int tool);
    std::string text_of(int tool) const;
    void use(App& app, Tool tool);
    void toggle_play(App& app);
    void act_share(App& app, Act a);  // Sends the song to a friend or the party, or copies its code.
    void set(App& app, int to);  // Changes the focused note, and plays it.
    void pull(App& app, float y, const Grid& g);
    void draw_tools(App& app, Canvas& c, const Rect& r);
    void draw_track(App& app, Canvas& c, const Grid& g, int track, int now);

    int track_ = 0, step_ = 0;
    std::array<uint8_t, Tune::kTracks> last_{};  // Last note used in each track, for the next one.
    bool playing_ = false, changed_ = false;
    float at_ = 0, cat_ = 0;
    bool pulling_ = false, removes_ = false;  // removes_: letting go without moving removes the note.
    bool sharing_ = false;
    FriendPicker friends_;
    Tune before_;  // Song that was cleared or replaced by a code, until another note is placed.
};

}  // namespace catui
