#include "ui/proton_shelf.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace catui {

const char* const kPenguin[] = {"...###...", "..#.#.#..", "..#####..", ".##...##.", ".#.....#.", ".##...##.", "..##.##.."};

namespace {

const char* const kAgain[] = {".###.#", "#...##", "#..###", "#....#", ".####."};

constexpr int kGap = 8, kSmallest = 96;  // Minimum width of a tile.

// "GE-Proton11-19" becomes GE-PROTON and 11-19, "Proton 9.0 (Beta)" becomes STEAM and 9.0 (BETA).
std::pair<std::string, std::string> family_and_version(const std::string& name, bool ours) {
    if (name.rfind("GE-Proton", 0) == 0) return {"ge-proton", name.substr(9)};
    if (name.rfind("Proton - ", 0) == 0) return {"steam", name.substr(9)};
    if (name.rfind("Proton ", 0) == 0) return {"steam", name.substr(7)};
    return {ours ? "catui" : "steam", name};
}

std::string megabytes(int64_t bytes) { return std::to_string((bytes + (1 << 19)) >> 20) + " MB"; }

}  // namespace

std::vector<ProtonShelf::Item> ProtonShelf::items(const App& app) const {
    std::vector<Item> all;
    const fs::path used = proton_package(app.protons, app.settings.proton);
    for (int i = 0; i < int(app.protons.size()); ++i)
        if (app.protons[size_t(i)].root == used) all.push_back({Item::Installed, app.protons[size_t(i)].name, i});
    for (int i = 0; i < int(app.protons.size()); ++i)
        if (app.protons[size_t(i)].root != used) all.push_back({Item::Installed, app.protons[size_t(i)].name, i});
    const auto& releases = app.proton_store.releases;
    // Only list the newest ones. Older versions are available in Steam.
    for (int i = 0, shown = 0; i < int(releases.size()) && shown < 12; ++i) {
        const auto& r = releases[size_t(i)];
        if (std::any_of(app.protons.begin(), app.protons.end(), [&](const ProtonPackage& p) { return p.name == r.name; })) continue;
        all.push_back({Item::Release, r.name, i}), ++shown;
    }
    if (app.proton_store.listing()) all.push_back({Item::Waiting, "..."});
    else all.push_back({Item::Search, "?"});
    return all;
}

int ProtonShelf::focused(const std::vector<Item>& all) const {
    for (int i = 0; i < int(all.size()); ++i)
        if (all[size_t(i)].name == focus_name_) return i;
    return std::clamp(focus_, 0, int(all.size()) - 1);
}

void ProtonShelf::start(App& app) {
    focus_ = 0, focus_name_.clear(), armed_ = false, snap_ = true, changed_ = 1;
    if (app.proton_store.releases.empty() && !app.proton_store.busy() && !app.proton_store.failed) app.proton_store.refresh();
}

ProtonShelf::Grid ProtonShelf::grid(const Rect& r) {
    Grid g;
    g.columns = std::max(1, (r.w + kGap) / (kSmallest + kGap));
    g.w = (r.w - (g.columns - 1) * kGap) / g.columns;
    g.rows_seen = std::max(1, (r.h + kGap) / (78 + kGap));
    g.h = (r.h - (g.rows_seen - 1) * kGap) / g.rows_seen;
    return g;
}

