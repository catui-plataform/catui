#include "ui/avatar_picker.hpp"

#include <algorithm>
#include <cmath>

#include "ui/widgets.hpp"

namespace catui {

static int own_place() { return int(avatar_faces().size()); }

void AvatarPicker::start() {
    row_ = 0, was_part_ = 0, part_changes_ = 0;
    std::fill(std::begin(since_), std::end(since_), 1.f), since_[0] = 0;
}
void AvatarPicker::start(const Avatar& now, const Image& own) {
    avatar = now, picture = own, avatar.picture = now.picture && !own.empty(), on_import_ = false, changes_ = 0, roll_ = 1, changed_ = 1;
    start();
}

void AvatarPicker::update(App& app, double dt) {
    changed_ += float(dt), roll_ += float(dt);
    if (row_ != was_part_) since_[was_part_] = 0, since_[row_] = 0, was_part_ = row_, part_changes_ = 0;
    for (float& s : since_) s += float(dt);
    if (!app.input.dropped.empty()) take(app, std::exchange(app.input.dropped, {}));
    if (std::string file = take_chosen_file(); !file.empty()) take(app, file);
}

std::vector<Hint> AvatarPicker::hints(const char* done) const {
    return {{Act::Ok, row_ == Face && on_import_ ? tr("importar", "import") : row_ < last_part() ? tr("próxima parte", "next part") : done},
            {Act::Edit, on_picture() ? tr("remover", "remove") : tr("sortear", "random")}, {Act::Back, tr("voltar", "back")}};
}

bool AvatarPicker::open_part(int part) const {
    if (avatar.picture) return part == Face;
    return part != Marks || avatar.face < avatar_cats();
}
int AvatarPicker::count(int part) const {
    switch (part) {
        case Face: return import_place() + 1;
        case Fur: return int(avatar_furs().size());
        case Marks: return int(avatar_marks().size());
        case Behind: return int(avatar_colors().size());
        default: return int(avatar_backs().size());
    }
}
int AvatarPicker::import_place() const { return own_place() + !picture.empty(); }
int AvatarPicker::slot(int part) const {
    switch (part) {
        case Face: return on_import_ ? import_place() : avatar.picture ? own_place() : avatar.face;
        case Fur: return avatar.fur;
        case Marks: return avatar.marks;
        case Behind: return avatar.color;
        default: return avatar.back;
    }
}
void AvatarPicker::choose(int part, int k) {
    switch (part) {
        case Face:
            on_import_ = k == import_place();
            if (on_import_) break;
            avatar.picture = k == own_place();
            if (!avatar.picture) avatar.face = k;
            break;
        case Fur: avatar.fur = k; break;
        case Marks: avatar.marks = k; break;
        case Behind: avatar.color = k; break;
        default: avatar.back = k;
    }
}
int AvatarPicker::last_part() const {
    for (int part = kParts - 1; part > 0; --part)
        if (open_part(part)) return part;
    return 0;
}

// The arrows only move inside the open part, so nothing else changes by accident.
AvatarPicker::Went AvatarPicker::act(App& app, Act a) {
    const int n = count(row_), at = slot(row_);
    auto changed = [&](int k) { choose(row_, k), changed_ = 0, changes_++, part_changes_++, app.mixer.sfx("nav"); };
    if (a == Act::Left || a == Act::Right) changed((at + (a == Act::Right ? 1 : n - 1)) % n);
    else if (a == Act::Up || a == Act::Down) {
        const int to = at + (a == Act::Down ? columns_ : -columns_);
        if (to >= 0 && to < n) changed(to);
        else if (a == Act::Down && at / columns_ < (n - 1) / columns_) changed(n - 1);
    } else if (a == Act::Ok) {
        if (row_ == Face && on_import_) return choose_image_file(), Went::Stay;
        for (int to = row_ + 1; to < kParts; ++to)
            if (open_part(to)) {
                row_ = to, app.mixer.sfx("ok");
                return Went::Stay;
            }
        return Went::Done;
    } else if (a == Act::Back || a == Act::Menu) {
        for (int to = row_ - 1; to >= 0; --to)
            if (open_part(to)) {
                row_ = to, app.mixer.sfx("back");
                return Went::Stay;
            }
        return Went::Back;
    } else if (a == Act::Edit && on_picture()) remove(app);
    else if (a == Act::Edit) {
        rolls_++, roll_ = 0, changed_ = 0.36f, changes_++, part_changes_++, on_import_ = false, app.mixer.sfx("page");
        avatar = lucky(rolls_ * 7919u);
        if (!open_part(row_)) row_ = Face;
    }
    return Went::Stay;
}
Avatar AvatarPicker::lucky(uint32_t seed) {
    auto pick = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return int((seed >> 8) % uint32_t(n));
    };
    Avatar a;
    a.face = pick(int(avatar_faces().size())), a.fur = pick(int(avatar_furs().size())), a.marks = pick(int(avatar_marks().size()));
    a.color = pick(int(avatar_colors().size())), a.back = pick(int(avatar_backs().size()));
    return a;
}

