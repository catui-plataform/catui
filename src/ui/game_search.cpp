#include "ui/game_search.hpp"

#include <algorithm>
#include <cmath>

namespace catui {
namespace {

constexpr float kPause = 0.5f;  // Delay before searching while typing.
constexpr float kRest = 0.25f;  // Delay before downloading the box art of a result.
constexpr Turn kFieldIn{0, 0.22f, 0.97f, 2};
constexpr Turn row_in(int i) { return {0.03f + 0.025f * float(std::clamp(i, 0, 12)), 0.24f, 0.95f, 3}; }
int seen_in(const Rect& rows, int pitch) { return std::max(1, (rows.h + 4) / pitch); }

}  // namespace

void GameSearch::open(App& app, const Game& game, bool of_app) {
    app_ = of_app;
    search_.clear(), search_.query = game.name, app.input.typed.clear();
    file_ = game.named, now_ = game.iidb, own_ = game.chosen;
    items_.clear(), in_ = {}, pick_ = 0, scroll_ = lit_ = held_ = 0, roll_.reset();
    ask(app);
    app.mixer.sfx("open");
}

void GameSearch::ask(App& app) {
    asked_ = search_.query, taken_ = asked_.empty();
    if (taken_) items_.clear(), pick_ = 0, scroll_ = lit_ = held_ = 0;
    else app.library.find(asked_);
}

GameSearch::Went GameSearch::act(App& app, Act a) {
    if (search_.focused) {
        if (search_.act(app, a)) typed_ = 0;
        return Went::Stay;
    }
    const int last = std::max(0, count() - 1), page = seen_in(rows_, pitch_);
    int to = pick_;
    switch (a) {
        case Act::Back:
        case Act::Menu: return app.mixer.sfx("back"), Went::Back;
        case Act::Up: to = pick_ - 1; break;
        case Act::Down: to = pick_ + 1; break;
        case Act::PrevPage: to = pick_ - page; break;
        case Act::NextPage: to = pick_ + page; break;
        case Act::Edit: return search_.focus(app), Went::Stay;
        case Act::Ok: return count() ? Went::Chosen : (app.mixer.sfx("back"), Went::Stay);
        default: return Went::Stay;
    }
    to = std::clamp(to, 0, last);
    if (to != pick_) pick_ = to, held_ = 0, app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
    return Went::Stay;
}

void GameSearch::update(App& app, double dt) {
    in_.update(app.look, dt), held_ += float(dt), typed_ += float(dt);
    if (search_.update(app, dt)) typed_ = 0;
    // Every search is a request, so wait until the player finishes or stops typing.
    if (search_.query != asked_ && (!search_.focused || (!on_screen(app) && typed_ > kPause))) ask(app);
    if (!taken_ && app.library.finding() == Library::Finding::Done) {
        taken_ = true, items_ = app.library.candidates(), in_ = {}, held_ = 0;
        const auto it = std::find_if(items_.begin(), items_.end(), [&](const Candidate& c) { return c.id == now_; });
        pick_ = it == items_.end() ? 0 : int(it - items_.begin()), lit_ = float(pick_), scroll_ = float(std::max(0, pick_ - 1));
    }
    if (const Candidate* c = focused(); c && taken_ && held_ > kRest && !search_.focused) app.library.want_box(c->id);
    const int seen = seen_in(rows_, pitch_), end = std::max(0, count() - seen), from = std::clamp(pick_ + 2 - seen, 0, end), to = std::clamp(pick_ - 1, from, end);
    scroll_ = follow(scroll_, roll_.to(pick_, float(std::clamp(int(std::lround(scroll_)), from, to))), dt, 16);
    lit_ = follow(lit_, float(pick_), dt, 26);
}

std::vector<Hint> GameSearch::hints(App& app) const {
    if (search_.focused) return search_.hints(app);
    std::vector<Hint> out;
    if (count()) out.push_back({Act::Ok, tr("é este", "this one")});
    out.push_back({Act::Edit, tr("pesquisar", "search")}), out.push_back({Act::Back, tr("voltar", "back")});
    return out;
}

void GameSearch::draw(App& app, Canvas& c, const Rect& r, int margin) {
    const Theme& t = app.theme();
    const int key = key_width(app, Act::Edit), n = count();
    const Rect button{r.x, r.y, key, 18}, field{button.right() + 5, r.y, r.w - key - 5, 18};
    rows_ = {r.x, r.y + 24, r.w, r.h - 24};
    const int pitch = pitch_ = rows_.h >= 110 ? 32 : 27;  // Taller rows are easier to touch.
    rows_.h = std::min(rows_.h, seen_in(rows_, pitch_) * pitch - 4);
    if (n > seen_in(rows_, pitch_)) rows_.w -= kMoreRoom;
    in_.piece(c, {r.x - 4, r.y - 4, r.w + 8, 26}, kFieldIn, [&](Canvas& on) { search_.draw(app, on, button, field, items_.size()); });
    melt_.keep(c, rows_.grown(2));
    const Rect was = c.clip();
    c.set_clip(intersect(was, rows_.grown(2)));
    roll_.area(app, c, rows_, pitch, float(n * pitch - 4 - rows_.h) / pitch, scroll_);
    for (int i = std::max(0, int(scroll_)); i < n; ++i) {
        const Rect row{rows_.x, rows_.y + int(std::lround((float(i) - scroll_) * pitch)), rows_.w, pitch - 4};
        if (row.y > rows_.bottom() + 4) break;
        search_.pick(app, c, row, pick_, i, [this](App&) { held_ = 0; });
        in_.piece(c, row.grown(4), row_in(i - int(scroll_)), [&](Canvas& on) {
            const bool on_it = i == pick_, own = i == int(items_.size());
            if (!own && items_[size_t(i)].id == now_) on.fill_round(row.grown(2), app.look.accent, 7);
            on.fill_round(row, mix(t.panel, t.back, 0.2f), 5);
            std::string name, about;
            if (own) name = app_ ? tr("pelo nome do app", "by the name of the app") : tr("pelo nome do arquivo", "by the name of its file"), about = file_;
            else {
                const Candidate& g = items_[size_t(i)];
                name = g.name, about = g.year ? std::to_string(g.year) : "";
                if (!g.platform.empty()) about += (about.empty() ? "" : " // ") + g.platform;
                if (g.more) about += " +" + std::to_string(g.more);
            }
            const int x = row.x + 8;
            int w = row.w - 16;
            if (!own && items_[size_t(i)].media == 0) {
                const char* none = tr("sem mídia", "no media");
                const int nw = Canvas::text_width(none, Font::Thin);
                on.text(row.right() - 8 - nw, row.y + (row.h - 5) / 2, none, mix(t.dim, app.look.accent, 0.5f), Font::Thin), w -= nw + 8;
            }
            const float held = on_it && !search_.focused ? held_ : -1;
            const std::initializer_list<int> overs = {Canvas::text_width(name) - w, Canvas::text_width(about, Font::Thin) - w};
            draw_fitted(app, on, x, row.cy() - 7, w, name, on_it ? t.text : mix(t.text, t.dim, 0.35f), held < 0 ? -1 : fitted_turn(held, overs, 0));
            draw_fitted(app, on, x, row.cy() + 2, w, about, t.dim, held < 0 ? -1 : fitted_turn(held, overs, 1), Font::Thin);
        });
    }
    if (n && !search_.focused)
        draw_focus(app, c, {rows_.x, rows_.y + int(std::lround((lit_ - scroll_) * pitch)), rows_.w, pitch - 4}, 5, in_.seen(row_in(pick_ - int(scroll_))));
    c.set_clip(was);
    const int above = int(scroll_ * pitch), below = std::max(0, n * pitch - 4 - rows_.h - above);
    melt_.draw(c, above, below), draw_more_beside(app, c, rows_.right(), r.right() + margin, rows_, above, below);
    if (!items_.empty()) return;
    const int y = rows_.y + own_ * pitch + (rows_.h - own_ * pitch) / 2 - 6;
    auto say = [&](const char* first, const char* second = "") {
        c.text_center(rows_.cx(), y, first, t.dim), c.text_center(rows_.cx(), y + 11, second, t.dim, Font::Thin);
    };
    if (asked_.empty()) return say(ask_name());
    switch (app.library.finding()) {
        case Library::Finding::Looking: return draw_loading(app, c, rows_.cx(), y + 3, 6);
        case Library::Finding::Refused: return say(tr("o iidb recusou a chave", "iidb refused the key"), tr("ajustes > sistema > integrações", "settings > system > integrations"));
        case Library::Finding::Offline: return say(tr("o iidb não respondeu", "iidb did not answer"), tr("veja a internet", "check the internet"));
        case Library::Finding::Done: return say(app_ ? tr("nenhum app com esse nome", "no app by that name") : tr("nenhum jogo com esse nome", "no game by that name"));
    }
}

}  // namespace catui
