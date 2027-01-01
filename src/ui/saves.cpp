// Save library. Each game is shown as a 3D cartridge, disc or memory card (gfx/model). Ok opens it
// to list its saves (library/saves), which can be deleted by holding a button. The saves are loaded
// in a thread. A strip at the top shows the room in the cloud, by console (ui/cloud_saves).
#include <algorithm>
#include <cmath>
#include <future>
#include <map>

#include "library/art.hpp"
#include "library/emulators.hpp"
#include "library/saves.hpp"
#include "ui/entrance.hpp"
#include "ui/media_thing.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr Color kSavesColor = rgb(0x14a89a);
constexpr int kCellLeast = 88, kCellMost = 104, kSmall = 48, kSee = 80, kBig = 104, kBigSee = 176, kInfo = 34, kRow = 36, kFace = 32, kCloudRow = 25;
constexpr float kWidest = 62, kOpen = 0.42f, kClose = 0.18f;

class SavesScreen final : public Screen {
public:
    const char* name() const override { return "saves"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    bool busy() const override { return ask_.is_open(); }

    explicit SavesScreen(App& app) {
        std::vector<Game> games = ready_saves(app.library);
        if (app.visible) coming_ = std::async(std::launch::async, [games = std::move(games)] { return find_saves(games); });
        else take(app, find_saves(games));  // Load immediately, so scripts always give the same image.
    }

    void act(App& app, Act a) override {
        if (ask_.act(app, a)) return;
        if (a == Act::Menu) return app.dock.open(app);
        if (inspecting_) return act_inside(app, a);
        const int n = int(all_.size());
        if (a == Act::Back) return app.mixer.sfx("back"), app.show(make_settings(app, "saves", "save library"));
        if (!n) return;
        int to = at_;
        switch (a) {
            case Act::Left: to = at_ % columns_ ? at_ - 1 : at_; break;
            case Act::Right: to = at_ % columns_ < columns_ - 1 ? at_ + 1 : at_; break;
            case Act::Up: to = at_ - columns_; break;
            case Act::Down: to = at_ / columns_ < (n - 1) / columns_ ? std::min(at_ + columns_, n - 1) : at_; break;
            case Act::PrevPage: to = std::max(0, at_ - columns_ * seen_); break;
            case Act::NextPage: to = std::min(n - 1, at_ + columns_ * seen_); break;
            case Act::Ok: return inspect(app);
            default: return;
        }
        if (to >= 0 && to < n && to != at_) at_ = to, held_ = 0, app.mixer.sfx(a == Act::PrevPage || a == Act::NextPage ? "page" : "nav");
    }

    void update(App& app, double dt) override {
        const float d = float(dt);
        entrance_.update(app.look, dt);
        time_ += d, held_ += d, came_ += d;
        if (coming_.valid() && coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) take(app, coming_.get());
        if (!coming_.valid() && fake_ != app.fake_saves) fill(app);
        if (arrived_ != app.art.arrived()) arrived_ = app.art.arrived(), forget();
        open_ = std::clamp(open_ + d / (inspecting_ ? kOpen : -kClose), 0.f, 1.f);
        for (size_t i = 0; i < all_.size(); ++i) items_[i].thing.update(int(i) == at_, dt, int(i) == at_ ? spin_ : 0);
        spin_ = follow(spin_, 0, dt, 2.6f);
        const float line = float(at_ / std::max(1, columns_));
        scroll_ = follow(scroll_, roll_.to(at_, std::clamp(scroll_, line - float(seen_ - 1), line)), dt, 14);
        row_y_ = follow(row_y_, float(row_), dt, 22), list_ = follow(list_, std::clamp(list_, float(row_ - rows_seen_ + 1), float(row_)), dt, 16);
        if (ask_.update(app, dt)) erase(app);
    }

    void draw(App& app, Canvas& c) override {
        const int top = 58, bottom = c.h() - 12;
        const Rect main{16, top, c.w() - 32, bottom - top};
        // Cache the background once the opening animation has finished.
        const bool rests = entrance_.done();
        uint64_t bytes = 0;
        size_t many = 0;
        for (const GameSaves& g : all_) bytes += g.bytes, many += g.saves.size();
        const int foot = main.bottom() - hints_height(app);
        const Rect body{main.x + 1, main.y + 1, main.w - 2, foot - 2 - main.y};
        const bool told = rests && inspecting_ && !all_.empty() && !coming_.valid() && facts_rest(body);
        if (told) wear(app);
        Still::Key key;
        if (rests)
            key = {c.w(), c.h(), app.settings.dark, app.look.version, int(std::hash<std::string>{}(app.settings.tint)), portuguese(), app.input.using_gamepad(), app.input.touching(),
                   int(std::hash<std::string>{}(app.input.prompt(Act::Back))), app.player_bubble.above(), int(all_.size()), int(many), int(bytes), coming_.valid(), inspecting_, int(app.cloud_saves.changes()), told ? taken_ : -1, told ? row_ : -1};
        app.spots.still(back_, back_spots_, c, key, [&] {
            draw_pattern(app, c);
            if (rests) draw_head(app, c, many, bytes), draw_frame(app, c, main);
            if (told) draw_facts(app, c, body, 0, false);
        });
        entrance_.piece(c, {0, 0, c.w(), top - 4}, turn::player, [&](Canvas& on) {
            if (!rests) draw_head(app, on, many, bytes);
            draw_clock(app, on, c.w() - 16);
        });
        entrance_.piece(c, main.grown(14), turn::panel, [&](Canvas& on) {
            if (!rests) draw_frame(app, on, main);
            if (coming_.valid()) return draw_loading(app, on, body.cx(), body.cy(), 9);
            if (all_.empty()) return draw_empty(app, on, body);
            const float k = still() ? (inspecting_ ? 1.f : 0.f) : inspecting_ ? ease_out(open_) : open_;
            if (k <= 0) draw_grid(app, on, body, -1);
            else {
                const Rect was = on.clip();
                on.set_clip(intersect(was, body));
                if (k < 1) {
                    layer_.layer_of(on, body);
                    const Rect from = draw_grid(app, layer_, body, inspecting_ ? taken_ : -1);
                    on.stretch(layer_, body, 1, 1, 0, 1 - k);
                    if (inspecting_) from_ = from;
                }
                draw_inside(app, on, body, k, told);
                on.set_clip(was);
            }
        });
        if (inspecting_ && !all_.empty()) draw_ask(app, c);
        draw_opening(app, c, entrance_.time());
    }

private:
    struct Item {
        MediaThing thing;
        Color tint = 0;
    };

    void draw_head(App& app, Canvas& c, size_t many, uint64_t bytes) {
        const Theme& t = app.theme();
        const int up = app.player_bubble.above();
        draw_place_icon(app, c, {16, 12 - up, 34, 34}, kSavesColor, icon::card);
        const int room = clock_rect(app, c.w() - 16).x - 72;
        const bool told = room >= 90;
        c.text(60, (told ? 17 : 26) - up, "saves", t.text, told ? Font::Big : Font::Small);
        const std::string about = coming_.valid() ? tr("procurando...", "looking...") : all_.empty() ? tr("o seu cartão de memória", "your memory card") :
            std::to_string(all_.size()) + tr(all_.size() == 1 ? " jogo" : " jogos", all_.size() == 1 ? " game" : " games") + "  //  " + std::to_string(many) + tr(many == 1 ? " save" : " saves", many == 1 ? " save" : " saves") + "  //  " + size_text(bytes);
        if (told) c.text(60, 33 - up, ellipsis(about, room), t.dim);
    }
    void draw_frame(App& app, Canvas& c, const Rect& main) {
        const Theme& t = app.theme();
        draw_panel(app, c, main);
        const int high = hints_height(app), foot = main.bottom() - high;
        std::vector<Hint> buttons = hints();
        if (hints_width(app, buttons) > main.w - menu_width(app)) std::erase_if(buttons, [](const Hint& h) { return h.act == Act::Left; });
        c.fill({main.x + 8, foot - 1, main.w - 16, 1}, mix(t.panel, t.text, 0.12f));
        draw_foot(app, c, buttons, {main.x, foot, main.w, high});
    }

    void take(App& app, std::vector<GameSaves> found) { found_ = std::move(found), fill(app); }
    // App::fake_saves adds a hundred simulated ones, to test long lists.
    void fill(App& app) {
        all_ = found_, fake_ = app.fake_saves;
        const auto& games = app.library.games();
        for (int i = 0; fake_ && i < 100; ++i) {
            GameSaves g;
            g.system = &systems()[size_t(i * 7) % systems().size()];
            const Game* like = games.empty() ? nullptr : &games[size_t(i * 13) % games.size()];
            if (like && i % 3) g.name = like->name, g.system = like->system, g.game = like->path;
            else g.name = tr("save de teste ", "test save ") + std::to_string(i + 1);
            for (int k = 0; k <= i % 9; ++k) {
                Save s;  // No path, so it can't be deleted.
                s.kind = k % 3 == 2 ? Save::State : Save::Own, s.slot = k % 3 + 1, s.name = tr("capítulo ", "chapter ") + std::to_string(k + 1);
                s.bytes = uint64_t(700 + i * 5231) * uint64_t(k + 1), s.time = 1'790'000'000 - int64_t(i) * 90'000 - k * 3600;
                g.bytes += s.bytes, g.time = std::max(g.time, s.time), g.saves.push_back(std::move(s));
            }
            all_.push_back(std::move(g));
        }
        items_.assign(all_.size(), {}), at_ = taken_ = std::clamp(at_, 0, std::max(0, int(all_.size()) - 1)), came_ = 0, inspecting_ = false, open_ = 0, big_of_ = -1;
        for (const GameSaves& g : all_)
            if (const Game* game = game_of(app, g)) app.art.ahead(game->wears(app.art.worn(ArtPlace::Library, game->path)));
    }
    void forget() {
        for (Item& it : items_) it.thing.forget();
        big_ = {}, big_of_ = -1, thumbs_.clear(), back_.drop();
    }
    static const Game* game_of(const App& app, const GameSaves& g) {
        if (g.game.empty()) return nullptr;
        for (const Game& game : app.library.games())
            if (game.path == g.game) return &game;
        return nullptr;
    }
    // Falls back to the image in the save, then to a cat in the color of the console.
    Image picture_of(App& app, const GameSaves& g, int size) const {
        const Game* game = game_of(app, g);
        if (!game)
            for (const Save& s : g.saves)
                if (s.kind == Save::Own && !s.picture.empty())
                    if (const auto own = app.art.image(s.picture)) return cover_fit(*own, size, size);
        const int index = game ? int(game - app.library.games().data()) : -1;
        const fs::path path = game ? game->path : fs::path();
        if (index < 0) {
            Image plain(size, size, g.system ? rgb(g.system->color) : kSavesColor);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    if (icon::head((float(x) + 0.5f) / float(size) * 3.2f - 1.6f, (float(y) + 0.5f) / float(size) * 3.6f - 1.8f)) plain.at(x, y) = mix(plain.at(x, y), brand::cream, 0.75f);
            return plain;
        }
        return game_picture(app, index, "", size, size, app.art.worn(ArtPlace::Library, path), app.art.crop(ArtPlace::Library, path));
    }
    static MediaShape shape_of(const GameSaves& g) { return media_shape(g.system ? g.system->id : ""); }
    MediaThing& thing(App& app, int i) {
        Item& it = items_[size_t(i)];
        if (!it.thing.made()) {
            const Image picture = picture_of(app, all_[size_t(i)], 128);
            it.tint = tint_of(picture), it.thing.make(shape_of(all_[size_t(i)]), picture, it.tint, kSmall);
        }
        return it.thing;
    }

    Rect draw_grid(App& app, Canvas& c, const Rect& body, int without) {
        const Theme& t = app.theme();
        const int n = int(all_.size());
        draw_room(app, c, {body.x, body.y, body.w, kCloudRow});
        const Rect area{body.x + 10, body.y + kCloudRow + 4, body.w - 20, body.h - kInfo - kCloudRow - 4};
        columns_ = std::max(2, area.w / 92);
        const int cell_w = std::min(kCellMost, area.w / columns_), left = area.x + (area.w - cell_w * columns_) / 2, lines = (n + columns_ - 1) / columns_;
        // Only whole rows are seen.
        seen_ = std::max(1, area.h / kCellLeast);
        const int cell_h = std::max(kCellLeast, area.h / seen_);
        const int above = int(std::lround(scroll_ * cell_h)), below = std::max(0, lines * cell_h - area.h - above);
        const Rect clip{body.x + 1, area.y - 3, body.w - 2, area.bottom() - area.y + 3}, was = c.clip();
        if (!inspecting_) roll_.area(app, c, clip, cell_h, float(lines * cell_h - area.h) / cell_h, scroll_);
        melt_.keep(c, clip);
        c.set_clip(intersect(was, clip));
        Rect of = from_;
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < n; ++i) {
                if ((i == at_) != (pass == 1)) continue;
                const Rect cell{left + i % columns_ * cell_w, area.y + i / columns_ * cell_h - above, cell_w, cell_h};
                if (cell.bottom() < clip.y || cell.y > clip.bottom()) continue;
                if (!inspecting_) app.spots.pick(c, cell, at_, i, [this](App&) { held_ = 0; });
                const float in = std::clamp((came_ - 0.05f - 0.035f * float(std::min(i, 16))) / 0.38f, 0.f, 1.f);
                if (in <= 0) continue;
                const Image& picture = thing(app, i).seen(kSee, kWidest, time_);
                const float near = items_[size_t(i)].thing.near();
                const float drift = still() ? 0 : std::sin(time_ * 1.7f + float(i) * 1.9f);
                const int cx = cell.cx(), down = (cell_h - kCellLeast) / 2, lift = int(std::lround(near * 5 + drift * (1 + near) - (1 - ease_back(in, app.look.bounce)) * 30));
                const int cy = cell.y + down + 36;
                if (i == without) of = {cx, cy - lift, kSee, kSee};
                else c.blend(picture, cx - kSee / 2, cy - lift - kSee / 2, in);
                const std::string name = ellipsis(all_[size_t(i)].name, cell_w - 8, Font::Thin);
                c.text(cx - Canvas::text_width(name, Font::Thin) / 2, cell.y + down + 77, name, see_through(mix(t.dim, t.text, near), in), Font::Thin);
            }
        c.set_clip(was);
        melt_.draw(c, above, below), draw_more_beside(app, c, area.right() - 8, body.right(), clip.grown(-4), above, below);
        const GameSaves& g = all_[size_t(at_)];
        const int y = body.bottom() - kInfo + 4;
        c.fill({body.x + 8, body.bottom() - kInfo, body.w - 16, 1}, mix(t.panel, t.text, 0.12f));
        const std::string facts = std::to_string(g.saves.size()) + tr(g.saves.size() == 1 ? " save" : " saves", g.saves.size() == 1 ? " save" : " saves") + "  //  " + size_text(g.bytes) + "  //  " + when_text(g.time);
        const int fw = Canvas::text_width(facts), tag = g.system ? tag_width(g.system->tag) : 0, room = body.w - 28 - (body.w > 360 ? fw + 24 + kCloudW : 0) - (tag ? tag + 8 : 0);
        const bool big = Canvas::text_width(g.name, Font::Big) <= room;
        draw_fitted(app, c, body.x + 14, y + (big ? 6 : 9), room, g.name, t.text, held_, big ? Font::Big : Font::Small);
        if (tag) draw_tag(c, body.x + 14 + std::min(room, Canvas::text_width(g.name, big ? Font::Big : Font::Small)) + 8, y + 7, g.system->tag, rgb(g.system->color));
        if (body.w > 360) c.text(body.right() - 14 - fw, y + 9, facts, t.dim);
        if (body.w > 360 && CloudSaves::on(app)) draw_cloud(c, body.right() - 14 - fw - 8 - kCloudW, y + 7, cloud_of(app, g));
        return of;
    }
    // The worst of its saves. Quick saves are never sent, so they only count if there is nothing else.
    static CloudSave cloud_of(const App& app, const GameSaves& g) {
        bool any = false;
        CloudSave out = CloudSave::Saved;
        for (const Save& s : g.saves)
            if (s.kind != Save::State) any = true, out = std::min(out, cloud_of(app, s));
        return any ? out : CloudSave::Off;
    }
    static CloudSave cloud_of(const App& app, const Save& s) { return s.kind == Save::State || s.paths.empty() ? CloudSave::Off : app.cloud_saves.of(s.paths.front()).state; }

