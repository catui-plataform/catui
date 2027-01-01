#include "ui/save_choice.hpp"

#include <algorithm>

#include "ui/widgets.hpp"

namespace catui {

void SaveChoice::open(App& app, const CloudSaves::Two& two) {
    open_ = true, two_ = two, at_ = two.there > two.here;
    app.mixer.sfx("open");
}

SaveChoice::Went SaveChoice::act(App& app, Act a) {
    if (!open_) return Went::Stay;
    if (a == Act::Left || a == Act::Right || a == Act::Up || a == Act::Down) {
        const int to = a == Act::Right || a == Act::Down;
        if (to != at_) at_ = to, app.mixer.sfx("nav");
    }
    if (a == Act::Back || a == Act::Menu) return open_ = false, app.mixer.sfx("back"), Went::Back;
    if (a == Act::Ok) return open_ = false, app.mixer.sfx("ok"), at_ ? Went::Cloud : Went::Here;
    return Went::Stay;
}

void SaveChoice::update(App&, double dt) { out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f); }

void SaveChoice::draw(App& app, Canvas& c) {
    if (out_ <= 0) return;
    const Theme& t = app.theme();
    const int w = std::min(340, c.w() - 20), card_h = 64, h = std::min(38 + card_h + 10 + popup_foot(app), c.h() - 20);
    draw_popup(app, c, layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, out_, open_, {{Act::Ok, tr("jogar com este", "play with this")}, {Act::Back, tr("voltar", "back")}}, [&](Canvas& on, const Rect& body) {
        on.text_center(body.cx(), body.y + 12, ellipsis(tr("há dois saves diferentes deste jogo", "there are two different saves of this game"), body.w - 20), t.text);
        on.text_center(body.cx(), body.y + 24, ellipsis(tr("com qual você quer continuar?", "which one do you want to go on with?"), body.w - 20), t.dim);
        constexpr int kGap = 8;
        const int each = (body.w - 20 - kGap) / 2;
        for (int i = 0; i < 2; ++i) {
            const Rect at{body.x + 10 + i * (each + kGap), body.y + 38, each, card_h};
            app.spots.pick(on, at, at_, i);
            on.fill_round(at, mix(t.panel, t.back, 0.25f), app.look.tile());
            if (i) draw_cloud(on, at.cx() - kCloudW / 2, at.y + 10, CloudSave::Saved);
            else draw_mask(on, mask::save, at.cx(), at.y + 14, 1, t.text);
            const std::string place = !i ? tr("neste aparelho", "on this device") : tr("na nuvem", "in the cloud") + (two_.device.empty() ? "" : ", " + two_.device);
            on.text_center(at.cx(), at.y + 26, ellipsis(place, at.w - 8), t.text);
            on.text_center(at.cx(), at.y + 38, when_text(i ? two_.there : two_.here), t.dim);
            const bool newer = i ? two_.there > two_.here : two_.here > two_.there;
            if (newer) {
                const char* word = tr("mais novo", "newer");
                draw_tag(on, at.cx() - tag_width(word) / 2, at.y + 49, word, app.look.accent);
            }
            if (i == at_) draw_focus(app, on, at, app.look.tile(), 1);
        }
    });
}

}  // namespace catui
