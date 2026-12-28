// Store screen (app.store): a column of categories, and a grid with the items of the selected one
// next to the details of the focused item. Each category can show available or installed items. The
// games of the player's Steam (library/steam) are one of them, if the integration is on. A
// second page (Y) has the download queue and history. Opened from the settings.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <tuple>

#include "ui/entrance.hpp"
#include "ui/media_thing.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr int kCartW = 72, kCartH = 84, kName = 24, kState = 13, kGap = 10, kMinGap = 8;
constexpr Color kStoreColor = rgb(0xf08a24), kSteamColor = rgb(0x2a6f9e);
constexpr const char* kSteam = "steam";  // Its category and tab.
constexpr int kFieldH = 18;

// Uses the colors of our own systems, with a fallback list for consoles that aren't in the library
// yet.
Color console_color(const std::string& name) {
    auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
    };
    for (const System& s : systems())
        if (same(name, s.tag) || same(name, s.name)) return rgb(s.color);
    static const std::pair<const char*, uint32_t> more[] = {
        {"3DS", 0xce3b3b}, {"NDS", 0x8c8f98}, {"N64", 0x3f9b4b}, {"GameCube / Wii", 0x6a55c9}, {"Wii U", 0x1f9fd0}, {"Switch", 0xe23a3a},
        {"Switch 2", 0xc8325a}, {"PS1", 0x8a8f9c}, {"PS2", 0x2f4fb8}, {"PS3", 0x45505f}, {"PS4", 0x1f6fd1}, {"PSP", 0x4a4f63}, {"Dreamcast", 0xe8892a},
    };
    for (auto [n, c] : more)
        if (same(name, n)) return rgb(c);
    return rgb(0x7a7f8c);
}

std::string console_tag(const std::string& name) {
    for (const System& s : systems())
        if (name == s.name || name == s.tag) return s.tag;
    return name;
}

std::string megabytes(int64_t bytes) { return std::to_string((bytes + (1 << 19)) >> 20) + " MB"; }

// Cartridge label with a dithered gradient and a halftone corner, cached by size and color. cut:
// matches the cut corner of memory cards.
const Image& label(int w, int h, Color color, int radius, int cut = 0) {
    static std::map<std::vector<int>, Image> kept;
    const std::vector<int> key{w, h, int(color), radius, cut};
    auto [it, fresh] = kept.try_emplace(key);
    if (!fresh) return it->second;
    if (kept.size() > 64) kept.clear(), it = kept.try_emplace(key).first;
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const Color steps[] = {mix(color, brand::cream, 0.22f), mix(color, brand::cream, 0.08f), color, mix(color, brand::ink, 0.22f)};
    Image& out = it->second = Image(w, h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!in_round(x, y, w, h, radius) || (w - 1 - x) + y < cut) continue;
            const float t = float(y) / float(std::max(1, h - 1)) * 3;
            int step = std::min(3, int(t) + (t - std::floor(t) > (float(bayer[y & 3][x & 3]) + 0.5f) / 16 ? 1 : 0));
            Color c = steps[step];
            const float lit = 1 - std::hypot(float(w - x) / float(w), float(y) / float(h));
            if (lit > 0.35f && x % 5 == 1 && y % 5 == 1) c = mix(c, brand::cream, 0.25f);
            if (on_rim(x, y, w, h, radius) || (w - 1 - x) + y == cut) c = mix(color, brand::cream, 0.35f);
            out.at(x, y) = c;
        }
    return out;
}

Image larger(const Image& src, int k) {
    Image out(src.w * k, src.h * k);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) out.at(x, y) = src.at(x / k, y / k);
    return out;
}
Image shape_of(const Image& src, Color c) {
    Image out(src.w, src.h);
    for (size_t i = 0; i < src.px.size(); ++i) out.px[i] = src.px[i] >> 24 ? (c & 0xffffffu) | (src.px[i] & 0xff000000u) : 0;
    return out;
}

// Emulator icon with a soft shadow, using the largest integer scale that fits in w x h.
struct Mark {
    Image picture, shadow;
};
const Mark& mark_of(const std::string& id, int w, int h) {
    static std::map<std::tuple<std::string, int, int>, Mark> kept;
    auto [it, fresh] = kept.try_emplace({id, w, h});
    if (!fresh) return it->second;
    for (const Image* source : {&emulator_icon(id, IconCut::Big), &emulator_icon(id)}) {
        if (source->empty()) continue;
        const int k = std::min({2, w / source->w, h / source->h});
        if (k < 1) continue;
        it->second.picture = k == 1 ? *source : larger(*source, k), it->second.shadow = shape_of(it->second.picture, brand::ink);
        break;
    }
    return it->second;
}

// Category in the column. It can combine several catalog categories, like "cores" and "seamless".
// soon: nothing in the catalog yet.
struct Tab {
    std::vector<std::string> kinds;
    const char *pt, *en;
    const char* const* icon;
    const char *about_pt = nullptr, *about_en = nullptr;
    bool soon = false;
};
struct Kind {
    const char* id;
    const char *pt, *en;
};
constexpr Kind kKinds[] = {{"available", "disponíveis", "available"}, {"", "instalados", "installed"}};
constexpr int kTight = 200;  // Below this width there's only room for a single column.
constexpr int kSide = 144, kTabPitch = 22, kHead = 14, kFoot = 30, kDetail = 168;

constexpr const char* const kArrow[] = {"...###...", "...###...", ".#######.", "..#####..", "....#....", ".........", "........."};
constexpr const char* const kTray[] = {".........", ".........", ".........", ".........", "#.......#", "#.......#", "#########"};
constexpr const char* const kCheck[] = {".......##", "......##.", "##...##..", ".##.##...", "..###....", "...#.....", "........."};

class StoreScreen final : public Screen {
public:
    const char* name() const override { return "store"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }

    StoreScreen(App& app, const char* tab, const fs::path& game) {
        app.store.load(), list_steam(app);
        if (tab) tab_ = tab, moved_ = true;
        for (const SteamGame& g : app.steam.games())
            if (!game.empty() && g.state == SteamGame::Installed && game.generic_string().starts_with(g.root.generic_string() + "/"))
                kind_ = "", focus_id_ = std::string(kSteam) + ":" + std::to_string(g.id), on_tabs_ = false;
        if (app.visible) app.store.refresh();  // Tests have no network and use the cached catalog.
    }

    // Works like the settings: up and down select a category and right enters it.
    bool busy() const override { return asking_; }
    bool typing() const override { return search_.focused; }
    bool views() const override { return true; }

    void act(App& app, Act a) override {
        if (asking_) {
            if (a == Act::Ok) return asking_ = false, uninstall(app), app.mixer.sfx("back");
            if (a == Act::Back || a == Act::Menu) return asking_ = false, app.mixer.sfx("back");
            return;
        }
        if (search_.focused) {
            if (search_.act(app, a)) searched(app);
            return;
        }
        if (a == Act::Menu) return app.dock.open(app);
        if (a == Act::Edit) return downloads_ = !downloads_, row_ = 0, row_snap_ = true, changed_ = 0, page_t_ = 0, app.mixer.sfx("page");
        if (downloads_) return act_downloads(app, a);
        if (a == Act::Back && !on_tabs_) return on_tabs_ = true, changed_ = 0, app.mixer.sfx("back");
        if (a == Act::Back) return app.mixer.sfx("back"), app.show(make_settings(app, "system", "store"));
        const std::vector<Tab> tabs = tabs_of(app);
        const Tab& tab = tabs[size_t(tab_at(tabs))];
        if ((a == Act::PrevPage || a == Act::NextPage) && (!on_tabs_ || app.input.from_mouse())) {
            const std::vector<const Kind*> kinds = kinds_of(tab);
            if (kinds.size() < 2) return;
            const int to = std::clamp(kind_at(tab) + (a == Act::NextPage ? 1 : -1), 0, int(kinds.size()) - 1);
            if (to != kind_at(tab)) kind_ = kinds[size_t(to)]->id, moved_ = true, reset(), app.mixer.sfx("page");
            return;
        }
        const std::vector<const StoreItem*> all = items(app);
        if (is_steam(tab) && a == Act::Notices) return on_tabs_ = false, search_.focus(app);
        if (is_steam(tab) && a == Act::View) {
            if (kind_at(tab) == 0) return recent_ = !recent_, list_steam(app), reset(), app.mixer.sfx("page");
            if (!on_tabs_ && !all.empty()) ask_steam(app, "uninstall", *all[size_t(focused(all))]);
            return;
        }
        if (on_tabs_) {
            if (a == Act::Up || a == Act::Down) {
                const int to = std::clamp(tab_at(tabs) + (a == Act::Down ? 1 : -1), 0, int(tabs.size()) - 1);
                if (to != tab_at(tabs)) open_tab(tabs[size_t(to)]), app.mixer.sfx("nav");
            } else if ((a == Act::Right || a == Act::Ok) && (!all.empty() || !kinds_of(tab).empty())) {
                on_tabs_ = false, changed_ = 0, app.mixer.sfx("ok");
            } else if (a == Act::Ok && tab.soon) {
                app.alert(tr("em breve", "soon")), app.mixer.sfx("nav");
            } else if (a == Act::Ok && !app.store.busy() && !app.store.read) {
                app.store.refresh(), app.mixer.sfx("ok");
            }
            return;
        }
        if (all.empty()) {
            if (a == Act::Left) on_tabs_ = true, changed_ = 0, app.mixer.sfx("nav");
            return;
        }
        const int at = focused(all), n = int(all.size()), columns = columns_;
        if (a == Act::Left || a == Act::Right || a == Act::Up || a == Act::Down) {
            if (a == Act::Left && at % columns == 0) return on_tabs_ = true, changed_ = 0, app.mixer.sfx("nav");
            int to = at + (a == Act::Left ? -1 : a == Act::Right ? 1 : a == Act::Up ? -columns : columns);
            if (a == Act::Right && (at % columns == columns - 1 || at == n - 1)) to = at;
            if (a == Act::Down && to >= n) to = (at / columns + 1) * columns < n ? n - 1 : at;
            if (to < 0 || to >= n) to = at;
            if (to != at) app.mixer.sfx("nav"), changed_ = 0;
            focus_ = to, focus_id_ = all[size_t(to)]->id;
            return;
        }
        if (a == Act::Ok) press(app, *all[size_t(at)]);
    }