    // How much of the cloud is used, each console in its color, and how much is free.
    void draw_room(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const bool on = CloudSaves::on(app);
        const uint64_t most = on ? app.cloud_saves.most() : 0, used = std::min(app.cloud_saves.used(), most);
        const int mid = r.y + r.h / 2, x = r.x + 14, right = r.right() - 14;
        c.fill({r.x + 8, r.bottom(), r.w - 16, 1}, mix(t.panel, t.text, 0.12f));
        draw_cloud(c, x, mid - kCloudH / 2, !on ? CloudSave::Off : most ? CloudSave::Saved : CloudSave::Sending);
        const int after = x + kCloudW + 7;
        if (!most) {
            const std::string why = !app.account.in() ? tr("entre na sua conta pra guardar os saves na nuvem", "sign in to your account to keep the saves in the cloud") :
                !app.settings.cloud_saves ? tr("a nuvem está desligada em ajustes > saves", "the cloud is off in settings > saves") : tr("conectando...", "connecting...");
            return void(c.text(after, mid - 2, ellipsis(why, right - after), t.dim));
        }
        const std::string free = std::to_string((most - used) >> 20) + tr(" mb livres", " mb free"), of = tr(" de ", " of ") + std::to_string(most >> 20) + " mb";
        const bool wide = r.w > 420;
        const int fw = Canvas::text_width(free), ow = wide ? Canvas::text_width(of) : 0, label = wide ? Canvas::text_width(tr("nuvem", "cloud")) + 12 : 0;
        if (wide) c.text(after, mid - 2, tr("nuvem", "cloud"), t.text);
        c.text(right - ow - fw, mid - 2, free, t.text);
        if (wide) c.text(right - ow, mid - 2, of, mix(t.dim, t.text, 0.35f));
        const Rect bar{after + label, mid - 3, right - ow - fw - 12 - after - label, 6};
        if (bar.w < 24) return;
        c.fill_round(bar, mix(t.panel, t.text, 0.14f), 3);
        const float grown = still() ? 1.f : ease_out(std::clamp((came_ - 0.1f) / 0.6f, 0.f, 1.f));
        const Rect was = c.clip();
        double from = 0;
        for (const System& s : systems()) {
            const auto it = app.cloud_saves.by_console().find(s.id);
            if (it == app.cloud_saves.by_console().end()) continue;
            const double to = from + double(it->second) / double(most);
            const int x0 = bar.x + int(std::lround(from * grown * bar.w)), x1 = std::max(x0 + 2, bar.x + int(std::lround(to * grown * bar.w)));
            c.set_clip(intersect(was, {x0, bar.y, x1 - x0, bar.h}));
            c.fill_round(bar, rgb(s.color), 3);
            from = to;
        }
        c.set_clip(was);
    }

