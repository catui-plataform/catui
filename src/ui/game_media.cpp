#include "ui/game_media.hpp"

#include <algorithm>
#include <cmath>

#include "library/art.hpp"

namespace catui {
namespace {

constexpr Turn kTitleIn{0, 0.22f, 0.97f, 2};
constexpr int kFilesTop = 24;

}  // namespace

std::vector<fs::path> GameMedia::media_of(const Game& g) const { return to_wear_ ? art_of(g) : seen_of(g); }

bool GameMedia::open(App& app, bool to_wear) {
    to_wear_ = to_wear, page_ = Games, changes_ = app.library.changes(), art_ = app.library.art_changes();
    picker_.open(app, [this](const Game& g) { return !media_of(g).empty(); });
    if (picker_.empty()) return app.mixer.sfx("back"), app.alert(tr("seus jogos ainda não têm mídia", "your games have no media yet")), false;
    app.mixer.sfx("open");
    return true;
}

void GameMedia::refresh(App& app) {
    // A game may have received its first media. The picker handles changes to the library itself.
    if (art_ != app.library.art_changes()) picker_.refresh(app);
    changes_ = app.library.changes(), art_ = app.library.art_changes();
    if (page_ != Files) return;
    const Game* g = shown(app);
    if (!g) return void(page_ = Games);
    const std::vector<fs::path> before = files_;
    fill(*g);
    if (files_ != before) cells_.assign(files_.size(), {}), cell_ = std::min(cell_, std::max(0, int(files_.size()) - 1));
}

const Game* GameMedia::shown(App& app) const {
    const auto& games = app.library.games();
    const auto it = std::find_if(games.begin(), games.end(), [&](const Game& g) { return g.path == shown_; });
    return it == games.end() ? nullptr : &*it;
}

void GameMedia::fill(const Game& g) {
    files_.clear(), offers_.clear();
    for (const Offer& o : offers_of(g, ArtKind::Art)) files_.push_back(o.file), offers_.push_back(o);
    for (const fs::path& f : media_of(g))
        if (std::find(files_.begin(), files_.end(), f) == files_.end()) files_.push_back(f), offers_.push_back({});
}

void GameMedia::show(App& app, int game) {
    const Game& g = app.library.games()[size_t(game)];
    name_ = g.name, shown_ = g.path;
    fill(g);
    cells_.assign(files_.size(), {});
    app.library.list_gallery(g);
    page_ = Files, cell_ = 0, grid_.start(0), in_ = {};
    app.mixer.sfx("open");
}

GameMedia::Went GameMedia::act(App& app, Act a) {
    if (page_ == Games) {
        const GamePicker::Went went = picker_.act(app, a);
        if (went == GamePicker::Went::Chosen) show(app, picker_.chosen());
        return went == GamePicker::Went::Back ? Went::Back : Went::Stay;
    }
    const int n = int(files_.size());
    switch (a) {
        case Act::Back:
        case Act::Menu: return page_ = Games, picker_.enter(), app.mixer.sfx("back"), Went::Stay;
        case Act::Left:
        case Act::Right:
        case Act::Up:
        case Act::Down:
            if (const int to = grid_.go(a, cell_, n); n && to != cell_) cell_ = to, app.mixer.sfx("nav");
            return Went::Stay;
        case Act::Ok:
            if (!n) return Went::Stay;
            if (files_[size_t(cell_)].empty()) {
                if (const Game* g = shown(app)) app.library.download(*g, offers_[size_t(cell_)].id);
                return app.mixer.sfx("ok"), Went::Stay;
            }
            chosen_ = files_[size_t(cell_)];
            return Went::Chosen;
        default: return Went::Stay;
    }
}

void GameMedia::update(App& app, double dt) {
    in_.update(app.look, dt);
    if (changes_ != app.library.changes() || art_ != app.library.art_changes()) refresh(app);
    if (page_ == Games) return picker_.update(app, dt);
    grid_.update(cell_, dt);
}

std::vector<Hint> GameMedia::hints(App& app, const char* choose) const {
    if (page_ == Games) return picker_.hints(app, tr("abrir", "open"));
    const bool offer = cell_ < int(files_.size()) && files_[size_t(cell_)].empty();
    return {{Act::Ok, offer ? tr("baixar", "download") : choose}, {Act::Back, tr("voltar", "back")}};
}

void GameMedia::draw(App& app, Canvas& c, const Rect& r, const Mark& mark, const std::string& count, MediaGrid::Size size, int margin) {
    if (page_ == Games) picker_.draw(app, c, r, {}, margin);
    else draw_files(app, c, r, mark, count, size, margin);
}

void GameMedia::draw_files(App& app, Canvas& c, const Rect& r, const Mark& mark, const std::string& count, MediaGrid::Size size, int margin) {
    const Theme& t = app.theme();
    in_.piece(c, {r.x, r.y - 2, r.w, 12}, kTitleIn, [&](Canvas& on) {
        const int room = r.w - 10 - Canvas::text_width(count);
        on.text(r.x, r.y, ellipsis(name_, room, Font::Big), t.text, Font::Big);
        if (!count.empty()) on.text(r.right() - 2 - Canvas::text_width(count), r.y + 3, count, t.dim);
    });
    auto cell = [&](int i, const Rect& at, float near) {
        const fs::path& file = files_[size_t(i)];
        const Offer& o = offers_[size_t(i)];
        Media alone;
        alone.files = {file.empty() ? o.thumb : file};
        if (!alone.files[0].empty()) tiles_.draw_media(app, c, cells_[size_t(i)], alone, at, 4, near);
        else c.fill_round(at, mix(t.panel_light, t.panel, 0.35f), 4);
        if (file.empty()) draw_download(app, c, at, shown(app) && app.library.downloading(*shown(app), o.id));
    };
    grid_.draw(app, c, {r.x, r.y + kFilesTop, r.w, r.h - kFilesTop}, int(files_.size()), cell_, size, margin, [this](App&, int i) { cell_ = i; }, cell,
               [&](int i) { return mark && !files_[size_t(i)].empty() ? mark(files_[size_t(i)]) : std::string(); });
}

}  // namespace catui