    void open_tab(const Tab& tab) { tab_ = tab.pt ? tab.pt : tab.kinds.front(), kind_ = "available", reset(); }

    // Ok on an item: cancels it if it's downloading, asks to uninstall it if it's up to date, or
    // installs it otherwise.
    void press(App& app, const StoreItem& it) {
        if (it.kind == StoreItem::Steam) return press_steam(app, it);
        Store& store = app.store;
        if (store.bringing() == it.id) {
            if (store.placing()) return app.alert(tr("já está instalando: um instante", "it is installing: a moment")), app.mixer.sfx("nav");
            return store.cancel(), app.mixer.sfx("back");
        }
        if (store.queued(it.id)) return store.dequeue(it.id), app.mixer.sfx("back");
        if (Store::included(it)) return app.mixer.sfx("back"), app.alert(it.title + tr(" já vem com o catui", " comes with catui"));
        if (store.on_disk(it) && !fresh(store, it)) return asking_ = true, asked_ = it.id, app.mixer.sfx("ok");
        const bool waits = store.busy() && !store.listing();
        store.install(it), app.mixer.sfx("ok");
        if (waits) app.alert(tr("na fila: ", "queued: ") + it.title);
    }

    void ask_steam(App& app, const char* what, const StoreItem& it) { app.ask_steam(what, steam_id(it), it.title); }
    void press_steam(App& app, const StoreItem& it) {
        const SteamGame* g = app.steam.find(steam_id(it));
        if (!g) return;
        if (g->state == SteamGame::Coming) return ask_steam(app, "downloads", it);
        if (g->state == SteamGame::Owned) return ask_steam(app, "install", it);
        // It can also be in the library because the player added it by hand.
        const std::string root = g->root.generic_string() + "/";
        for (const Game& game : app.library.games())
            if (game.steam == g->id || (game.pc() && game.path.generic_string().starts_with(root))) return Launching::go(app, &game);
        app.mixer.sfx("back"), app.alert(!g->opens() ? tr("o catui não achou o programa dele", "catui did not find its program") : tr("o catui ainda está lendo a steam", "catui is still reading steam"));
    }

    // Rows of the download page: current download, queue, updates and history.
    struct Line {
        const StoreItem* it;
        int part;  // 0 downloading, 1 queued, 2 update available, 3 history, 4 downloading by Steam
    };
    using Screen::lines;
    std::vector<Line> lines(const App& app) const {
        std::vector<Line> out;
        const Store& store = app.store;
        if (const StoreItem* coming = store.bringing().empty() ? nullptr : store.find(store.bringing())) out.push_back({coming, 0});
        for (const StoreItem& it : steam_coming_) out.push_back({&it, 4});
        for (const StoreItem& q : store.queue())
            if (const StoreItem* it = store.find(q.id)) out.push_back({it, 1});
        for (int part : {2, 3})
            for (const StoreItem& it : store.items)
                if (store.bringing() != it.id && !store.queued(it.id) && store.on_disk(it) &&
                    (part == 2 ? fresh(store, it) : !fresh(store, it) && !store.installed_version(it.id).empty() && !store.cleared(it.id)))
                    out.push_back({&it, part});
        return out;
    }
    void act_downloads(App& app, Act a) {
        const std::vector<Line> all = lines(app);
        if (a == Act::Back) return downloads_ = false, changed_ = 0, page_t_ = 0, app.mixer.sfx("back");
        if (a == Act::View && std::any_of(all.begin(), all.end(), [](const Line& l) { return l.part == 2; })) {
            for (const Line& l : all)
                if (l.part == 2) app.store.install(*l.it);
            return changed_ = 0, app.mixer.sfx("ok");
        }
        if (a == Act::Notices && std::any_of(all.begin(), all.end(), [](const Line& l) { return l.part == 3; }))
            return app.store.clear_history(), row_ = 0, row_snap_ = true, changed_ = 0, app.mixer.sfx("back");
        if (all.empty()) return;
        const int at = std::clamp(row_, 0, int(all.size()) - 1);
        if (a == Act::Up || a == Act::Down) {
            const int to = std::clamp(at + (a == Act::Down ? 1 : -1), 0, int(all.size()) - 1);
            if (to != at) row_ = to, changed_ = 0, app.mixer.sfx("nav");
            return;
        }
        if ((a == Act::PrevPage || a == Act::NextPage) && all[size_t(at)].part == 1) {
            const int way = a == Act::NextPage ? 1 : -1;
            if (app.store.move_in_queue(all[size_t(at)].it->id, way)) row_ = at + way, changed_ = 0, app.mixer.sfx("nav");
            else app.mixer.sfx("back");
            return;
        }
        if (a == Act::Ok) press(app, *all[size_t(at)].it);
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        if (steam_seen_ != app.steam.changes()) list_steam(app);
        if (search_.update(app, dt)) searched(app);
        ask_out_ = std::clamp(ask_out_ + float(dt) / (asking_ ? 0.26f : -0.18f), 0.f, 1.f);
        time_ += float(dt), changed_ += float(dt);
        for (auto it = things_.begin(); it != things_.end();) {
            it->second.thing.update(it->second.on, dt);
            it = time_ - it->second.seen > 4 ? things_.erase(it) : std::next(it);
        }
        if (!looked_ && app.store.read) {  // If there is an update, start on that item.
            looked_ = true;
            const auto it = std::find_if(app.store.items.begin(), app.store.items.end(), [&](const StoreItem& it) { return fresh(app.store, it); });
            if (!moved_ && it != app.store.items.end()) {
                for (const Tab& tab : tabs_of(app))
                    if (std::find(tab.kinds.begin(), tab.kinds.end(), it->category) != tab.kinds.end()) tab_ = tab.pt ? tab.pt : tab.kinds.front();
                kind_ = "available", reset(), focus_id_ = it->id;
            }
        }
        const std::vector<const StoreItem*> all = items(app);
        const int at = all.empty() ? 0 : focused(all), rows = (int(all.size()) + columns_ - 1) / columns_;
        const float x = float((at % columns_) * (kCartW + gap_)), y = float(at / columns_ * (kCartH + under_ + kGap));
        most_ = std::max(0, rows * (kCartH + under_ + kGap) - kGap - grid_h_);
        const float to = std::clamp(app.spots.leads() ? std::clamp(scroll_, y + float(kCartH + under_ + 4 - grid_h_), std::max(y, y + float(kCartH + under_ + 4 - grid_h_))) : y - float(grid_h_ - kCartH - under_) / 2, 0.f, float(most_));
        if (snap_) scroll_ = to, focus_x_ = x, focus_y_ = y, snap_ = false;
        row_scroll_ = follow(row_scroll_, row_to_, dt, 16);
        page_t_ += float(dt), landed_ += float(dt);
        turn_pages(float(dt));
        if (const std::string now = app.store.bringing(); now != coming_) {
            const StoreItem* was = coming_.empty() ? nullptr : app.store.find(coming_);
            if (was && app.store.on_disk(*was)) landed_ = 0;
            coming_ = now;
        }
        content_lit_ = follow(content_lit_, on_tabs_ ? kFaint : 1.f, dt, 14);
        scroll_ = follow(scroll_, to, dt, 16), focus_x_ = follow(focus_x_, x, dt, 22), focus_y_ = follow(focus_y_, y, dt, 22);
        const std::vector<Tab> tabs = tabs_of(app);
        tab_y_ = follow(tab_y_, float(tab_y(tabs, tab_at(tabs), app.canvas.w() < 480, pitch_)), dt, 22);
    }

    void draw(App& app, Canvas& c) override {
        draw_pattern(app, c);
        const int top = 58, bottom = c.h() - 12;
        entrance_.piece(c, {0, 0, c.w(), top - 4}, turn::player, [&](Canvas& on) { draw_top(app, on); });
        const bool narrow = c.w() < 480;
        const Rect column{16, top, narrow ? 34 : kSide, bottom - top};
        const Rect main{column.right() + 12, top, c.w() - 16 - column.right() - 12, bottom - top};
        entrance_.piece(c, column.grown(14), turn::panel, [&](Canvas& on) { draw_tabs(app, on, column, narrow); });
        entrance_.piece(c, main.grown(14), turn::clock, [&](Canvas& on) {
            draw_panel(app, on, main);
            const std::vector<Tab> tabs = tabs_of(app);
            const Tab& tab = tabs[size_t(tab_at(tabs))];
            const int high = hints_height(app), foot = main.bottom() - high;
            std::vector<Hint> buttons = hints(app);
            if (!search_.focused) add_menu_hint(app, buttons, main.w + 4);
            const Color line = mix(app.theme().panel, app.theme().text, 0.12f);
            on.fill({main.x + 8, foot - 1, main.w - 16, 1}, line);
            draw_hint_row(app, on, buttons, main.right() - hints_width(app, buttons), foot, high);
            const Rect body{main.x + 1, main.y + 1, main.w - 2, foot - 2 - main.y};
            // Page transition. Slightly faded while the column has the focus, like in the settings.
            const float lit = downloads_ ? 1.f : content_lit_;
            if (page_t_ < kPageTurn || lit < 0.999f) {
                const float k = std::min(1.f, page_t_ / kPageTurn);
                if (is_steam(tab) && !downloads_) {  // Its covers are fine pictures, which only a stretched layer keeps.
                    page_layer_.layer_of(on, body), draw_page(app, page_layer_, tab, body, line, narrow);
                    return on.stretch(page_layer_, body, 1, 1, 0, ease_out(std::min(1.f, k * 1.8f)) * lit);
                }
                page_layer_.resize(on.w(), on.h()), page_layer_.clear(0);
                draw_page(app, page_layer_, tab, body, line, narrow);
                const int dx = int(std::lround((1 - ease_back(k, app.look.bounce)) * 22 * (downloads_ ? 1 : -1)));
                const Rect was = on.clip();
                on.set_clip(intersect(body, was));
                on.blend(page_layer_.image(), dx, 0, ease_out(std::min(1.f, k * 1.8f)) * lit);
                on.set_clip(was);
                return;
            }
            draw_page(app, on, tab, body, line, narrow);
        });
        draw_asking(app, c);
        draw_opening(app, c, entrance_.time());
    }

private:
    void draw_page(App& app, Canvas& on, const Tab& tab, const Rect& body, Color line, bool narrow) {
            if (downloads_) return draw_downloads(app, on, body);
            if (tab.soon) return draw_soon(app, on, tab, body);
            if (is_steam(tab) && search_.on_screen(app)) return search_.draw_typing(app, on, body.grown(-8));
            const bool kinds = kinds_of(tab).size() > 1;
            int over = kinds ? draw_kinds(app, on, Rect{body.x, body.y + 7, body.w, 25}) + 14 : 0;
            const bool detail = !narrow && body.w >= kDetail + 3 * kCartW + 60 && !items(app).empty();
            under_ = detail ? kState : kName;
            if (is_steam(tab)) draw_search(app, on, {body.x + 11, body.y + over, body.w - 22 - (detail ? kDetail + 1 : 0), kFieldH}), over += kFieldH + 4;
            const Rect shelf{body.x, body.y + over, body.w - (detail ? kDetail + 1 : 0), body.h - over};
            if (detail) {
                on.fill({shelf.right(), shelf.y + 6, 1, shelf.h - 12}, line);
                is_steam(tab) ? draw_steam_detail(app, on, {shelf.right() + 1, shelf.y, kDetail, shelf.h}) : draw_detail(app, on, {shelf.right() + 1, shelf.y, kDetail, shelf.h});
            }
            const Rect area = shelf;
            draw_grid(app, on, Rect{area.x + 11, area.y + 6, area.w - 22, area.h - 12}, area);
    }