    void inspect(App& app) { inspecting_ = true, taken_ = at_, row_ = 0, row_y_ = list_ = 0, spin_ = still() ? 0 : 9, held_ = 0, app.mixer.sfx("open"); }
    GameSaves& chosen() { return all_[size_t(at_)]; }
    void act_inside(App& app, Act a) {
        const int n = int(chosen().saves.size());
        switch (a) {
            case Act::Back: inspecting_ = false, spin_ = 0, app.mixer.sfx("back"); return;
            case Act::Left: spin_ = -8, app.mixer.sfx("nav"); return;
            case Act::Right: spin_ = 8, app.mixer.sfx("nav"); return;
            case Act::Up:
            case Act::Down:
                if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, std::max(0, n - 1)); to != row_) row_ = to, held_ = 0, app.mixer.sfx("nav");
                return;
            case Act::PrevPage:
            case Act::NextPage: {
                const int to = std::clamp(at_ + (a == Act::NextPage ? 1 : -1), 0, int(all_.size()) - 1);
                if (to != at_) at_ = taken_ = to, row_ = 0, list_ = 0, spin_ = still() ? 0 : a == Act::NextPage ? 9.f : -9.f, held_ = 0, app.mixer.sfx("page");
                return;
            }
            case Act::Edit: {
                if (!n) return;
                // The running game would write the save again.
                const Game* playing = app.open_game() ? app.open_game()->open_game() : nullptr;
                if (playing && playing->system == chosen().system) return app.mixer.sfx("back"), app.alert(tr("feche o jogo aberto antes", "close the open game first"));
                return ask_.open(app);
            }
            default: return;
        }
    }
    void erase(App& app) {
        GameSaves& g = chosen();
        if (row_ >= int(g.saves.size())) return;
        const Save gone = g.saves[size_t(row_)];
        if (!gone.paths.empty() && !delete_save(gone)) return app.mixer.sfx("back"), app.alert(tr("não deu pra apagar", "could not delete it"));
        g.bytes -= std::min(g.bytes, gone.bytes), g.saves.erase(g.saves.begin() + row_), row_ = std::clamp(row_, 0, std::max(0, int(g.saves.size()) - 1));
        for (GameSaves& f : found_)
            if (f.name == g.name && f.game == g.game && f.system == g.system) std::erase_if(f.saves, [&](const Save& s) { return s.paths == gone.paths && s.on_card == gone.on_card; });
        std::erase_if(found_, [](const GameSaves& f) { return f.saves.empty(); });
        app.mixer.sfx("back"), app.alert(tr("save apagado", "save deleted"));
        if (!g.saves.empty()) return;
        all_.erase(all_.begin() + at_), items_.erase(items_.begin() + at_), big_of_ = -1;
        at_ = taken_ = std::clamp(at_, 0, std::max(0, int(all_.size()) - 1)), inspecting_ = false, open_ = 0;
    }

    static std::string name_of(const Save& s) {
        if (s.kind == Save::Battery) return tr("save do jogo", "saved game");
        if (s.kind == Save::State) return std::string(tr("estado // slot ", "state // slot ")) + std::to_string(s.slot);
        return s.name.empty() ? tr("save do jogo", "saved game") : s.name;
    }

    static bool is_wide(const Rect& body) { return body.w >= 380; }
    static Rect stage_of(const Rect& body) { return is_wide(body) ? Rect{body.x, body.y, body.w * 44 / 100, body.h} : Rect{body.x, body.y, body.w, 150}; }
    static Rect told_in(const Rect& body, int slide) {
        const Rect stage = stage_of(body);
        const int x = (is_wide(body) ? stage.right() + 4 : body.x + 14) + slide;
        return {x, is_wide(body) ? body.y + 16 : stage.bottom() + 2, body.right() - 16 - x + slide, 35};
    }
    static Rect list_in(const Rect& body, int slide) {
        const Rect told = told_in(body, slide);
        return {told.x, told.bottom(), told.w - 4, body.bottom() - 6 - told.bottom()};
    }
    // True if nothing is animated except the focus, so it can be cached.
    bool facts_rest(const Rect& body) const {
        const GameSaves& g = all_[size_t(taken_)];
        const Rect list = list_in(body, 0);
        return open_ >= 1 && row_ < int(g.saves.size()) && int(g.saves.size()) * kRow - 4 <= list.h && list_ < 0.01f && Canvas::text_width(g.name) <= list.w + 4 &&
               Canvas::text_width(name_of(g.saves[size_t(row_)])) <= list.w - kFace - 28 - kCloudW;
    }
    void wear(App& app) {
        const GameSaves& g = all_[size_t(taken_)];
        Item& small = items_[size_t(taken_)];
        if (big_of_ != taken_) {
            const Image picture = picture_of(app, g, 256);
            big_of_ = taken_, small.tint = tint_of(picture), big_ = media_model(shape_of(g), picture, small.tint, kBig), big_made_ = -1;
            worn_ = game_of(app, g) != nullptr;
            face_ = worn_ ? cover_fit(picture, kFace, kRow - 12) : draw_model(big_, kFace, 22.f / float(std::max(big_.w, big_.h)), MediaThing::kRestYaw, MediaThing::kRestPitch, 0.04f);
        }
    }

    // told: the text is already part of the cached image.
    void draw_inside(App& app, Canvas& c, const Rect& body, float k, bool told) {
        wear(app);
        Item& small = items_[size_t(taken_)];
        const Rect stage = stage_of(body);
        if (inspecting_) app.spots.wheel(c, stage, Act::Left, Act::Right);
        const float fit = std::min(1.f, 128.f / float(big_.w));
        const bool comes = inspecting_ && from_.w;
        const int cx = comes ? int(std::lround(float(from_.x) + float(stage.cx() - from_.x) * k)) : stage.cx(), cy = comes ? int(std::lround(float(from_.y) + float(stage.cy() - 10 - from_.y) * k)) : stage.cy() - 10;
        const float grow = inspecting_ ? 0.52f + 0.48f * ease_back(k, app.look.bounce * 0.6f) : 0.94f + 0.06f * k;
        const float drift = still() ? 0 : std::sin(time_ * 1.4f) * 3 * (inspecting_ ? k : 1.f);
        if (const int frame = int(time_ * 30); big_made_ != frame || k < 1)
            big_made_ = frame, big_now_ = draw_model(big_, kBigSee, fit * grow, small.thing.yaw(), MediaThing::kRestPitch + (still() ? 0 : 0.1f * std::sin(time_ * 0.9f)), 0.04f);
        c.blend(big_now_, cx - kBigSee / 2, cy - kBigSee / 2 + int(std::lround(drift)), inspecting_ ? 1.f : k);

        if (told) return draw_row_light(app, c, list_in(body, 0), 0);
        if (k >= 1) return draw_facts(app, c, body, 0);
        facts_.layer_of(c, body);
        draw_facts(app, facts_, body, inspecting_ ? int(std::lround((1 - k) * 26)) : 0);
        c.stretch(facts_, body, 1, 1, 0, k);
    }

    void draw_facts(App& app, Canvas& c, const Rect& body, int slide, bool lit = true) {
        const GameSaves& g = all_[size_t(taken_)];
        const Theme& t = app.theme();
        const Rect told = told_in(body, slide);
        const int x = told.x, w = told.w;
        int y = told.y;
        const bool big = Canvas::text_width(g.name, Font::Big) <= w;
        draw_fitted(app, c, x, big ? y : y + 3, w, g.name, t.text, held_, big ? Font::Big : Font::Small);
        y += 17;
        int chip = x;
        if (g.system) chip += draw_tag(c, x, y, g.system->tag, rgb(g.system->color)) + 6;
        c.text(chip, y + 2, size_text(g.bytes) + "  //  " + when_text(g.time), t.dim, Font::Thin);
        const Rect list = list_in(body, slide), seen_area = list.grown(3), was = c.clip();
        const int n = int(g.saves.size());
        rows_seen_ = std::max(1, list.h / kRow);
        const int above = int(std::lround(list_ * kRow)), below = std::max(0, n * kRow - 4 - list.h - above);
        list_melt_.keep(c, seen_area);
        c.set_clip(intersect(was, seen_area));
        for (int i = 0; i < n; ++i) {
            const Save& s = g.saves[size_t(i)];
            const Rect row{list.x, list.y + i * kRow - above, list.w, kRow - 4};
            if (row.bottom() < list.y - 4 || row.y > list.bottom() + 4) continue;
            if (inspecting_) {
                app.spots.add(c, {row.x, row.y, row.w, kRow}, [this, i](App& app) {
                    if (i != row_) row_ = i, held_ = 0, app.mixer.sfx("nav");
                });
                app.spots.quiet();
            }
            draw_panel(app, c, row);
            const Rect face{row.x + 4, row.y + 4, kFace, row.h - 8};
            if (const Image& own = thumb(app, s.picture, face.w, face.h); !own.empty()) c.picture(own, face, 3, 1, 0, 0);
            else if (worn_) c.picture(face_, face, 3, 1, 0, 0);
            else c.fill_round(face, see_through(t.text, 0.07f), 3), c.blend(face_, face.cx() - face_.w / 2, face.cy() - face_.h / 2);
            if (CloudSaves::on(app)) draw_cloud(c, row.right() - 8 - kCloudW, row.cy() - kCloudH / 2, cloud_of(app, s));
            const int tx = face.right() + 8, room = row.right() - 16 - kCloudW - tx;
            draw_fitted(app, c, tx, row.cy() - 8, room, name_of(s), i == row_ ? t.text : mix(t.text, t.dim, 0.35f), i == row_ ? held_ : -1);
            c.text(tx, row.cy() + 3, ellipsis(size_text(s.bytes) + "  //  " + when_text(s.time), room, Font::Thin), t.dim, Font::Thin);
        }
        if (n && lit) draw_row_light(app, c, list, above);
        c.set_clip(was);
        list_melt_.draw(c, above, below), draw_more_beside(app, c, list.right(), body.right(), list, above, below);
    }

    void draw_row_light(App& app, Canvas& c, const Rect& list, int above) const {
        draw_focus(app, c, {list.x, list.y + int(std::lround(row_y_ * kRow)) - above, list.w, kRow - 4}, app.look.panel());
    }

    const Image& thumb(App& app, const fs::path& file, int w, int h) {
        static const Image none;
        if (file.empty()) return none;
        auto [it, fresh] = thumbs_.try_emplace(file.string());
        if (it->second.empty())
            if (const auto picture = app.art.image(file)) it->second = cover_fit(*picture, w, h);
        return it->second;
    }

    void draw_empty(App& app, Canvas& c, const Rect& body) {
        const Theme& t = app.theme();
        if (big_of_ != -2) big_of_ = -2, big_ = media_model(MediaShape::Card, Image(8, 8, mix(kSavesColor, brand::cream, 0.25f)), kSavesColor, kBig), big_made_ = -1;
        if (const int frame = int(time_ * 30); big_made_ != frame) big_made_ = frame, big_now_ = draw_model(big_, kBigSee, 0.8f, still() ? MediaThing::kRestYaw : time_ * 0.8f, MediaThing::kRestPitch, 0.04f);
        const int y = body.cy() - 30;
        c.blend(big_now_, body.cx() - kBigSee / 2, y - kBigSee / 2 + (still() ? 0 : int(std::lround(std::sin(time_ * 1.4f) * 2))));
        c.text_center(body.cx(), y + 78, tr("nenhum save ainda", "no saves yet"), t.text);
        c.text_center(body.cx(), y + 91, tr("jogue e salve: aparece aqui", "play and save: it shows here"), t.dim, Font::Thin);
    }

    std::vector<Hint> hints() {
        if (coming_.valid() || all_.empty()) return {{Act::Back, tr("voltar", "back")}};
        if (!inspecting_) return {{Act::Ok, tr("ver", "look")}, {Act::Back, tr("voltar", "back")}};
        return {{Act::Edit, tr("apagar", "delete")}, {Act::Left, tr("girar", "spin")}, {Act::Back, tr("voltar", "back")}};
    }

    void draw_ask(App& app, Canvas& c) {
        const GameSaves& g = chosen();
        if (row_ >= int(g.saves.size())) return;
        const Save& s = g.saves[size_t(row_)];
        ask_.draw(app, c, tr("apagar este save?", "delete this save?"), g.name + "  //  " + name_of(s) + tr(": some de vez", ": gone for good"),
                  g.saves.size() > 1 ? tr("os outros saves e o jogo ficam", "the other saves and the game stay") : tr("o jogo fica na biblioteca", "the game stays in the library"), [&](Canvas& on, const Rect& r) {
                      const Image& picture = thing(app, at_).rest(kSee, kWidest);
                      on.blend(picture, r.cx() - picture.w / 2, r.cy() - picture.h / 2);
                  });
    }

    Entrance entrance_;
    Still back_;
    Spots::Kept back_spots_;
    std::future<std::vector<GameSaves>> coming_;
    std::vector<GameSaves> found_, all_;  // all_ includes the simulated ones.
    bool fake_ = false;
    std::vector<Item> items_;
    std::map<std::string, Image> thumbs_;
    int at_ = 0, columns_ = 5, seen_ = 2;
    float time_ = 0, held_ = 0, came_ = 0, scroll_ = 0, spin_ = 0;
    ListRoll roll_;
    unsigned arrived_ = 0;
    EdgeMelt melt_, list_melt_;
    Canvas layer_;
    bool inspecting_ = false;
    int taken_ = 0;
    float open_ = 0;
    Canvas facts_;
    Rect from_{};
    Model big_;
    Image big_now_;
    int big_of_ = -1, big_made_ = -1;
    Image face_;
    bool worn_ = false;
    int row_ = 0, rows_seen_ = 4;
    float row_y_ = 0, list_ = 0;
    HoldAsk ask_;
};

}  // namespace

std::unique_ptr<Screen> make_saves(App& app) { return std::make_unique<SavesScreen>(app); }

}  // namespace catui