void AvatarPicker::take(App& app, const std::string& file) {
    const Image photo = load_image(file);
    if (photo.empty()) {
        app.alert(tr("não deu para abrir essa imagem", "that picture could not be opened")), app.mixer.sfx("back");
        return;
    }
    picture = pixel_picture(photo), avatar.picture = true, on_import_ = false, row_ = Face, changed_ = 0, changes_++;
    app.mixer.sfx("ok");
}
void AvatarPicker::remove(App& app) {
    picture = {}, avatar.picture = false, changed_ = 0, changes_++, part_changes_++;
    app.mixer.sfx("back");
}
Avatar AvatarPicker::shown() const {
    if (roll_ < 0.36f) return lucky(rolls_ * 7919u + uint32_t(roll_ / 0.06f) * 104729u + 1);
    return avatar;
}

void AvatarPicker::draw(App& app, Canvas& c, const Rect& r, const std::string& name_of) {
    const Theme& t = app.theme();
    const Rect clip = c.clip();
    constexpr int gap = 4, name = 24, kMost = 48;
    const bool wide = r.w * 10 >= r.h * 13;
    Rect card, parts;
    if (wide) {
        const int side = std::min(r.h - name, r.w * 34 / 100);
        card = {r.x, r.y + (r.h - side - name) / 2, side, side};
        parts = {card.right() + 16, r.y, r.right() - card.right() - 16, r.h};
    } else {
        const int side = std::min(r.w * 42 / 100, r.h * 24 / 100);
        card = {r.cx() - side / 2, r.y, side, side};
        parts = {r.x, card.bottom() + name + 6, r.w, r.bottom() - card.bottom() - name - 6};
    }
    const int lift = changed_ < 0.09f ? 2 : 0;
    draw_avatar(c, card.moved(0, -lift), shown(), app.look.tile(), &picture);
    const std::string shown_name = upper(name_of);
    const bool big = Canvas::text_width(shown_name, Font::Big) <= card.w;
    c.text_center(card.cx(), card.bottom() + 9, big ? shown_name : ellipsis(shown_name, card.w), t.text, big ? Font::Big : Font::Small);

    // All parts use the same tile size, the largest one that fits the faces.
    const int columns = columns_ = parts.w >= 8 * 24 + 7 * 3 ? 8 : 4, faces_lines = (count(Face) + columns - 1) / columns;
    const int room = parts.h - kParts * (20 + gap) - 8;
    const int size = std::max(14, std::min({kMost, (parts.w - 3 * (columns - 1)) / columns, (room - 3 * (faces_lines - 1)) / faces_lines}));
    const int bar = std::clamp((parts.h - (faces_lines * (size + 3) + 5) - kParts * gap) / kParts, 20, 30);
    const char* labels[kParts] = {tr("rosto", "face"), tr("pelo", "fur"), tr("marcas", "marks"), tr("fundo", "background"), tr("estampa", "print")};
    int y = parts.y;
    for (int part = 0; part < kParts; ++part) {
        const bool active = part == row_, open = open_part(part);
        const int n = count(part), lines = (n + columns - 1) / columns, inner = lines * (size + 3) - 3 + 8;
        const float since = since_[part];
        const float open_by = active ? ease_back(std::min(1.f, since / 0.3f), app.look.bounce * 0.6f) : 1 - std::min(1.f, since / 0.14f);
        const int shown = std::max(0, int(std::lround(open_by * float(inner))));
        const Rect b{parts.x, y, parts.w, bar};
        const bool under = open && !active && app.spots.add(c, b, nullptr, [this, part](App& app) { row_ = part, app.mixer.sfx("nav"); });
        c.fill_round(b, active || under ? t.panel_light : mix(t.panel_light, t.panel, 0.55f), app.look.key());
        const Color ink = !open ? mix(t.dim, t.panel, 0.5f) : active ? t.text : t.dim;
        const std::string number = std::to_string(part + 1) + "/" + std::to_string(int(kParts));
        c.text(b.x + 8, b.y + (bar - 5) / 2, number, active ? app.look.accent : ink);
        c.text(b.x + 8 + Canvas::text_width("5/5") + 8, b.y + (bar - 5) / 2, labels[part], ink);
        if (open) {
            const Rect thumb{b.right() - bar + 3, b.y + 3, bar - 6, bar - 6};
            const bool done = !active && part < row_ && since < 0.16f;
            draw_choice(app, c, thumb.moved(0, done ? -2 : 0), part, slot(part));
            const int label_end = b.x + 16 + Canvas::text_width("5/5") + Canvas::text_width(labels[part]);
            if (active) {
                const int keys = sides_width(app);
                const std::string value = value_name(part, slot(part));
                int x = thumb.x - 6 - keys;
                if (x - 6 - Canvas::text_width(value) > label_end) c.text(x - 6 - Canvas::text_width(value), b.y + (bar - 5) / 2, value, t.text);
                if (x > label_end) draw_sides(app, c, x, b.y + bar / 2);
            } else {
                const std::string value = value_name(part, slot(part));
                const int vx = thumb.x - 6 - Canvas::text_width(value);
                if (vx > label_end) c.text(vx, b.y + (bar - 5) / 2, value, t.dim);
            }
        }
        if (active) draw_focus(app, c, b, app.look.key());
        y += bar;
        if (shown > 0) {
            const int gx = parts.x + (parts.w - (columns * size + 3 * (columns - 1))) / 2;
            c.set_clip(intersect(clip, {parts.x - 4, y, parts.w + 8, shown}));
            for (int k = 0; k < n; ++k) {
                const float own = active ? std::clamp((since - 0.04f - float(k) * 0.018f) / 0.16f, 0.f, 1.f) : 1;
                if (own <= 0) continue;
                const int drop = int(std::lround((1 - ease_out(own)) * 6));
                const Rect it{gx + k % columns * (size + 3), y + 4 + k / columns * (size + 3) - drop, size, size};
                const bool under = active && app.spots.add(c, it.grown(1), nullptr, [this, part, k](App& app) {
                    choose(part, k), changed_ = 0, changes_++, part_changes_++, app.mixer.sfx("nav");
                    if (part == Face && k == import_place()) Spots::press(app, Act::Ok);
                });
                draw_choice(app, c, it.moved(0, under && k != slot(part) ? -1 : 0), part, k);
                if (k == slot(part)) draw_focus(app, c, it, app.look.key(), active ? 1 : 0.4f);
            }
            c.set_clip(clip);
            y += shown;
        }
        y += gap;
    }
    if (row_ == Face && on_import_ && y + 2 <= r.bottom() - 6)
        c.text_center(parts.cx(), y + 2, ellipsis(tr("ok: escolher uma imagem // ou solte uma na janela", "ok: choose a picture // or drop one on the window"), parts.w), t.dim);
}
std::string AvatarPicker::value_name(int row, int k) const {
    auto name = [](const auto& list, int i) { return std::string(tr(list[size_t(i)].pt, list[size_t(i)].en)); };
    switch (row) {
        case Face: return k == import_place() ? tr("importar", "import") : k == own_place() ? tr("a sua imagem", "your picture") : name(avatar_faces(), k);
        case Fur: return name(avatar_furs(), k);
        case Marks: return name(avatar_marks(), k);
        case Behind: return name(avatar_colors(), k);
        default: return name(avatar_backs(), k);
    }
}
void AvatarPicker::draw_choice(App& app, Canvas& c, const Rect& r, int row, int k) {
    const Theme& t = app.theme();
    const int radius = std::max(2, app.look.key() - 1);
    if (row == Fur || row == Behind) {
        const Color color = row == Fur ? avatar_furs()[size_t(k)].color : avatar_colors()[size_t(k)].color;
        c.fill_round(r, mix(color, brand::cream, 0.25f), radius);
        c.fill_round(r.grown(-1), color, radius - 1);
        return;
    }
    if (row == Face && k == own_place() && !picture.empty()) {
        Avatar mine;
        mine.picture = true;
        return draw_avatar(c, r, mine, radius, &picture);
    }
    if (row == Face && k == import_place()) {
        c.fill_round(r, mix(t.panel_light, t.panel, 0.3f), radius);
        const int s = std::max(1, r.w / 10);
        c.fill({r.cx() - 2 * s, r.cy() - s / 2, 4 * s + 1, s}, t.text), c.fill({r.cx() - s / 2, r.cy() - 2 * s, s, 4 * s + 1}, t.text);
        return;
    }
    Avatar a = avatar;
    a.picture = false;
    if (row == Face) a.face = k;
    if (row == Marks) a.marks = k;
    if (row == Print) a.back = k;
    draw_avatar(c, r, a, radius);
}

}  // namespace catui
