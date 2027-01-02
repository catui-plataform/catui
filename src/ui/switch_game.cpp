#include "ui/switch_game.hpp"

#include <algorithm>
#include <cstdlib>

#include "ui/widgets.hpp"

namespace catui {

constexpr int kButton = 24;

bool SwitchGame::asks(App& app, const Game& next) {
    Screen* const open = app.open_game();
    if (!open) return false;
    if (open->open_game()->path == next.path) return app.mixer.sfx("ok"), app.back_to_game(), true;
    now_ = *open->open_game(), next_ = next, at_ = 0, open_ = true;
    for (const Game* g : {&now_, &next_})
        if (const fs::path art = app.art.worn(ArtPlace::Library, g->path); !art.empty()) app.art.ahead(art);
    app.mixer.sfx("open");
    return true;
}

void SwitchGame::act(App& app, Act a) {
    if (a == Act::Left || a == Act::Right) {
        const int to = a == Act::Right;
        if (to != at_) at_ = to, app.mixer.sfx("nav");
        return;
    }
    const bool ok = a == Act::Ok || a == Act::Start;
    if (ok && at_ == 0) return open_ = false, Launching::go(app, &next_, true);
    if (ok || a == Act::Back || a == Act::Menu) open_ = false, app.mixer.sfx("back");
}

void SwitchGame::update(double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
}

void SwitchGame::draw(App& app, Canvas& c) {
    if (out_ <= 0) return;
    const Theme& t = app.theme();
    const int w = std::min(c.w() - 16, 240), s = std::clamp((w - 90) / 2, 32, 52);
    const std::vector<std::string> ask = wrap(tr("deseja fechar ", "close ") + now_.name + "?", w - 32);
    const int h = std::min(c.h() - 12, 18 + s + 14 + int(ask.size()) * 10 + 8 + kButton + 12);
    const Rect r{(c.w() - w) / 2, (c.h() - h) / 2, w, h};
    const auto& games = app.library.games();
    auto picture = [&](Canvas& on, const Game& g, const Rect& at) {
        const auto it = std::find_if(games.begin(), games.end(), [&](const Game& one) { return one.path == g.path; });
        tiles_.draw(app, on, it == games.end() ? -1 : int(it - games.begin()), g.name, at, app.look.tile(), 1, app.art.worn(ArtPlace::Library, g.path), app.art.crop(ArtPlace::Library, g.path));
    };
    draw_popup(app, c, layer_, r, out_, open_, {}, [&](Canvas& on, const Rect& body) {
        const int y = body.y + 18, gap = 28;
        const Rect was{body.cx() - gap / 2 - s, y, s, s}, to{body.cx() + gap / 2, y, s, s};
        picture(on, now_, was), on.dim(t.panel, 0.4f, was, app.look.tile()), picture(on, next_, to);
        for (int k = -4; k <= 4; ++k) on.fill({body.cx() + 1 - std::abs(k), was.cy() + k, 2, 1}, t.dim);
        for (size_t i = 0; i < ask.size(); ++i) on.text_center(body.cx(), to.bottom() + 14 + int(i) * 10, ask[i], t.text);
        const char* const names[] = {"ok", tr("cancelar", "cancel")};
        const int side = (body.w - 24 - 8) / 2;
        for (int i = 0; i < 2; ++i) {
            const Rect b{body.x + 12 + i * (body.w - 24 - side), body.bottom() - 12 - kButton, side, kButton};
            if (i == at_) draw_button(app, on, b, names[i], true), draw_focus(app, on, b.grown(2), app.look.key() + 2);
            else on.fill_round(b, t.panel_light, app.look.key()), on.text_center(b.cx(), b.y + (b.h - 5) / 2, names[i], t.text);
            app.spots.pick(on, b.grown(2), at_, i);
        }
    });
}

}  // namespace catui
