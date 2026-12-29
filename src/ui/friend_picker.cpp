#include "ui/friend_picker.hpp"

#include <algorithm>
#include <cmath>

#include "ui/player_bubble.hpp"

namespace catui {

static constexpr int kRow = 28, kFace = 23, kTitle = 17, kField = 24;
static constexpr Turn kTopIn{0, 0.22f, 0.97f, 2};
static constexpr Turn row_in(int i) { return {0.03f + 0.025f * float(std::clamp(i, 0, 12)), 0.24f, 0.95f, 3}; }
static int seen_in(const Rect& list) { return std::max(1, list.h / kRow); }

void FriendPicker::open(App& app, Options options) {
    options_ = std::move(options), search_.clear(), app.input.typed.clear(), rows_.clear(), marks_.clear(), in_ = {};
    pick_ = 0, scroll_ = lit_ = held_ = 0, put_ = 9, roll_.reset();
    refresh(app);
}

// Friends who are here go first, then the rest.
void FriendPicker::refresh(App& app) {
    const std::string want = search_key(search_.query);
    std::vector<Row> now, away;
    for (size_t i = 0; i < options_.extras.size() && want.empty(); ++i) now.push_back({Row::Another, std::to_string(i)});
    if (options_.party && want.empty() && !app.party.friends().empty()) now.push_back({Row::Party, "party"});
    auto add = [&](const Friend& f, bool here) {
        const auto same = [&](const Row& r) { return r.kind == Row::Person && r.key == f.key(); };
        if ((options_.only && !options_.only(f)) || std::any_of(now.begin(), now.end(), same)) return;
        if (want.empty() || search_key(f.name).find(want) != std::string::npos || search_key(f.handle).find(want) != std::string::npos) (here ? now : away).push_back({Row::Person, f.key(), here});
    };
    for (const Friend& f : app.party.friends()) add(f, true);
    for (const Friend& f : app.friends.friends()) add(f, f.here);
    now.insert(now.end(), away.begin(), away.end());
    if (now == rows_) return;
    const Row focused = at() ? *at() : Row{Row::Another, ""};
    rows_ = std::move(now);
    const auto it = std::find_if(rows_.begin(), rows_.end(), [&](const Row& r) { return r.kind == focused.kind && r.key == focused.key; });
    if (it != rows_.end()) pick_ = int(it - rows_.begin());
    else pick_ = std::clamp(pick_, 0, std::max(0, int(rows_.size()) - 1));
}

int FriendPicker::extra() const { return at() && at()->kind == Row::Another ? std::stoi(at()->key) : -1; }
bool FriendPicker::party() const { return at() && at()->kind == Row::Party; }
const Friend* FriendPicker::chosen(const App& app) const { return at() && at()->kind == Row::Person ? app.person(at()->key) : nullptr; }

void FriendPicker::mark(std::string text) {
    if (at()) tag_ = std::move(text), marks_.insert(at()->key), put_ = 0;
}
bool FriendPicker::marked() const { return at() && marks_.contains(at()->key); }

FriendPicker::Went FriendPicker::act(App& app, Act a) {
    if (search_.focused) {
        if (search_.act(app, a)) pick_ = 0, refresh(app);
        return Went::Stay;
    }
    const int page = seen_in(list_);
    int to = pick_;
    switch (a) {
        case Act::Back:
        case Act::Menu: return app.mixer.sfx("back"), Went::Back;
        case Act::Up: to = pick_ - 1; break;
        case Act::Down: to = pick_ + 1; break;
        case Act::PrevPage: to = pick_ - page; break;
        case Act::NextPage: to = pick_ + page; break;
        case Act::Edit: return search_.focus(app), Went::Stay;
        case Act::Ok:
            if (!at()) return app.mixer.sfx("back"), Went::Stay;
            if (const Friend* f = chosen(app); f && !at()->here) return app.mixer.sfx("back"), app.alert(f->name + tr(" não está no catui agora", " is not on catui now")), Went::Stay;
            return Went::Chosen;
        default: return Went::Stay;
    }
    to = std::clamp(to, 0, std::max(0, int(rows_.size()) - 1));
    if (to != pick_) pick_ = to, held_ = 0, put_ = 9, app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
    return Went::Stay;
}

void FriendPicker::update(App& app, double dt) {
    in_.update(app.look, dt), held_ += float(dt), put_ += float(dt);
    if (search_.update(app, dt)) pick_ = 0;
    refresh(app);
    scroll_ = follow(scroll_, roll_.to(pick_, std::clamp(scroll_, float(std::max(0, pick_ - seen_in(list_) + 1)), float(pick_))), dt, 16);
    lit_ = follow(lit_, float(pick_), dt, 26);
}

std::vector<Hint> FriendPicker::hints(App& app, const char* choose) const {
    if (search_.focused) return search_.hints(app);
    return {{Act::Edit, tr("pesquisar", "search")}, {Act::Ok, choose}, {Act::Back, tr("voltar", "back")}};
}

void FriendPicker::draw(App& app, Canvas& c, const Rect& r, const char* title, int margin) {
    if (search_.on_screen(app)) return search_.draw_typing(app, c, r, tr("digite o nome do amigo", "type the name of the friend"));
    const Theme& t = app.theme();
    const int key = key_width(app, Act::Edit), n = int(rows_.size());
    const Rect button{r.x, r.y + kTitle, key, 18}, field{button.right() + 5, button.y, r.w - key - 5, 18};
    list_ = {r.x, field.y + kField, r.w, r.bottom() - field.y - kField};
    if (n > seen_in(list_)) list_.w -= kMoreRoom;
    const size_t people = size_t(std::count_if(rows_.begin(), rows_.end(), [](const Row& row) { return row.kind == Row::Person; }));
    in_.piece(c, {r.x - 4, r.y - 4, r.w + 8, kTitle + 26}, kTopIn, [&](Canvas& on) {
        on.text(r.x, r.y, title, t.text, Font::Big);
        search_.draw(app, on, button, field, people);
    });
    melt_.keep(c, list_.grown(2));
    const Rect was = c.clip();
    c.set_clip(intersect(was, list_.grown(2)));
    roll_.area(app, c, list_, kRow, float(n * kRow - 3 - list_.h) / kRow, scroll_);
    for (int i = std::max(0, int(scroll_)); i < n; ++i) {
        const Rect row{list_.x, list_.y + int(std::lround((float(i) - scroll_) * kRow)), list_.w, kRow - 3};
        if (row.y > list_.bottom() + 4) break;
        search_.pick(app, c, row, pick_, i, [this](App&) { held_ = 0, put_ = 9; });
        in_.piece(c, row.grown(4), row_in(i - int(scroll_)), [&](Canvas& on) { draw_row(app, on, row, rows_[size_t(i)], i == pick_); });
    }
    const char* none = !search_.query.empty() ? tr("nenhum amigo com esse nome", "no friend by that name") : tr("você ainda não tem amigos aqui", "you have no friends here yet");
    if (!people) c.text_center(list_.cx(), std::min(list_.bottom() - 12, list_.y + n * kRow + 14), none, t.dim);
    if (n && !search_.focused) draw_focus(app, c, {list_.x, list_.y + int(std::lround((lit_ - scroll_) * kRow)), list_.w, kRow - 3}, app.look.key(), in_.seen(row_in(pick_ - int(scroll_))));
    c.set_clip(was);
    const int above = int(scroll_ * kRow), below = std::max(0, n * kRow - 3 - list_.h - above);
    melt_.draw(c, above, below), draw_more_beside(app, c, list_.right(), r.right() + margin, list_, above, below);
}

void FriendPicker::draw_row(App& app, Canvas& c, const Rect& r, const Row& row, bool lit) {
    const Theme& t = app.theme();
    c.fill_round(r, lit ? t.panel_light : mix(t.panel_light, t.panel, 0.6f), app.look.key());
    const Friend* f = row.kind == Row::Person ? app.person(row.key) : nullptr;
    const Rect face{r.x + 2, r.cy() - kFace / 2, kFace, kFace};
    if (f) draw_friend(app, c, face.cx(), face.cy(), kFace, *f, row.here);
    else c.mask(row.kind == Row::Party ? mask::people : options_.extras[size_t(std::stoi(row.key))].icon, 7, face.cx() - 4, r.cy() - 3, lit ? app.look.accent : t.dim);
    if (f && !row.here) c.fill_round(face, see_through(lit ? t.panel_light : t.panel, 0.45f), app.look.round(float(kFace) / 2));
    int right = r.right() - 8;
    if (marks_.contains(row.key)) {
        const float grow = lit ? ease_back(std::min(1.f, put_ / 0.25f), app.look.bounce) : 1;
        const int w = Canvas::text_width(tag_) + 8, gw = std::max(1, int(std::lround(float(w) * grow)));
        c.fill_round({right - w / 2 - gw / 2, r.cy() - 6, gw, 11}, app.look.accent, 4);
        if (grow > 0.8f) c.text(right - w + 4, r.cy() - 3, tag_, brand::ink);
        right -= w + 8;
    } else if (f) {
        const std::string said = !row.here ? "offline" : ellipsis(f->playing, r.w / 3, Font::Thin);
        const int w = Canvas::text_width(said, Font::Thin);
        c.text(right - w, r.cy() - 2, said, t.dim, Font::Thin);
        if (w) right -= w + 8;
    }
    const std::string name = f ? f->name : row.kind == Row::Party ? tr("toda a party", "the whole party") : options_.extras[size_t(std::stoi(row.key))].text;
    const int from = face.right() + 7;
    draw_fitted(app, c, from, r.cy() - 2, right - from, name, !row.here ? t.dim : lit ? t.text : mix(t.text, t.dim, 0.35f), lit ? held_ : -1);
}

}  // namespace catui
