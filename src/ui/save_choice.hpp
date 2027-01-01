// Popup that asks which of two saves to play with, when a game was played on two devices without the
// account knowing. Nothing is lost: the other one is kept (ui/cloud_saves).
#pragma once
#include "ui/app.hpp"
#include "ui/cloud_saves.hpp"

namespace catui {

class SaveChoice {
public:
    void open(App& app, const CloudSaves::Two& two);
    bool is_open() const { return open_; }
    enum class Went { Stay, Back, Here, Cloud };
    Went act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    bool open_ = false;
    int at_ = 0;  // 0: this device, 1: the account.
    float out_ = 0;
    CloudSaves::Two two_;
    Canvas layer_;
};

}  // namespace catui