    // Categories in a fixed order, followed by unknown ones from the catalog, and then the ones
    // that are coming soon.
    std::vector<Tab> tabs_of(const App& app) const {
        auto has = [&](const std::string& kind) {
            return std::any_of(app.store.items.begin(), app.store.items.end(), [&](const StoreItem& it) { return it.category == kind; });
        };
        std::vector<Tab> out = {{{"cores", "seamless"}, "cores", "cores", mask::chip, "os emuladores dos seus jogos", "the emulators of your games"},
                                {{"tools"}, "ferramentas", "tools", mask::wrench, "o que o catui usa por dentro", "what catui uses inside"},
                                {{"demos"}, "demos", "demos", mask::pad, "jogos para provar antes de tudo", "games to try first"},
                                {{"saves"}, "saves", "saves", mask::save, "jogos salvos para começar de onde quiser", "saved games to start where you want"},
                                {{"wallpapers"}, "wallpapers", "wallpapers", mask::picture, "fundos para a sua home", "backgrounds for your home"},
                                {{"themes"}, "temas", "themes", mask::palette, "cores e jeitos do catui", "colours and looks of catui"},
                                {{"icons"}, "ícones", "icons", mask::icons, "os ícones dos sistemas", "the icons of the systems"},
                                {{"sounds"}, "sons", "sounds", mask::speaker, "os sons da interface", "the sounds of the interface"}};
        for (Tab& t : out) t.soon = std::none_of(t.kinds.begin(), t.kinds.end(), has) && t.kinds.front() != "cores";
        for (const StoreItem& it : app.store.items)
            if (std::none_of(out.begin(), out.end(), [&](const Tab& t) { return std::find(t.kinds.begin(), t.kinds.end(), it.category) != t.kinds.end(); }))
                out.push_back({{it.category}, nullptr, nullptr, mask::store});
        if (app.steam.state() == Steam::State::Ready) out.insert(out.begin() + 1, {{kSteam}, kSteam, kSteam, mask::pad});
        std::stable_partition(out.begin(), out.end(), [](const Tab& t) { return !t.soon; });
        return out;
    }
    static bool is_steam(const Tab& tab) { return tab.kinds.front() == kSteam; }
    static int64_t steam_id(const StoreItem& it) { return std::atoll(it.id.c_str() + std::string_view(kSteam).size() + 1); }

    // Makes the items of the games of Steam, those with the text of the search. Kept, since there can
    // be hundreds.
    void list_steam(App& app) {
        steam_seen_ = app.steam.changes();
        const std::string want = search_key(search_.query);
        for (auto& list : steam_) list.clear();
        steam_coming_.clear();
        std::vector<const SteamGame*> all;
        for (const SteamGame& g : app.steam.games()) all.push_back(&g);
        if (recent_) std::stable_sort(all.begin(), all.end(), [](const SteamGame* a, const SteamGame* b) { return a->played > b->played; });
        for (const SteamGame* g : all) {
            StoreItem it;
            it.kind = StoreItem::Steam, it.category = kSteam, it.id = std::string(kSteam) + ":" + std::to_string(g->id), it.title = g->name, it.size = g->size;
            if (g->state == SteamGame::Coming) steam_coming_.push_back(it);
            if (search_key(g->name).find(want) != std::string::npos) steam_[g->state == SteamGame::Installed].push_back(std::move(it));
        }
    }
    void searched(App& app) { list_steam(app), reset(); }

    void draw_search(App& app, Canvas& c, const Rect& r) {
        const std::vector<Tab> tabs = tabs_of(app);
        const bool sorts = kind_at(tabs[size_t(tab_at(tabs))]) == 0;
        const std::string order = recent_ ? tr("recentes", "recent") : "a - z";
        const int key = key_width(app, Act::Notices), view = key_width(app, Act::View), sort_w = sorts ? view + 5 + Canvas::text_width(tr("recentes", "recent")) : 0;
        const bool room = r.w - key - 5 - sort_w - 10 >= 90;
        const Rect field{r.x + key + 5, r.y, r.w - key - 5 - (sorts && room ? sort_w + 10 : 0), r.h};
        search_.draw(app, c, {r.x, r.y, key, r.h}, field, items(app).size(), Act::Notices);
        if (!sorts || !room) return;
        const int x = r.right() - sort_w;
        app.spots.button(c, {x, r.y, sort_w, r.h}, Act::View);
        draw_key(app, c, Act::View, x, r.y + (r.h - 13) / 2);
        c.text(x + view + 5, r.y + 7, order, app.theme().dim);
    }

    // The cover of a game of Steam, by a thread. Wide pictures are laid on a label, and so is the name
    // of a game without any.
    void draw_cover(App& app, Canvas& c, const StoreItem& it, const Rect& r, float zoom = 1, bool fine = true) {
        const SteamGame* g = app.steam.find(steam_id(it));
        const std::shared_ptr<const Image> picture = g && !g->cover.empty() ? app.art.image(g->cover) : nullptr;
        const int round = std::min(app.look.tile(), r.w / 6);
        const bool wide = !picture || picture->empty() || picture->w > picture->h;
        if (wide) c.blend(label(r.w, r.h, kSteamColor, round), r.x, r.y);
        if (!picture || picture->empty()) {
            if (g && g->cover.empty() && r.h >= 40) {
                const std::vector<std::string> lines = wrap(it.title, r.w - 6, Font::Thin);
                const int n = std::min(int(lines.size()), (r.h - 8) / 9);
                for (int i = 0; i < n; ++i) c.text_center(r.cx(), r.cy() - n * 9 / 2 + i * 9 + 2, ellipsis(lines[size_t(i)], r.w - 4, Font::Thin), brand::cream, Font::Thin);
            }
            return;
        }
        const int high = wide ? std::max(1, std::min(r.h, r.w * picture->h / picture->w)) : r.h;
        const Rect at{r.x, r.y + (r.h - high) / 2, r.w, high};
        if (small_covers_.size() > 96) small_covers_.clear();
        auto [small, fresh] = small_covers_.try_emplace(it.id + "/" + std::to_string(at.w) + "x" + std::to_string(at.h));
        if (fresh) small->second = cover_fit(*picture, at.w, at.h);
        if (fine) c.fine(picture, small->second, at, wide ? 0 : round, zoom, 0, 0);
        else c.picture(small->second, at, wide ? 0 : round, zoom, 0, 0);
    }

