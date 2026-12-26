#include "ui/cover_picker.hpp"

#include <algorithm>
#include <cmath>

#include "ui/widgets.hpp"

namespace catui {

void CoverPicker::start(int now, const Image& picture) {
    banner = now, own = picture, slot_ = now == kOwnBanner ? covers() : std::clamp(now, 0, covers() - 1), changed_ = 1;
    shown_.forget(), thumbs_.clear();
}

void CoverPicker::go(App& app, int to) {
    if (to == slot_) return;
    slot_ = to, app.mixer.sfx("nav");
    if (to < covers()) banner = to, changed_ = 0;
    else if (to < import_place()) banner = kOwnBanner, changed_ = 0;
}

CoverPicker::Went CoverPicker::act(App& app, Act a) {
    if (a == Act::Down) {
        if (slot_ + kColumns <= import_place()) go(app, slot_ + kColumns);
        else if (slot_ / kColumns < import_place() / kColumns) go(app, import_place());  // The last row may be shorter.
        else return Went::Down;
    } else if (a == Act::Up) {
        if (slot_ - kColumns >= 0) go(app, slot_ - kColumns);
    } else if (a == Act::Left || a == Act::Right) go(app, std::clamp(slot_ + (a == Act::Right ? 1 : -1), 0, import_place()));
    else if (a == Act::Edit && removes()) {
        own = {}, banner = slot_ = 0, changed_ = 0;
        shown_.forget(), thumbs_.clear(), app.mixer.sfx("back");
    } else if (a == Act::Ok) {
        if (slot_ == import_place()) return choose_image_file(), Went::Stay;
        return Went::Done;
    }
    return Went::Stay;
}

void CoverPicker::update(App& app, double dt) {
    changed_ += float(dt);
    if (!app.input.dropped.empty()) take(app, std::exchange(app.input.dropped, {}));
    if (std::string file = take_chosen_file(); !file.empty()) take(app, file);
}

void CoverPicker::take(App& app, const std::string& file) {
    Image cover = banner_picture(load_image(file));
    if (cover.empty()) return app.alert(tr("não deu para abrir essa imagem", "that picture could not be opened")), app.mixer.sfx("back");
    own = std::move(cover), banner = kOwnBanner, slot_ = covers(), changed_ = 0;
    shown_.forget(), thumbs_.clear();
    app.mixer.sfx("ok");
}

std::vector<Hint> CoverPicker::hints() const {
    std::vector<Hint> all{{Act::Ok, slot_ < import_place() ? tr("escolher", "choose") : tr("importar", "import")}};
    if (removes()) all.push_back({Act::Edit, tr("remover", "remove")});
    all.push_back({Act::Back, tr("voltar", "back")});
    return all;
}

void CoverPicker::draw(App& app, Canvas& c, const Rect& r, bool focus, float since) {
    const Theme& t = app.theme();
    const int label_y = r.y;
    const std::string what = slot_ < covers() ? std::string(tr(profile_banners()[size_t(slot_)].pt, profile_banners()[size_t(slot_)].en))
                           : slot_ == import_place() ? std::string(tr("importar uma imagem", "import a picture"))
                                                : std::string(tr("a sua imagem", "your picture"));
    c.text(r.x, label_y, tr("capa", "cover"), focus ? t.text : t.dim);
    c.text(r.x + Canvas::text_width(tr("capa", "cover")) + 8, label_y, upper(what), focus ? app.look.accent : t.dim);
    if (focus) draw_sides(app, c, r.right() - sides_width(app), label_y + 2);
    const int grid_y = label_y + 12, n = import_place() + 1, columns = kColumns, gap = 6;
    const int tw = (r.w - gap * (columns - 1)) / columns;
    const int rows = (n + columns - 1) / columns, room = r.bottom() - grid_y;
    const int th = std::max(14, std::min(tw * 2 / 5, (room - gap * (rows - 1)) / rows));
    if (int(thumbs_.size()) != n) thumbs_.assign(size_t(n), BannerView());
    for (int k = 0; k < n; ++k) {
        const float here = std::clamp((since - 0.2f - float(k) * 0.03f) / 0.18f, 0.f, 1.f);
        if (here <= 0) continue;
        Rect tile{r.x + (k % columns) * (tw + gap), grid_y + (k / columns) * (th + gap) + int(std::lround((1 - ease_out(here)) * 5)), tw, th};
        const bool worn = k < covers() ? banner == k : banner == kOwnBanner && k < import_place();
        app.spots.add(c, tile.grown(gap / 2), nullptr, [this, k](App& app) {
            go(app, k);
            if (k == import_place()) Spots::press(app, Act::Ok);
        });
        if (worn) c.fill_round(tile.grown(2), app.look.accent, app.look.key() + 2);
        if (k < covers()) thumbs_[size_t(k)].draw(app, c, tile, k, here, nullptr, true, app.look.key());
        else if (k < import_place()) thumbs_[size_t(k)].draw(app, c, tile, kOwnBanner, here, &own, true, app.look.key());
        else c.fill_round(tile, mix(t.panel_light, t.panel, 0.4f), app.look.key());
        if (k == import_place()) {
            const char* word = tr("importar", "import");
            const int w = 7 + 5 + Canvas::text_width(word), x = tile.cx() - w / 2, y = tile.cy();
            c.fill({x, y, 7, 1}, t.text), c.fill({x + 3, y - 3, 1, 7}, t.text);
            c.text(x + 12, y - 2, word, t.text);
        }
        if (focus && k == slot_) draw_focus(app, c, tile, app.look.key());
    }
}

}  // namespace catui
