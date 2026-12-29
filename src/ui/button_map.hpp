// Button mapping of a core or emulator, with one column for the gamepad and one for the keyboard.
// Ok waits for a new button on that device. Pressing something on the other device cancels, and so
// does waiting too long. If the button is already in use, both are swapped. The last row restores
// the defaults.
#pragma once
#include <string>
#include <vector>

#include "session/session.hpp"

#include "ui/own_page.hpp"

namespace catui {

class ButtonMap final : public OwnPage {
public:
    explicit ButtonMap(std::string runner, bool guide = false) : runner_(std::move(runner)), guide_(guide) {}
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    std::vector<Hint> hints(App& app) const override;
    bool takes_x() const override { return waiting_; }
    bool captures() const override { return waiting_; }

    struct Row {
        Pad pad;
        const char *pt, *en;
        int group;
    };

private:
    std::string runner_;
    bool guide_;  // The emulator handles its own input, so only show the buttons.
    std::vector<Row> rows_;
    int last_row() const { return int(rows_.size()) - (guide_ ? 1 : 0); }
    int row_ = 0, column_ = 0;
    bool waiting_ = false;
    float wait_ = 0, time_ = 0, done_ = 1;
    float scroll_ = 0, focus_row_ = 0, focus_column_ = 0;
    ListRoll roll_;
    int most_ = 0;
    int rows_h_ = 200;
    int done_row_ = -1;
};

}  // namespace catui