ProtonShelf::Went ProtonShelf::act(App& app, Act a) {
    const std::vector<Item> all = items(app);
    const int at = focused(all), n = int(all.size()), columns = grid(area_).columns;
    if (a == Act::Back) return app.mixer.sfx("back"), Went::Back;
    if (a == Act::Left || a == Act::Right || a == Act::Up || a == Act::Down) {
        int to = at + (a == Act::Left ? -1 : a == Act::Right ? 1 : a == Act::Up ? -columns : columns);
        if (a == Act::Left && at % columns == 0) to = at;
        if (a == Act::Right && (at % columns == columns - 1 || at == n - 1)) to = at;
        if (a == Act::Down && to >= n) to = (at / columns + 1) * columns < n ? n - 1 : at;
        if (to < 0 || to >= n) to = at;
        if (to != at) app.mixer.sfx("nav"), armed_ = false, changed_ = 0;
        focus_ = to, focus_name_ = all[size_t(to)].name;
        return Went::Stay;
    }
    const Item& it = all[size_t(at)];
    ProtonStore& store = app.proton_store;
    if (a == Act::Edit && it.kind == Item::Installed && app.protons[size_t(it.index)].ours) {
        if (!armed_) return armed_ = true, app.mixer.sfx("nav"), Went::Stay;
        armed_ = false;
        std::error_code ec;
        fs::remove_all(app.protons[size_t(it.index)].root, ec);
        if (app.settings.proton == it.name) app.settings.proton.clear(), app.settings.save();
        app.rescan(), app.alert(ec ? tr("não deu pra apagar", "could not delete") : tr("versão apagada", "version deleted"));
        app.mixer.sfx("back");
        return Went::Stay;
    }
    if (a != Act::Ok) return Went::Stay;
    armed_ = false, changed_ = 0;
    switch (it.kind) {
        case Item::Installed:
            if (proton_package(app.protons, app.settings.proton) != app.protons[size_t(it.index)].root) {
                app.settings.proton = it.name, app.settings.save(), app.rescan();
                focus_ = 0, focus_name_ = it.name;
                app.alert(tr("em uso: ", "in use: ") + it.name);
                app.mixer.sfx("ok");
            } else app.mixer.sfx("nav");
            break;
        case Item::Release:
            if (store.bringing() == it.name) store.cancel(), app.mixer.sfx("back");
            else if (store.busy()) app.alert(tr("espere o que já está vindo", "wait for the one on its way")), app.mixer.sfx("nav");
            else store.install(store.releases[size_t(it.index)]), app.mixer.sfx("ok");
            break;
        case Item::Search: store.refresh(), app.mixer.sfx("ok"); break;
        case Item::Waiting: app.mixer.sfx("nav"); break;
    }
    return Went::Stay;
}

void ProtonShelf::update(App& app, double dt) {
    time_ += float(dt), changed_ += float(dt);
    const std::vector<Item> all = items(app);
    const int at = focused(all);
    const Grid g = grid(area_);
    const int rows = (int(all.size()) + g.columns - 1) / g.columns, row = at / g.columns;
    const float x = float((at % g.columns) * (g.w + kGap)), y = float(row * (g.h + kGap));
    const float most = float(std::max(0, rows * (g.h + kGap) - kGap - area_.h));
    most_ = int(most);
    const float to = std::clamp(app.spots.leads() ? std::clamp(scroll_, y + float(g.h - area_.h), y) : y - float(area_.h - g.h) / 2, 0.f, most);
    if (snap_) scroll_ = to, roll_.reset(), focus_x_ = x, focus_y_ = y, snap_ = false;
    scroll_ = follow(scroll_, roll_.to(at, to), dt, 16), focus_x_ = follow(focus_x_, x, dt, 22), focus_y_ = follow(focus_y_, y, dt, 22);
}

std::vector<Hint> ProtonShelf::hints(App& app) const {
    const std::vector<Item> all = items(app);
    const Item& it = all[size_t(focused(all))];
    std::vector<Hint> out;
    switch (it.kind) {
        case Item::Installed:
            if (proton_package(app.protons, app.settings.proton) != app.protons[size_t(it.index)].root) out.push_back({Act::Ok, tr("usar", "use")});
            if (app.protons[size_t(it.index)].ours) out.push_back({Act::Edit, armed_ ? tr("confirmar", "confirm") : tr("apagar", "delete")});
            break;
        case Item::Release: out.push_back({Act::Ok, app.proton_store.bringing() == it.name ? tr("cancelar", "cancel") : tr("baixar", "download")}); break;
        case Item::Search: out.push_back({Act::Ok, tr("procurar", "look for")}); break;
        case Item::Waiting: break;
    }
    out.push_back({Act::Back, tr("voltar", "back")});
    return out;
}