    void draw_steam_detail(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const std::vector<const StoreItem*> all = items(app);
        const StoreItem& it = *all[size_t(focused(all))];
        const SteamGame* g = app.steam.find(steam_id(it));
        if (!g) return;
        const int x = r.x + 12, w = r.w - 24, state_y = r.bottom() - 16, high = std::clamp(r.h - 82, 60, 132);
        const Rect cover{r.cx() - high / 3, r.y + 4, high * 2 / 3, high};
        draw_cover(app, c, it, cover);
        int y = cover.bottom() + 9;
        for (const std::string& line : wrap(it.title, w)) {
            if (y > cover.bottom() + 18) break;
            c.text(x, y, line, t.text), y += 9;
        }
        y += 2;
        std::string facts;
        if (g->size > 0) facts = megabytes(g->size);
        if (g->played > 0) {
            const int days = int(std::max<int64_t>(0, (int64_t(std::time(nullptr)) - g->played) / 86400));
            const std::string when = days < 1 ? tr("jogado hoje", "played today") : days < 60 ? tr("jogado há ", "played ") + std::to_string(days) + tr(days == 1 ? " dia" : " dias", days == 1 ? " day ago" : " days ago")
                                     : days < 730 ? tr("jogado há ", "played ") + std::to_string(days / 30) + tr(" meses", " months ago") : tr("jogado há ", "played ") + std::to_string(days / 365) + tr(" anos", " years ago");
            facts += (facts.empty() ? "" : "  //  ") + when;
        }
        for (const std::string& line : wrap(facts, w, Font::Thin))
            if (y + 7 < state_y) c.text(x, y, line, t.dim, Font::Thin), y += 9;
        if (g->state == SteamGame::Coming) return draw_steam_bar(app, c, {x, state_y + 1, w, 5}, *g);
        const bool there = g->state == SteamGame::Installed;
        c.text(x, state_y, there ? tr("instalado", "installed") : tr("pronto para baixar", "ready to download"), there ? app.look.accent : t.dim);
    }
    void draw_steam_bar(App& app, Canvas& c, const Rect& bar, const SteamGame& g) const {
        c.fill_round(bar, app.theme().panel_light, 2);
        if (g.progress > 0) c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(g.progress * float(bar.w)))), bar.h}, app.look.accent, 2);
        else draw_running(c, bar);
    }
    static int tab_y(const std::vector<Tab>& tabs, int i, bool narrow, int pitch) {
        const int head = narrow ? 4 : kHead;
        return head + i * pitch + (tabs[size_t(i)].soon && !tabs.front().soon ? head + 4 : 0);
    }
    static int pitch_in(const std::vector<Tab>& tabs, int column_h, bool narrow) {
        const int foot = kFoot + 6, heads = tab_y(tabs, int(tabs.size()) - 1, narrow, 0);
        return std::clamp((column_h - 16 - foot - heads + 3) / std::max(1, int(tabs.size())), kTabPitch, 40);
    }
    std::string tab_name(const Tab& t) const { return t.pt ? std::string(tr(t.pt, t.en)) : t.kinds.front(); }
    // Returns the first one if the selected category no longer exists.
    int tab_at(const std::vector<Tab>& tabs) const {
        for (int i = 0; i < int(tabs.size()); ++i)
            if ((tabs[size_t(i)].pt ? std::string(tabs[size_t(i)].pt) : tabs[size_t(i)].kinds.front()) == tab_) return i;
        return 0;
    }
    std::vector<const Kind*> kinds_of(const Tab& tab) const {
        std::vector<const Kind*> out;
        if (!tab.soon)
            for (const Kind& k : kKinds) out.push_back(&k);
        return out;
    }
    int kind_at(const Tab& tab) const {
        const std::vector<const Kind*> kinds = kinds_of(tab);
        for (int i = 0; i < int(kinds.size()); ++i)
            if (kind_ == kinds[size_t(i)]->id) return i;
        return 0;
    }
    void reset() { focus_ = 0, focus_id_.clear(), snap_ = true, changed_ = 0; }

    void uninstall(App& app) {
        const auto found = std::find_if(app.store.items.begin(), app.store.items.end(), [&](const StoreItem& it) { return it.id == asked_; });
        if (found == app.store.items.end()) return;
        const StoreItem& it = *found;
        const bool done = app.store.remove(it);
        if (it.kind == StoreItem::Core) {
            const std::string id = it.file.substr(0, it.file.size() - std::string(core_suffix()).size());
            auto& cores = app.settings.cores;
            cores.erase(std::remove_if(cores.begin(), cores.end(), [&](const Core& c) { return c.id == id; }), cores.end());
            app.settings.save();
        }
        app.rescan();
        app.alert(done ? tr("desinstalado: ", "uninstalled: ") + it.title : tr("não deu pra desinstalar", "could not uninstall"));
    }
    std::vector<const StoreItem*> items(const App& app) const {
        const std::vector<Tab> tabs = tabs_of(app);
        const Tab& tab = tabs[size_t(tab_at(tabs))];
        std::vector<const StoreItem*> out;
        if (tab.soon) return out;
        const std::vector<const Kind*> kinds = kinds_of(tab);
        const bool installed = kinds[size_t(kind_at(tab))]->id[0] == 0;
        if (is_steam(tab)) {
            for (const StoreItem& it : steam_[installed]) out.push_back(&it);
            return out;
        }
        // Items with an update are listed as available until they are updated.
        for (const StoreItem& it : app.store.items)
            if (std::find(tab.kinds.begin(), tab.kinds.end(), it.category) != tab.kinds.end() &&
                (app.store.on_disk(it) && !fresh(app.store, it)) == installed)
                out.push_back(&it);
        return out;
    }
    int focused(const std::vector<const StoreItem*>& all) const {
        for (int i = 0; i < int(all.size()); ++i)
            if (all[size_t(i)]->id == focus_id_) return i;
        return std::clamp(focus_, 0, int(all.size()) - 1);
    }
    // Installed, but the store has a different version.
    static bool fresh(const Store& store, const StoreItem& it) {
        const std::string have = store.installed_version(it.id);
        return !have.empty() && have != it.sha256;
    }

    std::vector<Hint> ok_of(const App& app, const StoreItem& it) const {
        if (it.kind == StoreItem::Steam) {
            const SteamGame* g = app.steam.find(steam_id(it));
            return {{Act::Ok, !g || g->state == SteamGame::Owned ? tr("baixar", "download") : g->state == SteamGame::Coming ? tr("ver na steam", "see on steam") : tr("jogar", "play")}};
        }
        const Store& store = app.store;
        if (store.bringing() == it.id) return {{Act::Ok, tr("cancelar", "cancel")}};
        if (store.queued(it.id)) return {{Act::Ok, tr("tirar da fila", "unqueue")}};
        if (Store::included(it)) return {};
        if (!store.on_disk(it)) return {{Act::Ok, store.busy() && !store.listing() ? tr("pôr na fila", "queue") : tr("baixar", "download")}};
        if (fresh(store, it)) return {{Act::Ok, tr("atualizar", "update")}};
        return {{Act::Ok, tr("desinstalar", "uninstall")}};
    }
    std::vector<Hint> hints(App& app) const {
        std::vector<Hint> out;
        if (search_.focused) return search_.hints(app);
        if (downloads_) {
            const std::vector<Line> all = lines(app);
            const int at = all.empty() ? -1 : std::clamp(row_, 0, int(all.size()) - 1);
            if (at >= 0) out = ok_of(app, *all[size_t(at)].it);
            if (at >= 0 && all[size_t(at)].part == 1 && app.store.queue().size() > 1)
                out.push_back({Act::PrevPage, tr("subir", "up")}), out.push_back({Act::NextPage, tr("descer", "down")});
            if (std::any_of(all.begin(), all.end(), [](const Line& l) { return l.part == 2; })) out.push_back({Act::View, tr("atualizar tudo", "update all")});
            if (std::any_of(all.begin(), all.end(), [](const Line& l) { return l.part == 3; })) out.push_back({Act::Notices, tr("limpar histórico", "clear history")});
            out.push_back({Act::Back, tr("voltar", "back")});
            return out;
        }
        const std::vector<const StoreItem*> all = items(app);
        const std::vector<Tab> tabs = tabs_of(app);
        const Tab& tab = tabs[size_t(tab_at(tabs))];
        const bool steam = is_steam(tab);
        if (on_tabs_ || all.empty()) {
            if (!all.empty()) out.push_back({Act::Ok, tr("entrar", "enter")});
            else if (!steam && !app.store.busy() && !app.store.read) out.push_back({Act::Ok, tr("tentar de novo", "try again")});
        } else out = ok_of(app, *all[size_t(focused(all))]);
        if (steam && kind_at(tab) == 1 && !on_tabs_ && !all.empty()) out.push_back({Act::View, tr("desinstalar", "uninstall")});
        out.push_back({Act::Edit, "downloads"}), out.push_back({Act::Back, tr("voltar", "back")});
        return out;
    }

    void draw_top(App& app, Canvas& c) {
        const Theme& t = app.theme();
        const int up = app.player_bubble.above();
        draw_place_icon(app, c, {16, 12 - up, 34, 34}, kStoreColor, icon::bag);
        const char* about = tr("cores, temas e mais para o catui", "cores, themes and more for catui");
        const bool told = 60 + Canvas::text_width(about) <= clock_rect(app, c.w() - 16).x - 8;
        const bool big = 60 + Canvas::text_width(tr("loja", "store"), Font::Big) <= clock_rect(app, c.w() - 16).x - 8;
        c.text(60, (told ? 17 : big ? 24 : 26) - up, tr("loja", "store"), t.text, big ? Font::Big : Font::Small);
        if (told) c.text(60, 33 - up, about, t.dim);
        draw_clock(app, c, c.w() - 16);
    }

    void draw_tabs(App& app, Canvas& c, const Rect& r, bool narrow) {
        const Theme& t = app.theme();
        const std::vector<Tab> tabs = tabs_of(app);
        const int chosen = tab_at(tabs), inset = narrow ? 4 : 8;
        pitch_ = pitch_in(tabs, r.h, narrow);
        const int high = pitch_ - 3;
        draw_panel(app, c, r);
        for (int i = 0; i < int(tabs.size()); ++i) {
            const Tab& tab = tabs[size_t(i)];
            const Rect b{r.x + inset, r.y + inset + tab_y(tabs, i, narrow, pitch_), r.w - 2 * inset, high};
            if (b.bottom() > r.bottom() - inset) break;
            const bool under = app.spots.add(c, b.grown(1), nullptr, [this, tab, i](App& app) {
                if (downloads_ || i != tab_at(tabs_of(app))) open_tab(tab), page_t_ = 0;
                downloads_ = false, on_tabs_ = items(app).empty(), app.mixer.sfx("ok");
            });
            if (!narrow && (i == 0 || tab.soon != tabs[size_t(i - 1)].soon))
                c.text(b.x + 2, b.y - kHead + 4, tab.soon ? tr("em breve", "soon") : tr("na loja", "in the store"), tab.soon ? mix(kStoreColor, t.dim, 0.3f) : t.dim, Font::Thin);
            if (i == chosen || under) c.fill_round(b, mix(t.panel_light, t.panel, i == chosen ? 0.35f : 0.6f), app.look.panel());
            const int icon_x = narrow ? b.cx() - 4 : b.x + 7, icon_y = b.y + (b.h - 7) / 2;
            if (i == chosen) draw_accent(app, c, picture_of(tab.icon), icon_x, icon_y);
            else c.mask(tab.icon, 7, icon_x, icon_y, tab.soon ? mix(t.dim, t.panel, 0.35f) : t.dim);
            if (narrow) continue;
            int right = b.right() - 7;
            if (!tab.soon) {
                int bring = 0, newer = 0;
                for (const StoreItem& it : app.store.items)
                    if (std::find(tab.kinds.begin(), tab.kinds.end(), it.category) != tab.kinds.end())
                        bring += !app.store.on_disk(it), newer += fresh(app.store, it);
                if (is_steam(tab)) bring = int(app.steam.games().size()) - app.steam.installed();
                if (const std::string n = std::to_string(newer ? newer : bring); bring || newer) {
                    c.text(right - Canvas::text_width(n), b.y + (b.h - 5) / 2, n, newer ? kStoreColor : t.dim);
                    right -= Canvas::text_width(n) + 6;
                }
            }
            const Color ink = downloads_ ? t.dim : i == chosen ? t.text : tab.soon ? mix(t.dim, t.panel, 0.2f) : mix(t.text, t.dim, 0.35f);
            c.text(b.x + 21, b.y + (b.h - 5) / 2, ellipsis(tab_name(tab), right - b.x - 21), ink);
        }
        if (on_tabs_ && !downloads_)
            draw_focus(app, c, {r.x + inset, r.y + inset + int(std::lround(tab_y_)), r.w - 2 * inset, high}, app.look.panel(),
                       0.35f + 0.65f * std::min(1.f, changed_ * 6));
        const Rect pages{r.x + inset, r.bottom() - inset - kFoot, r.w - 2 * inset, kFoot};
        draw_pages(app, c, narrow ? Rect{r.x + 1, pages.y + 3, r.w - 2, kFoot} : pages, r.y + inset + tab_y(tabs, int(tabs.size()) - 1, narrow, pitch_) + high + 6, narrow);
    }

    void turn_pages(float dt) {
        const float to = downloads_ ? 1.f : 0.f;
        if (still()) return void(pages_k_ = to), void(pages_v_ = 0);
        for (float left = std::min(dt, 0.1f); left > 0; left -= 1 / 120.f) {
            const float step = std::min(left, 1 / 120.f);
            pages_v_ += ((to - pages_k_) * 320 - pages_v_ * 20) * step, pages_k_ += pages_v_ * step;
        }
    }

    void draw_pages(App& app, Canvas& c, const Rect& r, int above, bool narrow) {
        if (r.y < above) return;
        constexpr int kSmall = 31, kBetween = 3;
        const Store& store = app.store;
        int newer = 0, bring = 0;
        for (const StoreItem& it : store.items) newer += store.on_disk(it) && fresh(store, it), bring += !store.on_disk(it);
        if (narrow) return draw_page_card(app, c, r, !downloads_, 0, "", !downloads_ && coming_.empty() ? newer : 0);
        const float k = std::clamp(pages_k_, -0.03f, 1.03f);
        const int spare = r.w - 2 * kSmall - kBetween, first = kSmall + int(std::lround((1 - k) * float(spare)));
        std::string shelves = std::to_string(bring) + tr(bring == 1 ? " item" : " itens", bring == 1 ? " item" : " items");
        if (!store.read) shelves = store.listing() ? tr("abrindo...", "opening...") : tr("sem conexão", "offline");
        std::string loads = tr("tudo em dia", "up to date");
        if (!coming_.empty()) {
            loads = store.placing() ? tr("instalando", "installing") : std::to_string(int(std::max(0.f, store.progress) * 100)) + "%";
            if (!store.queue().empty()) loads += "  +" + std::to_string(store.queue().size());
        } else if (landed_ < 2.4f) loads = tr("pronto!", "done!");
        else if (!steam_coming_.empty()) loads = "steam" + steam_percent(app, steam_coming_.front());
        else if (newer) loads = std::to_string(newer) + tr(newer == 1 ? " nova" : " novas", " new");
        draw_page_card(app, c, {r.x, r.y, first, r.h}, false, 1 - k, shelves, 0);
        draw_page_card(app, c, {r.x + first + kBetween, r.y, r.w - first - kBetween, r.h}, true, k, loads, coming_.empty() ? newer : 0);
    }

    void draw_page_card(App& app, Canvas& c, const Rect& r, bool downloads, float open, const std::string& now, int badge) {
        const Theme& t = app.theme();
        const Color color = downloads ? app.look.accent : kStoreColor;
        const bool on = downloads == downloads_, coming = downloads && !coming_.empty(), landed = downloads && landed_ < 2.4f;
        const float lit = std::clamp(open, 0.f, 1.f);
        const int round = std::max(0, app.look.panel() - 1);
        const bool under = !on && app.spots.button(c, r, Act::Edit);
        draw_panel(app, c, r);
        const Rect in = r.grown(-1), was = c.clip();
        c.fill_round(in, see_through(color, 0.05f + 0.15f * lit + (under ? 0.1f : 0.f)), round);
        // While verifying the file there is no exact progress, so show it as complete.
        if (coming) {
            const int far = app.store.placing() ? in.w : int(std::lround(std::clamp(app.store.progress, 0.f, 1.f) * float(in.w)));
            const Rect there{in.x, in.y, far, in.h};
            c.set_clip(intersect(was, there));
            c.fill_round(in, see_through(color, 0.3f), round);
            if (!still()) c.fill({in.x + int(std::fmod(time_ * 0.7f, 1.f) * float(in.w + 14)) - 14, in.y, 14, in.h}, see_through(brand::cream, 0.12f));
            if (far > 2 && far < in.w) c.fill({there.right() - 1, in.y, 1, in.h}, mix(color, brand::cream, 0.5f));
        }
        c.set_clip(intersect(was, in));
        if (landed && landed_ < 0.4f) c.fill_round(in, see_through(brand::cream, 0.5f * (1 - landed_ / 0.4f)), round);
        const float since = landed && landed_ < 0.5f ? landed_ : on ? page_t_ : 1.f;
        const int hop = still() ? 0 : int(std::lround(std::sin(3.1415927f * std::min(1.f, since / 0.24f)) * 4));
        const int times = lit > 0.5f ? 2 : 1, cx = r.x + 8 + int(std::lround(lit * 6)), cy = r.cy() - hop;
        const Color ink = mix(mix(color, t.dim, 0.5f), color, lit);
        if (!downloads) draw_mask(c, mask::store, cx, cy, times, ink);
        else if (landed) draw_mask(c, kCheck, cx, cy, times, ink);
        else {
            draw_mask(c, kTray, cx, cy, times, ink);
            const int high = 7 * times, fall = coming && !still() ? int(std::fmod(time_ * 1.6f, 1.f) * float(2 * high)) - high : 0;
            const Rect inside = c.clip();
            c.set_clip(intersect(inside, {cx - 9, cy - high / 2 - 1, 20, 6 * times}));
            draw_mask(c, kArrow, cx, cy + fall, times, ink);
            c.set_clip(inside);
        }
        if (lit > 0.35f) {
            const float seen = (lit - 0.35f) / 0.65f;
            const int x = r.x + 27, up = int(std::lround((1 - seen) * 6)), room = r.right() - 3 - x;
            c.text(x, r.cy() - 8 + up, downloads ? "downloads" : tr("loja", "store"), see_through(t.text, seen));
            c.text(x, r.cy() + 3 + up, lit > 0.95f ? ellipsis(now, room, Font::Thin) : now, see_through(badge ? kStoreColor : coming || landed ? mix(color, t.text, 0.3f) : t.dim, seen), Font::Thin);
        } else
            draw_key(app, c, Act::Edit, std::max(r.x + 15, r.right() - 3 - key_width(app, Act::Edit)), r.cy() - 6 + int(std::lround(lit / 0.35f * 22)));
        c.set_clip(was);
        if (badge && lit < 0.35f) {
            const std::string n = std::to_string(badge);
            const int w = Canvas::text_width(n) + 7;
            const float beat = std::fmod(time_, 3.2f);
            const int jump = !still() && beat < 0.3f ? int(std::lround(std::sin(beat / 0.3f * 3.1415927f) * 2)) : 0;
            const Rect b{r.right() - w + 2, r.y - 4 - jump, w, 10};
            c.fill_round(b, kStoreColor, 5);
            c.text(b.x + 4, b.y + 3, n, brand::ink);
        }
    }

    static std::string steam_percent(const App& app, const StoreItem& it) {
        const SteamGame* g = app.steam.find(steam_id(it));
        return g && g->progress > 0 ? " " + std::to_string(int(g->progress * 100)) + "%" : "...";
    }

    static void draw_capsule(const StoreItem& it, Canvas& c, const Rect& r) {
        c.blend(label(r.w, r.h, console_color(it.system), 3), r.x, r.y);
        if (const Mark& m = mark_of(it.mark, r.w - 6, r.h - 6); !m.picture.empty()) {
            const int x = r.cx() - m.picture.w / 2, y = r.cy() - m.picture.h / 2;
            c.blend(m.shadow, x + 1, y + 1, 0.35f);
            c.blend(m.picture, x, y);
        }
    }

    static std::string rate(float bytes) {
        char text[24];
        if (bytes < 1024 * 1024) std::snprintf(text, sizeof text, "%d KB/s", int(bytes / 1024));
        else std::snprintf(text, sizeof text, "%.1f MB/s", double(bytes) / (1024 * 1024));
        return text;
    }

    static std::string time_left(const Store& store, float bytes) {
        if (store.placing()) return tr("quase lá", "almost there");
        if (store.speed <= 1) return tr("calculando...", "estimating...");
        const int seconds = int(bytes / store.speed);
        char text[48];
        std::snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
        return tr("faltam ", "") + std::string(text) + tr("", " remaining");
    }
    void draw_running(Canvas& c, const Rect& bar) const {
        const int w = bar.w / 4, run = int(std::fmod(time_ * 1.4f, 1.f) * float(bar.w + w)) - w;
        const Rect lit = intersect({bar.x + run, bar.y, w, bar.h}, bar);
        if (lit.w > 0) c.fill_round(lit, kStoreColor, 2);
    }

    void draw_coming(App& app, Canvas& c, const StoreItem& it, const Rect& r) {
        const Theme& t = app.theme();
        const Store& store = app.store;
        const bool placing = store.placing();
        if (r.w < kTight) {
            const int x = r.x + 9, w = r.w - 18;
            c.text(x, r.y + 9, placing ? tr("instalando", "installing") : tr("baixando", "downloading"), app.look.accent, Font::Thin);
            c.text(x, r.y + 19, ellipsis(it.title, w), t.text);
            const Rect bar{x, r.y + 30, w, 4};
            c.fill_round(bar, t.panel_light, 2);
            if (placing) draw_running(c, bar);
            else if (store.progress > 0) c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(store.progress * float(bar.w)))), bar.h}, app.look.accent, 2);
            const std::string much = megabytes(placing ? it.size : std::min(store.received, it.size)) + " / " + megabytes(it.size);
            c.text(x, r.y + 40, ellipsis(much, w, Font::Thin), t.text, Font::Thin);
            c.text(x, r.y + 50, ellipsis(time_left(store, float(std::max<int64_t>(0, it.size - store.received))), w, Font::Thin), t.dim, Font::Thin);
            const std::string after = std::to_string(store.queue().size()) + tr(" na fila", " queued");
            if (const std::string last = !store.queue().empty() ? after : placing ? "" : rate(store.speed); !last.empty()) c.text(x, r.y + 60, ellipsis(last, w, Font::Thin), t.dim, Font::Thin);
            return;
        }
        const Rect card{r.x + 10, r.y + (r.h - 64) / 2, 54, 64};
        draw_card(app, c, it, card, true);
        const int x = card.right() + 14, right = r.right() - 12;
        // Current speed, peak speed and remaining size.
        const float left_bytes = float(std::max<int64_t>(0, it.size - store.received));
        const std::string stats[3][2] = {{tr("rede", "network"), placing ? "-" : rate(store.speed)},
                                         {tr("pico", "peak"), rate(store.peak)},
                                         {tr("falta", "left"), placing ? "0 MB" : megabytes(int64_t(left_bytes))}};
        constexpr int kStat = 62;
        const int stats_x = right - 3 * kStat + 8;
        for (int i = 0; i < 3; ++i) {
            const int sx = stats_x + i * kStat;
            for (int b = 0; b < 3; ++b) c.fill({sx + b * 2, r.y + 14 - (b + 1) * 2 + 2, 1, (b + 1) * 2}, i == 2 ? kStoreColor : app.look.accent);
            c.text(sx + 9, r.y + 10, stats[i][0], t.dim, Font::Thin);
            c.text(sx, r.y + 19, stats[i][1], t.text);
        }
        const int room = stats_x - 10 - x;
        c.text(x, r.y + 10, placing ? tr("instalando", "installing") : tr("baixando", "downloading"), app.look.accent, Font::Thin);
        const bool big = Canvas::text_width(it.title, Font::Big) <= room;
        c.text(x, r.y + 19, big ? it.title : ellipsis(it.title, room), t.text, big ? Font::Big : Font::Small);
        const float k = placing ? 1.f : std::max(0.f, store.progress);
        int y = r.y + 40;
        const std::string amount = megabytes(placing ? it.size : std::min(store.received, it.size)) + " / " + megabytes(it.size);
        c.text(x, y, tr("baixando dados", "downloading data"), placing ? t.dim : t.text);
        c.text(right - 8 - Canvas::text_width(amount), y, amount, t.text);
        c.mask(mask::arrow_down, 5, right - 5, y, placing ? t.dim : app.look.accent);
        Rect bar{x, y + 9, right - x, 4};
        c.fill_round(bar, t.panel_light, 2);
        if (k > 0) c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(k * float(bar.w)))), bar.h}, placing ? mix(app.look.accent, t.dim, 0.4f) : app.look.accent, 2);
        y += 20;
        c.text(x, y, tr("conferindo e instalando", "checking and installing"), placing ? t.text : t.dim);
        const std::string phase = placing ? "..." : tr("depois", "next");
        c.text(right - Canvas::text_width(phase), y, phase, t.dim);
        bar = {x, y + 9, right - x, 4};
        c.fill_round(bar, t.panel_light, 2);
        if (placing) draw_running(c, bar);
        y += 21;
        c.text(x, y, time_left(store, left_bytes), t.dim, Font::Thin);
        if (!store.queue().empty()) {
            int64_t bytes = 0;
            for (const StoreItem& q : store.queue()) bytes += q.size;
            const std::string after = std::to_string(store.queue().size()) + tr(" na fila  //  ", " queued  //  ") + megabytes(bytes);
            c.text(right - Canvas::text_width(after, Font::Thin), y, after, t.dim, Font::Thin);
        }
    }

    void draw_downloads(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const std::vector<Line> all = lines(app);
        const int at = all.empty() ? -1 : std::clamp(row_, 0, int(all.size()) - 1);
        const StoreItem* coming = !all.empty() && all.front().part == 0 ? all.front().it : nullptr;
        const bool tight = r.w - 24 < kTight;
        const Rect now{r.x + (tight ? 6 : 12), r.y + (tight ? 6 : 10), r.w - (tight ? 12 : 24), coming ? (tight ? 76 : 92) : tight ? 86 : 52};
        if (coming) app.spots.pick(c, now, row_, 0, [this](App&) { changed_ = 0; });
        draw_panel(app, c, now);
        if (coming) draw_coming(app, c, *coming, now);
        else {
            int newer = 0;
            for (const Line& l : all) newer += l.part == 2;
            const Color color = newer ? kStoreColor : app.look.accent;
            const Rect plate{tight ? now.cx() - 17 : now.x + 9, tight ? now.y + 9 : now.cy() - 17, 34, 34};
            const int lift = still() ? 0 : int(std::lround(std::sin(time_ * 1.8f)));
            c.fill_round(plate, mix(t.panel, color, 0.2f), app.look.dock_icon(34));
            if (newer) draw_mask(c, kTray, plate.cx(), plate.cy() + lift, 2, color), draw_mask(c, kArrow, plate.cx(), plate.cy() + lift, 2, color);
            else draw_mask(c, kCheck, plate.cx(), plate.cy() + 1 + lift, 2, color);
            const int x = plate.right() + 12;
            const std::string news = newer ? std::to_string(newer) + tr(newer == 1 ? " nova versão" : " novas versões", newer == 1 ? " new version" : " new versions") : tr("tudo em dia", "all up to date");
            const char* const quiet = steam_coming_.empty() ? tr("nada baixando agora", "nothing downloading now") : tr("a steam está baixando", "steam is downloading");
            if (tight) centered(c, now, centered(c, now, plate.bottom() + 8, news.c_str(), t.text) + 1, quiet, t.dim, Font::Thin);
            else c.text(x, now.cy() - 9, news, t.text), c.text(x, now.cy() + 4, quiet, t.dim, Font::Thin);
        }
        const Rect list{r.x + 1, now.bottom() + 6, r.w - 2, r.bottom() - now.bottom() - 6};
        constexpr int kRow = 34, kTitle = 20;
        std::vector<int> ys(all.size(), 0);
        int y = 4, last = -1;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].part == 0) continue;
            if (all[i].part != last) y += kTitle, last = all[i].part;
            ys[i] = y, y += kRow;
        }
        const int height = y + 4;
        if (at >= 0 && all[size_t(at)].part != 0) {
            const float y = float(ys[size_t(at)]), least = y + float(kRow - list.h);
            row_to_ = std::clamp(app.spots.leads() ? std::clamp(row_scroll_, least, std::max(least, y)) : y - float(list.h - kRow) / 2, 0.f, float(std::max(0, height - list.h)));
        }
        if (row_snap_) row_scroll_ = row_to_, row_snap_ = false;
        const int moved = int(std::lround(row_scroll_));
        const Rect was = c.clip();
        c.set_clip(intersect(list, was));
        last = -1;
        int place = 0;
        for (size_t i = 0; i < all.size(); ++i) {
            const Line& l = all[i];
            if (l.part == 0) continue;
            const int top = list.y + ys[i] - moved;
            if (l.part != last) {
                last = l.part;
                int n = 0;
                for (const Line& o : all) n += o.part == l.part;
                const std::string title = l.part == 1 ? tr("na fila", "queued") : l.part == 4 ? tr("pela steam", "by steam") : l.part == 2 ? tr("atualizações", "updates") : tr("concluídos", "completed");
                const std::string count = "(" + std::to_string(n) + ")";
                const int ty = top - kTitle + 6, tx = list.x + 12;
                c.text(tx, ty, title, l.part == 1 || l.part == 4 ? app.look.accent : l.part == 2 ? kStoreColor : t.text);
                c.text(tx + Canvas::text_width(title) + 5, ty, count, t.dim);
                const int lx = tx + Canvas::text_width(title) + 5 + Canvas::text_width(count) + 8;
                c.fill({lx, ty + 2, list.right() - 12 - lx, 1}, mix(t.panel, t.text, 0.12f));
            }
            const Rect row{list.x + (tight ? 5 : 10), top, list.w - (tight ? 10 : 20), kRow - 4};
            app.spots.pick(c, row, row_, int(i), [this](App&) { changed_ = 0; });
            if (int(i) == at) c.fill_round(row, mix(t.panel_light, t.panel, 0.35f), app.look.panel());
            int x = row.x + 4;
            if (l.part == 1) {
                const std::string n = std::to_string(++place);
                c.circle(x + 7, row.cy(), 7, mix(t.panel, app.look.accent, 0.3f));
                c.text(x + 7 - Canvas::text_width(n) / 2, row.cy() - 2, n, t.text);
                x += 18;
            }
            if (l.part == 4) draw_cover(app, c, *l.it, {x + (tight ? 4 : 12), row.y + 3, 16, row.h - 6}, 1, false);
            else draw_capsule(*l.it, c, {x, row.y + 3, tight ? 24 : 40, row.h - 6});
            x += tight ? 30 : 50;
            const int room = row.right() - (tight ? 5 : 10) - x;
            c.text(x, row.y + 8, ellipsis(l.it->title, tight ? room : room - 60), int(i) == at ? t.text : mix(t.text, t.dim, 0.3f));
            // Show it only next to items that don't already mention it.
            const std::string sub = l.part == 4 ? (l.it->size ? megabytes(l.it->size) + "  //  " : "") + tr("baixando", "downloading") + steam_percent(app, *l.it) : megabytes(l.it->size) + (tight ? "" : l.part == 1 ? tr("  //  esperando", "  //  waiting") : l.part == 2 ? tr("  //  nova versão", "  //  new version") : "");
            c.text(x, row.y + 18, sub, l.part == 2 ? kStoreColor : t.dim, Font::Thin);
            const std::string tag = console_tag(l.it->system);
            if (!tag.empty() && !tight) draw_tag(c, row.right() - 8 - tag_width(tag), row.y + (row.h - 9) / 2, tag, mix(console_color(l.it->system), brand::ink, 0.2f));
            if (int(i) == at) draw_focus(app, c, row, app.look.panel(), 0.35f + 0.65f * std::min(1.f, changed_ * 6));
        }
        c.set_clip(was);
        if (at == 0 && coming) draw_focus(app, c, now, app.look.panel(), 0.35f + 0.65f * std::min(1.f, changed_ * 6));
        if (all.empty())
        {
            const Color quiet = mix(t.dim, t.panel, 0.4f);
            const int y = list.cy() - 6;
            draw_mask(c, kTray, list.cx(), y - 18, 4, quiet), draw_mask(c, kArrow, list.cx(), y - 18, 4, quiet);
            const int under = centered(c, list, y + 6, tr("nenhum download recente", "no recent downloads"), t.dim) + 3;
            centered(c, list, under, tr("o que você baixar aparece aqui", "what you download shows here"), quiet, Font::Thin);
        }
    }

    void draw_detail(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const std::vector<const StoreItem*> all = items(app);
        if (all.empty()) return;
        const StoreItem& it = *all[size_t(focused(all))];
        const Store& store = app.store;
        const int x = r.x + 12, w = r.w - 24;
        constexpr int kBigW = 84, kBigH = 98;
        const Rect cart{r.x + (r.w - kBigW) / 2, r.y + 8, kBigW, kBigH};
        draw_card(app, c, it, cart, true, false);
        int y = cart.bottom() + 10;
        const bool big = Canvas::text_width(it.title, Font::Big) <= w;
        // Reserve the same height for both font sizes, so the layout doesn't change between items.
        c.text(x, big ? y : y + 2, big ? it.title : ellipsis(it.title, w), t.text, big ? Font::Big : Font::Small);
        y += 15;
        int chip = x;
        auto tag = [&](const std::string& text, Color color) {
            if (text.empty() || chip + tag_width(text) > x + w) return;
            chip += draw_tag(c, chip, y, text, color) + 3;
        };
        tag(console_tag(it.system), mix(console_color(it.system), brand::ink, 0.2f));
        tag(it.kind == StoreItem::Core ? "libretro" : it.kind == StoreItem::Seamless ? "seamless" : tr("ferramenta", "tool"), mix(t.panel_light, t.text, 0.25f));
        if (it.achievements) tag(tr("conquistas", "achievements"), rgb(0xd9a425));
        y += 14;
        std::string facts = it.author.empty() ? "" : tr("por ", "by ") + it.author;
        if (it.size > 0) facts += (facts.empty() ? "" : "  //  ") + megabytes(it.size);
        if (!facts.empty()) c.text(x, y, ellipsis(facts, w), t.dim, Font::Thin), y += 11;
        const bool coming = store.bringing() == it.id, there = store.on_disk(it), newer = there && fresh(store, it);
        const int state_y = r.bottom() - 16;
        for (const std::string& line : wrap(it.description, w, Font::Thin)) {
            if (y + 9 > state_y - 6) break;
            c.text(x, y, line, mix(t.text, t.dim, 0.45f), Font::Thin);
            y += 9;
        }
        if (coming) {
            const Rect bar{x, state_y + 1, w, 5};
            c.fill_round(bar, t.panel_light, 2);
            if (store.progress > 0) c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(store.progress * float(bar.w)))), bar.h}, app.look.accent, 2);
            return;
        }
        const std::string state = newer ? tr("nova versão para baixar", "a new version to download") : there ? tr("instalado", "installed") : tr("pronto para baixar", "ready to download");
        c.text(x, state_y, ellipsis(state, w), newer ? kStoreColor : there ? app.look.accent : t.dim);
    }

    static int centered(Canvas& c, const Rect& r, int y, const char* text, Color color, Font font = Font::Small) {
        for (const std::string& line : wrap(text, r.w - 16, font)) c.text_center(r.cx(), y, line, color, font), y += 9;
        return y;
    }

    void draw_soon(App& app, Canvas& c, const Tab& tab, const Rect& r) {
        const Theme& t = app.theme();
        const Image& icon = picture_of(tab.icon);
        const int k = std::max(1, std::min(6, (r.h / 3) / std::max(1, icon.h)));
        const Image large = larger(shape_of(icon, kStoreColor), k);
        const int top = r.cy() - (large.h + 54) / 2;
        const Rect plate{r.cx() - large.w / 2 - 14, top - 14, large.w + 28, large.h + 28};
        c.fill_round(plate, mix(t.panel, kStoreColor, 0.12f), app.look.panel());
        c.blend(large, r.cx() - large.w / 2, top);
        int y = plate.bottom() + 12;
        c.text_center(r.cx(), y, tab_name(tab), t.text, Canvas::text_width(tab_name(tab), Font::Big) <= r.w - 12 ? Font::Big : Font::Small);
        y += 16;
        if (tab.about_pt) y = centered(c, r, y, tr(tab.about_pt, tab.about_en), t.dim) + 3;
        const std::string soon = tr("em breve na loja", "soon in the store");
        const int around = Canvas::text_width(soon) + 16 <= r.w - 12 ? 8 : 4;
        const Rect pill{r.cx() - Canvas::text_width(soon) / 2 - around, y + 2, Canvas::text_width(soon) + 2 * around, 15};
        c.fill_round(pill, mix(t.panel, kStoreColor, 0.25f), 7);
        c.text(pill.x + around, pill.y + 5, soon, kStoreColor);
    }

    int draw_kinds(App& app, Canvas& c, const Rect& main) {
        const Theme& t = app.theme();
        const std::vector<Tab> tabs = tabs_of(app);
        const Tab& tab = tabs[size_t(tab_at(tabs))];
        const std::vector<const Kind*> kinds = kinds_of(tab);
        std::map<std::string, int> count;  // The empty key counts the installed ones.
        std::map<std::string, int> newer;  // Items with an update, by category.
        for (const StoreItem& it : app.store.items)
            if (std::find(tab.kinds.begin(), tab.kinds.end(), it.category) != tab.kinds.end()) {
                const bool update = fresh(app.store, it);
                ++count[app.store.on_disk(it) && !update ? "" : "available"], newer["available"] += update;
            }
        if (is_steam(tab)) count[""] = int(steam_[1].size()), count["available"] = int(steam_[0].size());
        const auto number_of = [&](const Kind* k) { return std::to_string(count[k->id]); };
        const int pad = 9, kl = key_width(app, Act::PrevPage), kr = key_width(app, Act::NextPage), chosen = kind_at(tab);
        std::vector<int> widths;
        int w = 6 + kl + 6 - 2 + 6 + kr + 6;
        for (const Kind* k : kinds) {
            widths.push_back(pad + Canvas::text_width(tr(k->pt, k->en)) + 6 + Canvas::text_width(number_of(k)) + pad);
            w += widths.back() + 2;
        }
        const bool stacked = w > main.w;
        const int n = int(kinds.size()), keys = std::max(kl, kr) + 8;
        const Rect pill = stacked ? Rect{main.x + 4, main.y, main.w - 8, 6 + n * 19} : Rect{main.x + (main.w - w) / 2, main.y, w, 25};
        const int in = stacked ? 5 : pad;
        const bool numbers = !stacked || std::all_of(kinds.begin(), kinds.end(), [&](const Kind* k) {
            return Canvas::text_width(tr(k->pt, k->en)) + 3 + Canvas::text_width(number_of(k)) <= pill.w - 4 - keys - 2 * in;
        });
        draw_panel(app, c, pill);
        int x = pill.x + (stacked ? 4 : 6);
        draw_key(app, c, Act::PrevPage, x, pill.y + 6);
        x += stacked ? keys - 4 : kl + 6;
        for (int i = 0; i < n; ++i) {
            const Rect part = stacked ? Rect{x, pill.y + 4 + i * 19, pill.right() - 4 - x, 17} : Rect{x, pill.y + 4, widths[size_t(i)], 17};
            const bool on = i == chosen, under = !on && app.spots.add(c, part, nullptr, [this, id = kinds[size_t(i)]->id](App& app) {
                kind_ = id, moved_ = true, reset(), on_tabs_ = items(app).empty(), app.mixer.sfx("page");
            });
            if (on || under) c.fill_round(part, on ? app.look.accent : see_through(t.text, 0.1f), std::min(8, app.look.key()));
            const std::string number = number_of(kinds[size_t(i)]);
            const bool news = newer[kinds[size_t(i)]->id] > 0;
            const char* const name = tr(kinds[size_t(i)]->pt, kinds[size_t(i)]->en);
            c.text(part.x + in, part.y + 6, name, on ? brand::ink : news ? t.text : t.dim);
            if (numbers)
                c.text(part.right() - in - Canvas::text_width(number), part.y + 6, number,
                       on ? mix(app.look.accent, brand::ink, news ? 0.85f : 0.6f) : news ? kStoreColor : t.dim);
            if (!stacked) x += part.w + 2;
        }
        if (stacked) draw_key(app, c, Act::NextPage, pill.x + 4, pill.y + 6 + (n - 1) * 19);
        else draw_key(app, c, Act::NextPage, x + 4, pill.y + 6);
        return pill.h;
    }

    void draw_grid(App& app, Canvas& c, const Rect& r, const Rect& area) {
        const Theme& t = app.theme();
        columns_ = std::max(1, (r.w + kMinGap) / (kCartW + kMinGap));
        gap_ = columns_ > 1 ? (r.w - columns_ * kCartW) / (columns_ - 1) : 0;
        gap_ = std::min(gap_, 24);
        const int left = r.x + (r.w - (columns_ * kCartW + (columns_ - 1) * gap_)) / 2;
        grid_h_ = r.h;
        const std::vector<const StoreItem*> all = items(app);
        const Store& store = app.store;
        const std::vector<Tab> tabs = tabs_of(app);
        const bool steam = is_steam(tabs[size_t(tab_at(tabs))]);
        if (all.empty()) {
            if (steam) c.text_center(r.cx(), r.cy() - 2, search_.query.empty() ? tr("nada aqui ainda", "nothing here yet") : tr("nenhum jogo com esse nome", "no game by that name"), t.dim);
            else if (store.listing() || (!store.read && !store.failed)) {
                for (int d = 0; d < 3; ++d) {
                    const float k = 0.5f + 0.5f * std::sin(time_ * 5 - float(d) * 0.9f);
                    c.circle(r.cx() - 10 + d * 10, r.cy() - 6, 2 + int(std::lround(k)), see_through(t.dim, 0.4f + 0.6f * k));
                }
                c.text_center(r.cx(), r.cy() + 6, tr("abrindo a loja...", "opening the store..."), t.dim);
            } else if (store.failed && !store.read) c.text_center(r.cx(), r.cy() - 2, ellipsis(store.status, r.w - 20), notice_color(NoticeKind::Alert));
            else {
                c.text_center(r.cx(), r.cy() - 2, tabs[size_t(tab_at(tabs))].soon ? tr("em breve na loja", "soon in the store") : tr("nada aqui ainda", "nothing here yet"), t.dim);
            }
            return;
        }
        const int at = focused(all), moved = int(std::lround(scroll_));
        melt_.keep(c, area);
        const Rect was = c.clip();
        c.set_clip(intersect(area, was));
        for (int i = 0; i < int(all.size()); ++i) {
            const StoreItem& it = *all[size_t(i)];
            const Rect cart{left + (i % columns_) * (kCartW + gap_), r.y + 4 + (i / columns_) * (kCartH + under_ + kGap) - moved, kCartW, kCartH};
            if (cart.bottom() + under_ < area.y || cart.y > area.bottom()) continue;
            app.spots.add(c, {cart.x, cart.y, cart.w, cart.h + under_}, [this, i, id = it.id](App& app) {
                if (!on_tabs_ && focus_id_ == id) return;
                if (on_tabs_ || i != focused(items(app))) changed_ = 0, app.mixer.sfx("nav");
                on_tabs_ = false, focus_ = i, focus_id_ = id;
            });
            if (steam) {
                const bool on = i == at && !on_tabs_;
                const Rect cover{cart.cx() - kCartH / 3, cart.y, kCartH * 2 / 3, kCartH};
                draw_cover(app, c, it, cover, on ? 1 + app.look.zoom * std::min(1.f, changed_ * 5) : 1);
                if (on) draw_focus(app, c, cover, std::min(app.look.tile(), cover.w / 6), 0.35f + 0.65f * std::min(1.f, changed_ * 6));
                if (under_ == kName) c.text_center(cart.cx(), cart.bottom() + 7, ellipsis(it.title, cart.w), on ? t.text : t.dim);
                const int y = under_ == kName ? cart.bottom() + 17 : cart.bottom() + 4;
                if (const SteamGame* g = app.steam.find(steam_id(it)); g && g->state == SteamGame::Coming) draw_steam_bar(app, c, {cover.x, y + 1, cover.w, 4}, *g);
                else if (under_ != kName) c.text_center(cart.cx(), y, ellipsis(it.title, cart.w, Font::Thin), on ? t.text : t.dim, Font::Thin);
                continue;
            }
            draw_card(app, c, it, cart, i == at && !on_tabs_);
            const bool coming = store.bringing() == it.id, there = store.on_disk(it), newer = there && fresh(store, it);
            const int name_y = cart.bottom() + 7, state_y = under_ == kName ? name_y + 10 : cart.bottom() + 4;
            if (under_ == kName) c.text_center(cart.cx(), name_y, ellipsis(it.title, cart.w), i == at && !on_tabs_ ? t.text : t.dim);
            if (coming) {
                const Rect bar{cart.x + 8, state_y + 1, cart.w - 16, 4};
                c.fill_round(bar, t.panel_light, 2);
                if (store.progress > 0) c.fill_round({bar.x, bar.y, std::max(4, int(std::lround(store.progress * float(bar.w)))), bar.h}, app.look.accent, 2);
            } else {
                const std::string state = store.queued(it.id) ? tr("na fila", "queued") : newer ? tr("nova versão", "new version") : there ? "" : megabytes(it.size);
                c.text_center(cart.cx(), state_y, ellipsis(state, cart.w), newer ? kStoreColor : t.dim, Font::Thin);
            }
        }
        c.set_clip(was);
        melt_.draw(c, moved, std::max(0, most_ - moved));
    }

    void draw_card(App&, Canvas& c, const StoreItem& it, const Rect& r, bool on, bool tagged = true) {
        const int h = r.h * 7 / 10, size = r.h * 6 / 5;
        Thing& thing = things_[it.id + "/" + std::to_string(r.h)];
        if (!thing.thing.made()) {
            const MediaShape shape = media_shape(it.system);
            const bool disc = shape == MediaShape::Disc || shape == MediaShape::BlueDisc;
            const Color color = console_color(it.system);
            Canvas face;
            face.resize(96, 96), face.clear(color);
            face.blend(label(96, 96, color, 0), 0, 0);
            const Rect room = disc ? Rect{28, 3, 40, 31} : Rect{6, 6, 84, 84};
            if (const Image& print = emulator_icon(it.mark, IconCut::Disc); disc && !print.empty()) face.blend(print, 0, 0);
            else if (const Mark& m = mark_of(it.mark, room.w, room.h); !m.picture.empty()) {
                const int x = room.cx() - m.picture.w / 2, y = room.cy() - m.picture.h / 2;
                face.blend(m.shadow, x + 2, y + 3, 0.35f), face.blend(m.picture, x, y);
            }
            thing.thing.make(shape, face.image(), color, h);
        }
        thing.on = on, thing.seen = time_;
        const Image& picture = thing.thing.seen(size, float(r.w) - 4, time_);
        const float drift = still() ? 0 : std::sin(time_ * 1.7f + float(it.id.size())) * thing.thing.near();
        c.blend(picture, r.cx() - picture.w / 2, r.y + r.h * 45 / 100 - picture.h / 2 - int(std::lround(thing.thing.near() * 3 + drift)));
        if (const std::string tag = tagged ? ellipsis(console_tag(it.system), r.w - 9) : ""; !tag.empty())
            draw_tag(c, r.cx() - tag_width(tag) / 2, r.bottom() - 9, tag, mix(console_color(it.system), brand::ink, 0.3f));
    }

    void draw_asking(App& app, Canvas& c) {
        const auto found = std::find_if(app.store.items.begin(), app.store.items.end(), [&](const StoreItem& it) { return it.id == asked_; });
        if (found == app.store.items.end()) return;
        const StoreItem& it = *found;
        const Theme& t = app.theme();
        const int w = std::min(c.w() - 32, 290), h = kCartH + 24 + popup_foot(app);
        const Rect r{(c.w() - w) / 2, (c.h() - h) / 2, w, h};
        draw_popup(app, c, layer_, r, ask_out_, asking_, {{Act::Ok, w < 290 ? tr("sim", "yes") : tr("desinstalar", "uninstall")}, {Act::Back, w < 290 ? tr("não", "no") : tr("cancelar", "cancel")}},
                   [&](Canvas& on, const Rect& body) {
                       const int cart = w < 290 ? kCartW * 3 / 4 : kCartW;
                       draw_card(app, on, it, {body.x + 12, body.y + 12, cart, (kCartH - 1) * cart / kCartW}, true);
                       const int x = body.x + 12 + cart + (w < 290 ? 8 : 14), room = body.right() - 12 - x;
                       const char* ask = tr("desinstalar?", "uninstall?");
                       const bool big = Canvas::text_width(ask, Font::Big) <= room;
                       on.text(x, body.y + (big ? 18 : 22), ask, t.text, big ? Font::Big : Font::Small);
                       on.text(x, body.y + 40, ellipsis(it.title, room), t.text);
                       const std::vector<std::string> lines = wrap(tr("sai do catui; dá pra baixar de novo aqui na loja", "it leaves catui; it can be downloaded again here in the store"), room, Font::Thin);
                       for (size_t i = 0; i < lines.size() && i < 5; ++i) on.text(x, body.y + 54 + int(i) * 9, lines[i], t.dim, Font::Thin);
                   });
    }

    struct Thing {
        MediaThing thing;
        bool on = false;
        float seen = 0;  // Time of the last draw, to remove unused ones.
    };
    std::map<std::string, Thing> things_;
    std::vector<StoreItem> steam_[2], steam_coming_;  // steam_: available, installed.
    unsigned steam_seen_ = 0;
    bool recent_ = false;  // Order of the games of Steam: last played, or by name.
    SearchField search_;
    std::map<std::string, Image> small_covers_;
    Entrance entrance_;
    EdgeMelt melt_;
    Canvas layer_;
    bool asking_ = false;
    std::string asked_;
    float ask_out_ = 0;
    std::string tab_ = "cores";
    std::string kind_ = "available";
    bool on_tabs_ = true;
    int focus_ = 0, most_ = 0, columns_ = 4, gap_ = kMinGap, grid_h_ = 200;
    std::string focus_id_;  // Stored by id, since the list changes when the catalog is loaded.
    // looked_: already checked for updates. moved_: the player has moved the focus.
    bool snap_ = true, looked_ = false, moved_ = false;
    float time_ = 0, scroll_ = 0, focus_x_ = 0, focus_y_ = 0, changed_ = 1, tab_y_ = 0;
    int under_ = kName;
    int pitch_ = kTabPitch;
    bool downloads_ = false;
    int row_ = 0;
    bool row_snap_ = true;
    float row_scroll_ = 0, row_to_ = 0;
    static constexpr float kPageTurn = 0.32f;
    float page_t_ = 1, pages_k_ = 0, pages_v_ = 0;
    std::string coming_;
    float landed_ = 1e9f;
    static constexpr float kFaint = 0.5f;
    float content_lit_ = kFaint;
    Canvas page_layer_;
};

}  // namespace

std::unique_ptr<Screen> make_store(App& app, const char* tab, const fs::path& game) { return std::make_unique<StoreScreen>(app, tab, game); }

}  // namespace catui
