#include "ui/words.hpp"

#include <algorithm>

namespace catui {

void draw_words(App& app, Canvas& c, const Rect& r, const std::string& words, int radius, bool focused) {
    const Theme& t = app.theme();
    draw_panel(app, c, r, false, radius);
    const bool tight = r.w < 90;
    if (words.empty()) {
        const std::string ask = tr("escreva algo", "write something");
        const bool named = r.h > 40 && Canvas::text_width(ask) <= r.w - 12;
        c.mask(mask::pencil, 7, r.cx() - 4, r.cy() - (named ? 12 : 3), focused ? app.look.accent : t.dim);
        if (named) c.text_center(r.cx(), r.cy() + 3, ask, focused ? t.text : t.dim);
        return;
    }
    const int bar = r.x + (tight ? 6 : 11), x = bar + (tight ? 6 : 10), room = r.right() - (tight ? 5 : 11) - x, high = r.h - (tight ? 10 : 18);
    // Use the large font only if the whole text fits.
    std::vector<std::string> lines = wrap(words, room, Font::Big);
    size_t from = 0;
    bool big = int(lines.size()) * 15 - 5 <= high;
    for (size_t i = 0; big && i <= words.size(); ++i)
        if (i == words.size() || words[i] == ' ') big = Canvas::text_width(words.substr(from, i - from), Font::Big) <= room, from = i + 1;
    const Font font = big ? Font::Big : Font::Small;
    const int step = big ? 15 : 10, letter = big ? 10 : 5, most = std::max(1, (high + step - letter) / step);
    if (!big) lines = wrap(words, room, font);
    if (int(lines.size()) > most) lines.resize(size_t(most)), lines.back() = ellipsis(lines.back() + "...", room, font);
    const int tall = int(lines.size()) * step - (step - letter);
    int y = r.cy() - tall / 2;
    c.fill_round({bar, y - 2, 2, tall + 4}, app.look.accent, 1);
    for (const std::string& line : lines) c.text(x, y, line, t.text, font), y += step;
}

void WordsEdit::open(App& app, const std::string& now, Done done, std::string title, std::string empty, int most) {
    done_ = std::move(done), title_ = std::move(title), empty_ = std::move(empty), open_ = true, since_ = 0;
    app.input.typed.clear(), entry_.start(now, most);
    app.mixer.sfx("open");
}

void WordsEdit::act(App& app, Act a) {
    if (!open_) return;
    const TextEntry::Went went = entry_.act(app, a);
    if (went == TextEntry::Went::Stay) return;
    if (went == TextEntry::Went::Done) done_(entry_.text);
    open_ = false, app.mixer.sfx(went == TextEntry::Went::Done ? "ok" : "back");
}

void WordsEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f), since_ += float(dt);
    if (open_) entry_.update(app, dt);
}

void WordsEdit::draw(App& app, Canvas& c) {
    if (!is_seen()) return;
    const int w = std::min(kTypingW, c.w() - 20), h = std::min(kTypingH + popup_foot(app), c.h() - 24);
    draw_popup(app, c, layer_, {(c.w() - w) / 2, (c.h() - h) / 2, w, h}, out_, open_, entry_.hints(app, tr("voltar", "back")), [&](Canvas& on, const Rect& r) {
        entry_.draw(app, on, r.grown(-12), title_.empty() ? tr("texto", "text") : title_.c_str(), empty_.empty() ? tr("escreva algo", "write something") : empty_.c_str(), since_);
    });
}

}  // namespace catui