void ProtonShelf::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Color accent = app.look.accent, alert = notice_color(NoticeKind::Alert);
    const fs::path used = proton_package(app.protons, app.settings.proton);
    const std::vector<Item> all = items(app);
    const int at = focused(all);
    const ProtonStore& store = app.proton_store;
    area_ = r;
    const Grid g = grid(r);
    const int moved = int(std::lround(scroll_)), inner = std::max(0, app.look.panel() - 1);
    const Rect window = r.grown(6);
    roll_.area(app, c, window, 1, float(most_), scroll_);
    c.set_clip(intersect(window, c.clip()));
    for (int i = 0; i < int(all.size()); ++i) {
        const Item& it = all[size_t(i)];
        const Rect tile{r.x + (i % g.columns) * (g.w + kGap), r.y + (i / g.columns) * (g.h + kGap) - moved, g.w, g.h};
        if (tile.bottom() < window.y || tile.y > window.bottom()) continue;
        const bool on_pc = it.kind == Item::Installed, in_use = on_pc && app.protons[size_t(it.index)].root == used;
        const bool coming = it.kind == Item::Release && store.bringing() == it.name, asking = armed_ && i == at;
        app.spots.add(c, tile.grown(kGap / 2), [this, i, at, name = it.name](App& app) {
            if (i != at) focus_ = i, focus_name_ = name, armed_ = false, changed_ = 0, app.mixer.sfx("nav");
        });
        draw_panel(app, c, tile);
        if (in_use) c.fill_round(tile.grown(-1), see_through(accent, 0.10f), inner);
        if (asking) c.fill_round(tile.grown(-1), see_through(alert, 0.14f), inner);

        if (it.kind == Item::Waiting || it.kind == Item::Search) {
            if (it.kind == Item::Waiting)
                for (int d = 0; d < 3; ++d) {
                    const float k = 0.5f + 0.5f * std::sin(time_ * 5 - float(d) * 0.9f);
                    c.circle(tile.cx() - 10 + d * 10, tile.cy() - 3, 2 + int(std::lround(k)), see_through(t.dim, 0.4f + 0.6f * k));
                }
            else c.mask(kAgain, 5, tile.cx() - 3, tile.cy() - 8, store.failed ? alert : t.dim);
            if (it.kind == Item::Search)
                c.text_center(tile.cx(), tile.cy() + 4, store.failed ? tr("tentar de novo", "try again") : tr("procurar", "look for"), store.failed ? alert : t.dim);
            continue;
        }
        const bool ours = on_pc && app.protons[size_t(it.index)].ours;
        const auto [family, version] = family_and_version(it.name, ours);
        const int pad = 10, room = tile.w - 2 * pad;
        c.text(tile.x + pad, tile.y + pad, ellipsis(family, room), t.dim);
        const Font font = Canvas::text_width(version, Font::Big) <= room ? Font::Big : Font::Small;
        const int state_y = tile.bottom() - pad - 16, middle = (tile.y + pad + 5 + state_y) / 2;
        c.text(tile.x + pad, middle - (font == Font::Big ? 5 : 2), ellipsis(version, room, font), on_pc ? t.text : t.dim, font);

        const Rect state{tile.x + pad - 4, state_y, tile.w - 2 * pad + 8, 16};
        const int radius = std::min(state.h / 2, app.look.key());
        if (asking) {
            c.fill_round(state, alert, radius);
            c.text_center(state.cx(), state.y + 6, tr("apagar?", "delete?"), brand::cream);
        } else if (coming) {
            c.fill_round(state, t.panel_light, radius);
            const float k = store.progress;
            if (k > 0) c.fill_round({state.x, state.y, std::max(radius * 2, int(std::lround(k * float(state.w)))), state.h}, accent, radius);
            c.text_center(state.cx(), state.y + 6, k >= 0 ? std::to_string(int(k * 100)) + "%" : tr("abrindo...", "opening..."), k > 0.5f ? brand::ink : t.text);
        } else if (in_use) {
            c.fill_round(state, accent, radius);
            c.text_center(state.cx(), state.y + 6, tr("em uso", "in use"), brand::ink);
        } else if (on_pc) {
            c.text(tile.x + pad, state.y + 6, tr("instalado", "installed"), t.dim);
        } else {
            const std::string size = megabytes(store.releases[size_t(it.index)].size);
            c.mask(mask::arrow_down, 5, tile.x + pad, state.y + 5, accent);
            c.text(tile.x + pad + 9, state.y + 6, size, t.dim);
            if (it.index == 0) {
                const char* fresh = tr("nova", "new");
                const Rect tag{tile.right() - pad - Canvas::text_width(fresh) - 8 + 4, state.y + 2, Canvas::text_width(fresh) + 8, 12};
                c.fill_round(tag, accent, std::min(6, app.look.key()));
                c.text_center(tag.cx(), tag.y + 4, fresh, brand::ink);
            }
        }
    }
    draw_focus(app, c, {r.x + int(std::lround(focus_x_)), r.y + int(std::lround(focus_y_)) - moved, g.w, g.h}, app.look.panel(),
               0.35f + 0.65f * std::min(1.f, changed_ * 6));
    c.reset_clip();
}

}  // namespace catui
