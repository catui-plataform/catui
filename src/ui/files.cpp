#include "ui/files.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <future>
#include <map>
#include <set>

#include "library/art.hpp"
#include "library/library.hpp"
#include "ui/entrance.hpp"
#include "ui/file_popups.hpp"
#include "ui/game_edit.hpp"
#include "ui/media_thing.hpp"
#include "ui/tiles.hpp"
#include "ui/widgets.hpp"
#include "ui/words.hpp"

namespace catui {
namespace {

constexpr Color kFilesColor = rgb(0xffb320);
constexpr int kMargin = 12, kGap = 6, kTop = 42, kSide = 144, kNarrowSide = 40, kRow = 30, kHead = 21, kCellH = 116, kPlace = 24, kDevice = 28;
constexpr int kNames = 520, kSlim = 300;  // Canvas widths under which the names of the places, then the places, are hidden.
constexpr size_t kFoundMost = 500;

constexpr const char* kUp[7] = {"....#....", "...###...", "..#.#.#..", ".#..#..#.", "....#....", "....#....", "....#...."};
[[maybe_unused]] constexpr const char* kHouse[7] = {"....#....", "...###...", "..#####..", ".#######.", "..#...#..", "..#.#.#..", "..###.#.."};
constexpr const char* kDisk[7] = {"#########", "#.......#", "#.......#", "#########", "#.......#", "#.....#.#", "#########"};
constexpr const char* kStick[7] = {"...###...", "...#.#...", ".#######.", ".#.....#.", ".#.....#.", ".#.....#.", ".#######."};
constexpr const char* kCard[7] = {".#####...", ".#.#.##..", ".#.#.#.#.", ".#.....#.", ".#.....#.", ".#.....#.", ".#######."};
constexpr const char* kCut[7] = {"#.....#..", ".#...#...", "..#.#....", "...#.....", ".##.##...", "#..#..#..", ".##.##..."};
constexpr const char* kPaste[7] = {"..###....", "#######..", "#.....#..", "#.###.#..", "#.....#..", "#.###.#..", "#######.."};
constexpr const char* kNewFolder[7] = {"####.....", "#..#####.", "#.......#", "#...#...#", "#..###..#", "#...#...#", "#########"};
constexpr const char* kZip[7] = {"####.....", "#..#####.", "#...#...#", "#....#..#", "#...#...#", "#....#..#", "#########"};
constexpr const char* kText[7] = {".#####...", ".#...##..", ".#....#..", ".#.##.#..", ".#....#..", ".#.##.#..", ".######.."};
constexpr const char* kSearch[7] = {"..###....", ".#...#...", ".#...#...", ".#...#...", "..###....", ".....##..", "......##."};
constexpr const char* kSort[7] = {"..#...#..", ".###..#..", "#.#.#.#..", "..#...#..", "..#.#.#.#", "..#..###.", "......#.."};
constexpr const char* const* kPlay = mask::play;
constexpr const char* kFilm[7] = {"..#......", "..###....", "..#####..", "..######.", "..#####..", "..###....", "..#......"};
constexpr const char* kCheck[7] = {".......#.", "......##.", ".#...##..", ".##.##...", "..###....", "...#.....", "........."};
constexpr const char* kSmallCheck[7] = {".......", "......#", ".....##", "#...##.", "##.##..", ".###...", "..#...."};

enum class Kind { Folder, Game, Picture, Song, Film, Zip, Save, Bios, Text, Other };
struct KindLook {
    const char *pt, *en;
    const char* const* icon;
    Color color;
    int thing;  // In assets/sprites/files (art/tools/make_files.py). A folder has two: back and front.
};
const KindLook& look_of(Kind k) {
    static const KindLook all[] = {
        {"pasta", "folder", mask::folder, rgb(0xe0951a), 0}, {"jogo", "game", mask::pad, rgb(0x2f9e55), 19},   {"imagem", "picture", mask::picture, rgb(0x2b8fe0), 12},
        {"música", "song", mask::note, rgb(0xd1468f), 13},   {"vídeo", "video", kFilm, rgb(0xc23b4e), 14},     {"pacote", "package", kZip, rgb(0x8a5fd6), 15},
        {"save", "save", mask::save, rgb(0x5f63e0), 16},     {"bios", "bios", mask::chip, rgb(0xd6573a), 17}, {"texto", "text", kText, rgb(0x697187), 18},
        {"arquivo", "file", kText, rgb(0x4b5264), 19}};
    return all[size_t(k)];
}
// The two frames of a folder, by what is inside.
int folder_thing(Kind inside) {
    switch (inside) {
        case Kind::Game: return 2;
        case Kind::Picture: return 4;
        case Kind::Song: return 6;
        case Kind::Save: return 8;
        case Kind::Film: return 10;
        default: return 0;
    }
}

struct Row {
    FileEntry e;
    Kind kind = Kind::Other;
    const System* system = nullptr;
    Kind inside = Kind::Other;  // What most of a folder is.
    std::vector<std::pair<fs::path, const System*>> peek;  // Null for a picture.
    std::string key;
};

Kind kind_of(const fs::path& file, const System*& system) {
    static const std::map<std::string, Kind> kKnown = {
        {".gif", Kind::Picture}, {".webp", Kind::Picture}, {".mp3", Kind::Song}, {".ogg", Kind::Song}, {".wav", Kind::Song}, {".flac", Kind::Song}, {".m4a", Kind::Song}, {".mp4", Kind::Film}, {".mkv", Kind::Film}, {".webm", Kind::Film},
        {".avi", Kind::Film}, {".mov", Kind::Film}, {".zip", Kind::Zip},  {".srm", Kind::Save},  {".sav", Kind::Save}, {".state", Kind::Save}, {".mcr", Kind::Save}, {".mcd", Kind::Save}, {".ps2", Kind::Save}, {".gci", Kind::Save}};
    const std::string extension = lower(file.extension().string()), name = lower(file.stem().string());
    if (is_picture(file)) return Kind::Picture;
    if (const auto it = kKnown.find(extension); it != kKnown.end()) return it->second;
    if ((extension == ".bin" || extension == ".rom") && (name.find("bios") != std::string::npos || name.starts_with("scph"))) return Kind::Bios;
    if ((system = system_of(file))) return Kind::Game;
    return is_text(file) ? Kind::Text : Kind::Other;
}

Row row_of(FileEntry e) {
    Row r;
    r.key = search_key(e.name);
    if (!e.folder) r.kind = kind_of(e.path, r.system);
    else {
        r.kind = Kind::Folder;
        std::map<Kind, int> many;
        for (const fs::path& p : e.some) {
            const System* s = nullptr;
            if (p.extension().empty()) continue;
            const Kind k = kind_of(p, s);
            if (k != Kind::Other && k != Kind::Text) ++many[k];
            if ((k == Kind::Picture || k == Kind::Game) && r.peek.size() < 2) r.peek.push_back({p, s});
        }
        const auto most = std::max_element(many.begin(), many.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        if (most != many.end()) r.inside = most->first;
    }
    r.e = std::move(e);
    return r;
}

struct Loaded {
    bool read = true;
    std::vector<Row> rows;
};
using Stop = std::shared_ptr<std::atomic<bool>>;

Loaded load(const fs::path& folder, bool trash, const std::string& query, bool games, const Stop& stop) {
    Loaded out;
    std::vector<FileEntry> all;
    if (trash) all = list_trash();
    else if (query.empty() && !games) out.read = list_folder(folder, all);
    else
        all = search_files(folder, [&](const fs::path& p) {
            const System* s = nullptr;
            return games ? kind_of(p, s) == Kind::Game : search_key(p.filename().string()).find(query) != std::string::npos;
        }, kFoundMost, *stop);
    for (FileEntry& e : all) {
        if (*stop) break;
        out.rows.push_back(row_of(std::move(e)));
    }
    return out;
}

std::string many_text(size_t n) { return std::to_string(n) + (n == 1 ? tr(" item", " item") : tr(" itens", " items")); }

std::string day_text(int64_t at) {
    if (at <= 0) return "";
    static constexpr const char* kMonths[2][12] = {{"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"}, {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"}};
    const std::time_t then = std::time_t(at), now = std::time(nullptr), before = now - 24 * 3600;
    const std::tm a = *std::localtime(&then), b = *std::localtime(&now), y = *std::localtime(&before);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return tr("hoje", "today");
    if (a.tm_year == y.tm_year && a.tm_yday == y.tm_yday) return tr("ontem", "yesterday");
    const std::string month = kMonths[!portuguese()][a.tm_mon];
    if (a.tm_year != b.tm_year) return month + " " + std::to_string(a.tm_year + 1900);
    return portuguese() ? std::to_string(a.tm_mday) + " " + month : month + " " + std::to_string(a.tm_mday);
}

struct Place {
    std::string name;
    const char* const* icon;
    fs::path root;
    bool device = false, trash = false;
    uint64_t size = 0, free = 0;
};

enum Order { ByName, ByDate, BySize, ByKind, kOrders };
const char* order_name(int order) {
    static constexpr const char* kNames[kOrders][2] = {{"nome", "name"}, {"data", "date"}, {"tamanho", "size"}, {"tipo", "type"}};
    return tr(kNames[order][0], kNames[order][1]);
}

struct Undo {
    std::vector<std::pair<fs::path, fs::path>> moved;  // Where each was and where it is.
    std::vector<fs::path> made, trashed;
    bool empty() const { return moved.empty() && made.empty() && trashed.empty(); }
};

class FilesScreen final : public Screen {
public:
    FilesScreen(App& app, std::optional<FileWanted> wanted, const fs::path& folder = {}, const fs::path& focus = {}) : wanted_(std::move(wanted)) {
        things_.load("sprites/files");
        find_places(app);
        if (wanted_) {
            std::string one;
            for (const char c : wanted_->extensions + ";")
                if (c == ';') extensions_.insert("." + one), one.clear();
                else one += c;
            all_kinds_ = wanted_->extensions.empty() || wanted_->extensions == "*";
        }
        fs::path from = wanted_ ? start_of() : !folder.empty() ? folder : places_.front().root;
        std::error_code ec;
        while (!fs::is_directory(from, ec) && from.has_relative_path()) from = from.parent_path();
        go(app, from, focus);
    }
    ~FilesScreen() override { *stop_ = *count_stop_ = *weigh_stop_ = true; }

    const char* name() const override { return "files"; }
    const char* music() const override { return "home"; }
    bool backdrop() const override { return true; }
    // A game opened from here comes back here.
    Json place() const override { return in_trash() ? Json() : Json(Json::Object{{"screen", "files"}, {"folder", folder_.string()}}); }
    bool views() const override { return true; }
    bool takes_areas() const override { return true; }
    bool typing() const override { return words_.is_open() || edit_.typing(); }
    bool busy() const override { return actions_.is_open() || ask_.is_open() || edit_.is_open() || view_.is_open() || words_.is_open() || erase_.is_open(); }
    // The right button opens the actions of a file.
    bool goes_back() const override { return busy(); }

    void act(App& app, Act a) override {
        ++state_;
        if (erase_.act(app, a)) return;
        if (words_.is_open()) return words_.act(app, a);
        if (ask_.is_open()) return ask_.act(app, a);
        if (view_.is_open()) {
            view_.act(app, a);
            return focus_on(view_.file());
        }
        if (edit_.is_open()) return edit_.act(app, a);
        if (actions_.is_open()) return actions_.act(app, a);
        const int n = int(shown_.size()), columns = grid(app) ? columns_ : 1, page = std::max(1, seen_ - 1) * columns;
        int to = at_;
        switch (a) {
            case Act::Up: to = at_ - columns; break;
            case Act::Down: to = grid(app) && at_ / columns < (n - 1) / columns ? std::min(at_ + columns, n - 1) : at_ + columns; break;
            case Act::Left: to = columns > 1 ? (at_ % columns ? at_ - 1 : at_) : std::max(0, at_ - page); break;
            case Act::Right: to = columns > 1 ? (at_ % columns < columns - 1 ? at_ + 1 : at_) : std::min(n - 1, at_ + page); break;
            case Act::PrevPage: return step(app, -1);
            case Act::NextPage: return step(app, 1);
            case Act::Ok: return open(app);
            case Act::Back: return back(app);
            case Act::Menu: return wanted_ ? void() : app.dock.open(app);
            case Act::Notices: return open_menu(app);
            case Act::Edit: return mark(app, at_);
            case Act::View: return app.settings.files_grid = !app.settings.files_grid, keep(app), scroll_ = 0, app.mixer.sfx("page");
            case Act::Copy: return hold(app, false);
            case Act::Paste: return paste(app);
            case Act::NextArea: return wanted_ && wanted_->folder ? choose(app, aimed_folder()) : paste(app);
            case Act::PrevArea: return undo(app);
            default: return;
        }
        if (to < 0 || to >= n || to == at_) return;
        at_ = to, held_ = 0, app.mixer.sfx(columns == 1 && (a == Act::Left || a == Act::Right) ? "page" : "nav");
    }

    void update(App& app, double dt) override {
        const float d = float(dt);
        entrance_.update(app.look, dt), time_ += d, held_ += d, came_ += d;
        if (coming_.valid() && coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) take(app, coming_.get());
        std::erase_if(old_, [](std::future<Loaded>& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
        if (auto r = app.file_job.take()) finish(app, *r);
        if (app.visible && time_ >= look_next_) look_again(app);
        if (!wanted_ && !app.input.dropped.empty() && !busy())
            if (const fs::path file = std::exchange(app.input.dropped, {}); !in_trash()) start(app, {FileTask::Copy, FileTask::KeepBoth, {file}, folder_});
        if (arrived_ != app.art.arrived()) arrived_ = app.art.arrived(), thumbs_.clear(), games_.clear(), ++state_;
        if (const unsigned now = app.library.changes() + app.library.art_changes() + app.art.chosen(); changes_ != now) changes_ = now, thumbs_.clear(), games_.clear(), ++state_;
        if (edit_.take_changed()) thumbs_.clear(), games_.clear(), ++state_;
        const int columns = grid(app) ? columns_ : 1, line = at_ / columns;
        scroll_ = follow(scroll_, roll_.to(at_, std::clamp(scroll_, float(line - seen_ + 1), float(line))), dt, 16);
        if (const Span place = span_of(place_); place.bottom > place.top)
            side_scroll_ = follow(side_scroll_, side_roll_.to(place_, std::clamp(side_scroll_, float(std::min(place.top, place.bottom - side_h_)), float(place.top))), dt, 16);
        lit_ = follow(lit_, float(at_), dt, 26);
        for (auto& [path, thing] : games_) thing.update(focus() && focus()->e.path == path, dt);
        if (weighing_.valid() && weighing_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) weighed(weighing_.get());
        count_games(app);
        actions_.update(dt), ask_.update(dt), view_.update(dt), words_.update(app, dt), edit_.update(app, dt);
        if (erase_.update(app, dt)) erase(app, std::exchange(erasing_, {}));
    }

    void draw(App& app, Canvas& c) override {
        const int up = wanted_ ? 0 : app.player_bubble.above(), foot = hints_height(app);
        const int side = c.w() >= kNames ? kSide : c.w() >= kSlim ? kNarrowSide : 0, x = kMargin + side + (side ? kGap : 0);
        const Rect path{x, 8 - up, c.w() - kMargin - x, 28}, places{kMargin, kTop, side, c.h() - kTop - foot - 12}, main{x, kTop, path.w, places.h}, hints{kMargin, c.h() - 6 - foot, c.w() - 2 * kMargin, foot};
        // Only the item in focus moves, so the rest is kept.
        apart_ = entrance_.done() && came_ > 0.5f && std::fabs(lit_ - float(at_)) < 0.01f && !coming_.valid() && !shown_.empty() && focus_whole(app, main);
        Still::Key key;
        if (apart_)
            key = {c.w(), c.h(), app.settings.dark, app.look.version, int(std::hash<std::string>{}(app.settings.tint)), portuguese(), app.input.using_gamepad(), app.input.touching(),
                   int(std::hash<std::string>{}(app.input.prompt(Act::Back))), up, state_, at_, int(std::lround(scroll_ * float(grid(app) ? kCellH : kRow))), int(std::lround(side_scroll_)), busy(), !undo_.empty(), games_in_,
                   int(app.file_hand.files.size()), app.file_hand.cut};
        app.spots.still(back_, back_spots_, c, key, [&] {
            draw_pattern(app, c);
            entrance_.piece(c, {0, 0, c.w(), kTop}, turn::player, [&](Canvas& on) {
                if (side) draw_title(app, on, {kMargin, 8 - up, side, 28});
                draw_path(app, on, path);
            });
            if (side) entrance_.piece(c, places.grown(10), turn::menu, [&](Canvas& on) { draw_places(app, on, places); });
            entrance_.piece(c, main.grown(10), turn::panel, [&](Canvas& on) { draw_main(app, on, main); });
            entrance_.piece(c, hints.grown(6), turn::actions, [&](Canvas& on) { draw_foot(app, on, hints); });
        });
        if (apart_) draw_item(app, c, aim_, at_);
        if (app.file_job.running()) draw_job(app, c, main);
        actions_.draw(app, c), edit_.draw(app, c), ask_.draw(app, c), view_.draw(app, c), words_.draw(app, c);
        erase_.draw(app, c, tr("apagar de vez?", "delete for good?"), erase_text_, tr("isso não tem volta", "this can't be undone"),
                    [&](Canvas& on, const Rect& r) { on.fill_round(r, rgb(0xc23b4e), 10), draw_mask(on, mask::trash, r.cx(), r.cy(), 3, brand::cream); });
        draw_opening(app, c, entrance_.time());
    }

private:
    bool grid(const App& app) const { return app.settings.files_grid; }
    // The picker also opens in the first steps, before there is a profile to save.
    static void keep(App& app) {
        if (app.settings.inside) app.settings.save();
    }
    const Row* focus() const { return at_ < int(shown_.size()) ? &rows_[size_t(shown_[size_t(at_)])] : nullptr; }
    bool searching() const { return only_games_ || !query_.empty(); }
    bool in_trash() const { return places_[size_t(place_)].trash; }
    // The marked ones, or the one in focus.
    std::vector<fs::path> chosen() const {
        std::vector<fs::path> out;
        for (const int i : shown_)
            if (marks_.count(rows_[size_t(i)].e.path)) out.push_back(rows_[size_t(i)].e.path);
        if (out.empty() && focus()) out.push_back(focus()->e.path);
        return out;
    }
    std::vector<std::string> names_of(const std::vector<fs::path>& files) const {
        std::vector<std::string> out;
        for (const Row& r : rows_)
            if (std::find(files.begin(), files.end(), r.e.path) != files.end()) out.push_back(r.e.name);
        return out;
    }
    void focus_on(const fs::path& file) {
        for (size_t i = 0; i < shown_.size(); ++i)
            if (rows_[size_t(shown_[i])].e.path == file) at_ = int(i);
    }

    fs::path start_of() const {
        fs::path from = wanted_->from;
        if (const auto it = last_folder().find(wanted_->kind); it != last_folder().end()) from = it->second;
        else if (!wanted_->folder && from == home_dir())
            if (const fs::path likely = user_folder(extensions_.count(".png") ? UserFolder::Pictures : UserFolder::Downloads); !likely.empty()) from = likely;
        return from;
    }
    // Where something of this kind was last chosen.
    static std::map<std::string, fs::path>& last_folder() {
        static std::map<std::string, fs::path> all;
        return all;
    }

    void find_places(App& app) {
        ++state_;
        const fs::path root = places_.empty() ? fs::path() : places_[size_t(place_)].root;
        places_.clear();
        std::error_code ec;
        auto add = [&](std::string name, const char* const* icon, const fs::path& at) {
            if (at.empty() || !fs::is_directory(at, ec) || std::any_of(places_.begin(), places_.end(), [&](const Place& p) { return p.root == at; })) return;
            places_.push_back({std::move(name), icon, at});
        };
        const auto& games = app.settings.game_folders;
        for (size_t i = 0; i < std::min<size_t>(games.size(), 3); ++i) add(i ? games[i].filename().string() : tr("jogos", "games"), mask::pad, games[i]);
        if (games.empty()) add(tr("jogos", "games"), mask::pad, home_dir() / "roms");
        add("downloads", mask::import, user_folder(UserFolder::Downloads));
        add(tr("imagens", "pictures"), mask::picture, user_folder(UserFolder::Pictures));
        add(tr("músicas", "music"), mask::note, user_folder(UserFolder::Music));
        add(tr("vídeos", "videos"), kFilm, user_folder(UserFolder::Videos));
        if (app.settings.inside) add("saves", mask::save, profile_data_dir() / "saves");
#ifndef __ANDROID__
        add(tr("pessoal", "home"), kHouse, home_dir());
#endif
        for (const Volume& v : volumes()) {
            const std::string name = v.name.empty() ? tr("aparelho", "device") : v.name;
            if (std::any_of(places_.begin(), places_.end(), [&](const Place& p) { return p.root == v.root; })) continue;
            places_.push_back({name, v.kind == Volume::Card ? kCard : v.kind == Volume::Stick ? kStick : kDisk, v.root, true, false, v.size, v.free});
        }
        if (!wanted_) places_.push_back({tr("lixeira", "trash"), mask::trash, {}, true, true});
        place_ = 0;
        for (size_t i = 0; i < places_.size(); ++i)
            if (places_[i].root == root) place_ = int(i);
    }
    // The current one while it still fits, else the closest.
    int place_of(const fs::path& folder) const {
        if (!in_trash() && is_within(folder, places_[size_t(place_)].root)) return place_;
        int best = place_;
        size_t longest = 0;
        for (size_t i = 0; i < places_.size(); ++i)
            if (const Place& p = places_[i]; !p.trash && is_within(folder, p.root) && p.root.native().size() >= longest) best = int(i), longest = p.root.native().size();
        return best;
    }

    void go(App& app, const fs::path& folder, const fs::path& focus = {}) {
        place_ = place_of(folder), folder_ = folder, query_.clear(), only_games_ = false;
        fresh(), read(app, focus);
    }
    void go_place(App& app, int i) {
        if (i == place_ && !searching() && (places_[size_t(i)].trash || folder_ == places_[size_t(i)].root)) return;
        place_ = i, folder_ = places_[size_t(i)].root, query_.clear(), only_games_ = false, app.mixer.sfx("page");
        fresh(), read(app);
    }
    void step(App& app, int way) { go_place(app, (place_ + way + int(places_.size())) % int(places_.size())); }
    void fresh() { ++state_, marks_.clear(), at_ = 0, scroll_ = lit_ = 0, held_ = 0, came_ = 0, rows_.clear(), shown_.clear(), games_.clear(), thumbs_.clear(), roll_.reset(); }

    void read(App& app, const fs::path& focus = {}) {
        want_ = focus, *stop_ = true, stop_ = std::make_shared<std::atomic<bool>>(false);
        std::error_code ec;
        folder_time_ = fs::last_write_time(folder_, ec), look_next_ = time_ + 2;
        // Not waited for: a slow drive would stop the interface.
        if (coming_.valid()) old_.push_back(std::move(coming_));
        auto job = [folder = folder_, trash = in_trash(), query = search_key(query_), games = only_games_, stop = stop_] { return load(folder, trash, query, games, stop); };
        if (app.visible) coming_ = std::async(std::launch::async, std::move(job));
        else take(app, job());
    }
    void again(App& app, const fs::path& focus = {}) { read(app, !focus.empty() ? focus : this->focus() ? this->focus()->e.path : fs::path()); }
    void take(App& app, Loaded got) {
        rows_ = std::move(got.rows), readable_ = got.read, thumbs_.clear();
        for (auto it = marks_.begin(); it != marks_.end();)
            it = std::any_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.e.path == *it; }) ? std::next(it) : marks_.erase(it);
        arrange(app, std::exchange(want_, {}));
    }
    // Something else may have written to the folder, or a drive may have been plugged in.
    void look_again(App& app) {
        look_next_ = time_ + 2;
        if (busy() || coming_.valid() || app.file_job.running()) return;
        const auto now = volumes();
        if (size_t(std::count_if(places_.begin(), places_.end(), [](const Place& p) { return p.device && !p.trash; })) != now.size()) {
            find_places(app);
            std::error_code ec;
            if (!in_trash() && !fs::is_directory(folder_, ec)) return go(app, places_.front().root);
            place_ = in_trash() ? place_ : place_of(folder_);
        }
        std::error_code ec;
        if (!in_trash() && !searching() && fs::last_write_time(folder_, ec) != folder_time_ && !ec) again(app);
    }
    bool fits(const Row& r) const {
        if (!wanted_ || r.e.folder) return true;
        return !wanted_->folder && (all_kinds_ || extensions_.count(lower(r.e.path.extension().string())));
    }
    void arrange(App& app, const fs::path& focus) {
        ++state_;
        const fs::path was = !focus.empty() ? focus : this->focus() ? this->focus()->e.path : fs::path();
        shown_.clear();
        for (size_t i = 0; i < rows_.size(); ++i)
            if ((app.settings.files_hidden || !rows_[i].e.hidden) && fits(rows_[i])) shown_.push_back(int(i));
        std::sort(shown_.begin(), shown_.end(), [&](int x, int y) {
            const Row &a = rows_[size_t(x)], &b = rows_[size_t(y)];
            if (a.e.folder != b.e.folder) return a.e.folder;
            switch (app.settings.files_order) {
                case ByDate: if (a.e.time != b.e.time) return a.e.time > b.e.time; break;
                case BySize: if (a.e.bytes != b.e.bytes) return a.e.bytes > b.e.bytes; break;
                case ByKind: if (a.kind != b.kind) return a.kind < b.kind; break;
                default: break;
            }
            return a.key != b.key ? a.key < b.key : a.e.name < b.e.name;
        });
        at_ = std::clamp(at_, 0, std::max(0, int(shown_.size()) - 1));
        if (!was.empty()) focus_on(was);
        lit_ = float(at_);
    }
    static const Game* game_of(App& app, const Row& row) { return row.system ? &app.library.meet(row.e.path, *row.system) : nullptr; }

    void back(App& app) {
        if (!marks_.empty()) return marks_.clear(), app.mixer.sfx("back");
        if (searching()) return go(app, folder_), app.mixer.sfx("back");
        if (!in_trash() && folder_ != places_[size_t(place_)].root) return up(app);
        app.mixer.sfx("back");
        if (wanted_) end_choosing("");
        else app.mixer.bite(""), app.show(make_settings(app, "system", "files"));
    }
    void up(App& app) {
        if (in_trash() || !folder_.has_relative_path()) return app.mixer.sfx("back");
        app.mixer.sfx("back"), go(app, folder_.parent_path(), fs::path(folder_));
    }
    void mark(App& app, int i) {
        ++state_;
        if (i >= int(shown_.size())) return;
        const fs::path& p = rows_[size_t(shown_[size_t(i)])].e.path;
        if (!marks_.erase(p)) marks_.insert(p);
        app.mixer.sfx("nav");
    }
    void mark_all(App& app) {
        ++state_;
        const bool all = marks_.size() >= shown_.size();
        marks_.clear();
        if (!all)
            for (const int i : shown_) marks_.insert(rows_[size_t(i)].e.path);
        app.mixer.sfx("ok");
    }

    void choose(App& app, const fs::path& path) {
        last_folder()[wanted_->kind] = wanted_->folder ? path : path.parent_path();
        app.mixer.sfx("ok"), end_choosing(path.string());
    }
    fs::path aimed_folder() const { return focus() && focus()->e.folder ? focus()->e.path : folder_; }

    void open(App& app) {
        const Row* r = focus();
        if (!r) return app.mixer.sfx("back");
        const fs::path file = r->e.path;
        if (in_trash()) return restore(app, chosen());
        if (r->e.folder) return app.mixer.sfx("ok"), go(app, fs::path(file));
        if (wanted_) return choose(app, file);
        if (FileView::opens(file)) {
            std::vector<fs::path> all;
            for (const int i : shown_)
                if (const Row& one = rows_[size_t(i)]; one.kind == r->kind && FileView::opens(one.e.path)) all.push_back(one.e.path);
            return view_.open(app, std::move(all), file);
        }
        switch (r->kind) {
            case Kind::Zip: return start(app, {FileTask::Unzip, FileTask::KeepBoth, {file}, folder_});
            case Kind::Game:
                return Launching::go(app, game_of(app, *r));
            case Kind::Song: return app.mixer.bite(playing_ == file ? "" : file.string()), void(playing_ = playing_ == file ? fs::path() : file);
            default: break;
        }
#ifdef __ANDROID__
        open_menu(app);
#else
        app.mixer.sfx("ok"), open_folder(file);
#endif
    }

    void open_menu(App& app) {
        const Row* r = focus();
        const std::vector<fs::path> files = chosen();
        const size_t n = files.size();
        const Game* game = n == 1 && r && !in_trash() ? game_of(app, *r) : nullptr;
        const int listed = game ? app.library.index_of(r->e.path) : -1;
        describe(app, files);
        std::vector<FileActions::Item>& all = actions_.items;
        all.clear();
        auto add = [&](const char* const* icon, const char* text, std::function<void()> run, bool danger = false) { all.push_back({icon, text, std::move(run), nullptr, danger}); };
        if (in_trash()) {
            if (n) {
                add(mask::undo, tr("restaurar", "restore"), [=, this, &app] { restore(app, files); });
                add(kCheck, tr("marcar tudo", "select all"), [this, &app] { mark_all(app); });
            }
        } else {
            if (n == 1) add(game ? kPlay : look_of(r->kind).icon, game ? tr("jogar", "play") : tr("abrir", "open"), [this, &app] { open(app); });
            if (n) {
                add(mask::pencil, tr("renomear", "rename"), [=, this, &app] { rename(app, files); });
                add(mask::copy, tr("copiar", "copy"), [this, &app] { hold(app, false); });
                add(kCut, tr("recortar", "cut"), [this, &app] { hold(app, true); });
            }
            if (!app.file_hand.files.empty()) add(kPaste, tr("colar aqui", "paste here"), [this, &app] { paste(app); });
            if (listed >= 0 && !wanted_) add(mask::sliders, tr("editar jogo", "edit game"), [=, this, &app] { edit_.open(app, listed, files[0], app.library.games()[size_t(listed)].name, 1, 1), app.mixer.sfx("open"); });
            if (game && listed < 0 && !wanted_) add(mask::store, tr("pôr na biblioteca", "add to the library"), [=, this, &app] { add_to_library(app, files); });
            if (n == 1 && r->e.folder && !wanted_ && !game_folder(app, r->e.path)) add(mask::pad, tr("usar pra jogos", "use for games"), [=, this, &app] { use_for_games(app, files[0]); });
            if (n) {
                add(mask::layers, tr("duplicar", "duplicate"), [=, this, &app] { start(app, {FileTask::Copy, FileTask::KeepBoth, files, folder_}); });
                add(kZip, tr("juntar num zip", "make a zip"), [=, this, &app] { ask_zip(app, files); });
                add(mask::info, tr("propriedades", "properties"), [=, this, &app] { facts(app, files); });
                add(kCheck, tr("marcar tudo", "select all"), [this, &app] { mark_all(app); });
            }
            add(kNewFolder, tr("nova pasta", "new folder"), [this, &app] { new_folder(app); });
            add(kSearch, tr("buscar aqui", "search here"), [this, &app] { search(app); });
            if (!only_games_) add(mask::pad, tr("só os jogos daqui", "only the games here"), [this, &app] { query_.clear(), only_games_ = true, fresh(), read(app); });
        }
        if (!undo_.empty()) add(mask::undo, tr("desfazer", "undo"), [this, &app] { undo(app); });
        all.push_back({kSort, tr("ordem", "order"), [this, &app] { app.settings.files_order = (app.settings.files_order + 1) % kOrders, keep(app), arrange(app, {}); }, [&app] { return std::string(order_name(app.settings.files_order)); }});
        all.push_back({mask::eye, tr("ocultos", "hidden"), [this, &app] { app.settings.files_hidden = !app.settings.files_hidden, keep(app), arrange(app, {}); }, [&app] { return std::string(app.settings.files_hidden ? tr("sim", "yes") : tr("não", "no")); }});
        if (wanted_ && !wanted_->folder && !extensions_.count(".*"))
            all.push_back({mask::layers, tr("todos os tipos", "all types"), [this, &app] { all_kinds_ = !all_kinds_, arrange(app, {}); }, [this] { return std::string(all_kinds_ ? tr("sim", "yes") : tr("não", "no")); }});
        if (app.file_job.running()) add(mask::fast, tr("parar o que está fazendo", "stop what is running"), [&app] { app.file_job.stop(); }, true);
        if (n && !in_trash()) add(mask::trash, tr("apagar", "delete"), [=, this, &app] { ask_delete(app, files); }, true);
        if (n && in_trash()) {
            add(mask::trash, tr("apagar de vez", "delete for good"), [=, this, &app] { ask_erase(app, files); }, true);
            add(mask::trash, tr("esvaziar a lixeira", "empty the trash"), [this, &app] {
                std::vector<fs::path> every;
                for (const Row& one : rows_) every.push_back(one.e.path);
                ask_erase(app, every);
            }, true);
        }
        actions_.open(app);
    }
    // The picture, name and details at the top of the actions.
    void describe(App& app, const std::vector<fs::path>& files) {
        const Row* r = files.size() == 1 ? row_at(files[0]) : nullptr;
        actions_.picture = [this, &app, r = r ? std::optional<Row>(*r) : std::nullopt](Canvas& c, const Rect& at) { draw_tile(app, c, at, r ? &*r : nullptr, 0, 3); };
        if (r) return actions_.name = r->e.name, actions_.about = about(app, *r), void();
        uint64_t bytes = 0;
        for (const fs::path& f : files)
            if (const Row* one = row_at(f)) bytes += one->e.bytes;
        actions_.name = files.empty() ? (folder_.has_filename() ? folder_.filename().string() : places_[size_t(place_)].name) : many_text(files.size());
        actions_.about = files.empty() ? tr("esta pasta", "this folder") : bytes ? size_text(bytes) : "";
    }
    const Row* row_at(const fs::path& file) const {
        const auto it = std::find_if(rows_.begin(), rows_.end(), [&](const Row& r) { return r.e.path == file; });
        return it == rows_.end() ? nullptr : &*it;
    }
    // "SNES // Neon Race // 2.0 MB // hoje"
    static std::string about(App& app, const Row& row) {
        std::string out;
        if (const Game* g = game_of(app, row)) out = std::string(g->system->tag) + "  //  " + title_of(*g) + "  //  ";
        else out = std::string(tr(look_of(row.kind).pt, look_of(row.kind).en)) + "  //  ";
        return out + (row.e.folder ? many_text(size_t(std::max(0, row.e.items))) : size_text(row.e.bytes)) + "  //  " + day_text(row.e.time);
    }
    static const std::string& title_of(const Game& g) { return g.iidb_name.empty() ? g.name : g.iidb_name; }

    void hold(App& app, bool cut) {
        const std::vector<fs::path> files = chosen();
        if (files.empty() || in_trash()) return app.mixer.sfx("back");
        app.file_hand = {files, cut}, marks_.clear(), app.mixer.sfx("ok");
        app.alert(many_text(files.size()) + (cut ? tr(" pra mover: cole onde quiser", " to move: paste them anywhere") : tr(" pra copiar: cole onde quiser", " to copy: paste them anywhere")));
    }
    void paste(App& app) {
        if (app.file_hand.files.empty() || in_trash()) return;
        start(app, {app.file_hand.cut ? FileTask::Move : FileTask::Copy, FileTask::KeepBoth, app.file_hand.files, folder_});
    }
    void start(App& app, FileTask task) {
        if (app.file_job.running()) return app.mixer.sfx("back"), app.alert(tr("espere terminar a anterior", "wait for the last one to finish"));
        if (task.what == FileTask::Copy || task.what == FileTask::Move) {
            std::vector<std::string> same;
            std::error_code ec;
            for (const fs::path& f : task.files)
                if (f.parent_path() != task.to && fs::exists(task.to / f.filename(), ec)) same.push_back(f.filename().string());
            if (!same.empty()) {
                auto with = [this, &app, task](FileTask::Clash clash) {
                    return [this, &app, task, clash]() mutable { task.clash = clash, run(app, std::move(task)); };
                };
                const std::string text = tr("já tem com esse nome em ", "there is one by that name in ") + (task.to.has_filename() ? task.to.filename().string() : task.to.string());
                ask_.files = same, ask_.facts.clear(), ask_.picture = nullptr;
                return ask_.open(app, same.size() == 1 ? tr("esse já existe", "it already exists") : tr("esses já existem", "they already exist"), text,
                                 {{tr("manter os dois", "keep both"), with(FileTask::KeepBoth)}, {tr("substituir", "replace"), with(FileTask::Replace), true}, {tr("pular", "skip"), with(FileTask::Skip)}});
            }
        }
        run(app, std::move(task));
    }
    void run(App& app, FileTask task) {
        app.mixer.sfx("ok"), marks_.clear();
        app.file_job.start(std::move(task));
        if (!app.visible) app.file_job.wait();
    }
    void finish(App& app, const FileResult& r) {
        undo_ = {}, touched(app, folder_), touched(app, r.task.to);
        for (const auto& [from, to] : r.placed) touched(app, from);
        if (r.task.what == FileTask::Move) {
            // What was replaced can't come back.
            if (r.task.clash != FileTask::Replace) undo_.moved = r.placed;
            app.file_hand = {};
        } else
            for (const auto& [from, to] : r.placed) undo_.made.push_back(to);
        app.mixer.sfx(r.failed ? "back" : "ok"), app.alert(file_result_text(r));
        find_places(app), again(app, r.placed.empty() ? fs::path() : r.placed.front().second);
    }

    // The games of the library may not be the same.
    static void touched(App& app, const fs::path& p) {
        for (const fs::path& f : app.settings.game_folders)
            if (!p.empty() && (is_within(p, f) || is_within(f, p))) app.files_changed = true;
    }
    void changed(App& app, const std::string& text, Undo undo, const fs::path& focus = {}) {
        undo_ = std::move(undo), touched(app, in_trash() ? fs::path("/") : folder_), marks_.clear(), app.mixer.sfx("ok"), app.alert(text), again(app, focus);
    }
    void undo(App& app) {
        if (undo_.empty()) return;
        const Undo u = std::exchange(undo_, {});
        bool ok = true;
        std::error_code ec;
        for (auto it = u.moved.rbegin(); it != u.moved.rend(); ++it) {
            fs::create_directories(it->first.parent_path(), ec);
            if (fs::exists(it->first, ec)) ok = false;
            else fs::rename(it->second, it->first, ec), ok = ok && !ec;
        }
        fs::path placed;
        for (const fs::path& p : u.made) ok = trash_file(p, placed) && ok;
        for (const fs::path& p : u.trashed) ok = restore_file(p, placed) && ok;
        for (const auto& [from, to] : u.moved) touched(app, from), touched(app, to);
        touched(app, u.trashed.empty() ? folder_ : placed);
        app.mixer.sfx(ok ? "ok" : "back");
        app.alert(ok ? tr("desfeito", "undone") : tr("não deu pra desfazer tudo", "not everything could be undone"));
        again(app, u.moved.empty() ? placed : u.moved.front().first);
    }

    void rename(App& app, const std::vector<fs::path>& files) {
        const std::string now = files.size() > 1 ? "" : files[0].filename().string();
        words_.open(app, now, [this, &app, files](const std::string& text) {
            const std::string name = clean_file_name(text);
            if (name.empty()) return;
            Undo undo;
            std::error_code ec;
            for (size_t i = 0; i < files.size(); ++i) {
                const fs::path& f = files[i];
                const std::string end = fs::is_directory(f, ec) ? "" : f.extension().string();
                const fs::path to = f.parent_path() / (files.size() > 1 ? name + " " + std::to_string(i + 1) + end : name);
                if (to == f) continue;
                // Only the case may change, where the system doesn't tell them apart.
                if (fs::exists(to, ec) && !fs::equivalent(f, to, ec)) return changed(app, tr("já existe um com esse nome", "there is one by that name already"), std::move(undo), f);
                fs::rename(f, to, ec);
                if (ec) return changed(app, tr("não deu pra renomear", "it could not be renamed"), std::move(undo), f);
                undo.moved.push_back({f, to});
            }
            if (undo.moved.empty()) return;
            const fs::path first = undo.moved.front().second;
            changed(app, tr("renomeado", "renamed"), std::move(undo), first);
        }, tr("renomear", "rename"), files.size() > 1 ? tr("cada um ganha um número", "each one gets a number") : tr("nome", "name"));
    }
    void new_folder(App& app) {
        words_.open(app, "", [this, &app](const std::string& text) {
            const std::string name = clean_file_name(text);
            if (name.empty()) return;
            const fs::path to = free_name(folder_ / name);
            std::error_code ec;
            if (!fs::create_directory(to, ec)) return app.mixer.sfx("back"), app.alert(tr("não deu pra criar a pasta aqui", "the folder could not be made here"));
            changed(app, tr("pasta criada", "folder made"), {{}, {to}, {}}, to);
        }, tr("nova pasta", "new folder"), tr("nome", "name"));
    }
    void ask_zip(App& app, const std::vector<fs::path>& files) {
        const std::string now = (files.size() > 1 ? folder_ : files[0]).stem().string();
        words_.open(app, now, [this, &app, files](const std::string& text) {
            const std::string name = clean_file_name(text);
            if (!name.empty()) start(app, {FileTask::Zip, FileTask::KeepBoth, files, free_name(folder_ / (lower(name).ends_with(".zip") ? name : name + ".zip"))});
        }, tr("juntar num zip", "make a zip"), tr("nome", "name"));
    }
    void search(App& app) {
        words_.open(app, query_, [this, &app](const std::string& text) { query_ = search_key(text).empty() ? "" : text, only_games_ = false, fresh(), read(app); }, tr("buscar aqui", "search here"), tr("parte do nome", "a part of the name"), 40);
    }

    void ask_delete(App& app, const std::vector<fs::path>& files) {
        ask_.files = names_of(files), ask_.facts.clear(), ask_.picture = nullptr;
        ask_.open(app, tr("apagar ", "delete ") + many_text(files.size()) + "?", tr("da lixeira dá pra restaurar depois", "they can be restored from the trash later"),
                  {{tr("mandar pra lixeira", "move to the trash"), [=, this, &app] { trash(app, files); }}, {tr("apagar de vez", "delete for good"), [=, this, &app] { ask_erase(app, files); }, true}, {tr("cancelar", "cancel"), nullptr}});
    }
    void trash(App& app, const std::vector<fs::path>& files) {
        Undo undo;
        for (const fs::path& f : files)
            if (fs::path placed; trash_file(f, placed)) undo.trashed.push_back(placed);
        const size_t n = undo.trashed.size();
        const int next = at_;
        if (n) changed(app, tr("na lixeira: ", "in the trash: ") + many_text(n), std::move(undo));
        at_ = std::clamp(next, 0, std::max(0, int(shown_.size()) - 1));
        if (n < files.size()) app.mixer.sfx("back"), app.alert(tr("não deu pra mandar tudo pra lixeira", "not everything could go to the trash"));
    }
    void restore(App& app, const std::vector<fs::path>& files) {
        size_t n = 0;
        for (const fs::path& f : files)
            if (fs::path placed; restore_file(f, placed)) ++n;
        if (n < files.size()) app.mixer.sfx("back"), app.alert(tr("não deu pra restaurar tudo", "not everything could be restored")), again(app);
        else changed(app, tr("de volta ao lugar: ", "back in place: ") + many_text(n), {});
    }
    void ask_erase(App& app, const std::vector<fs::path>& files) {
        erasing_ = files;
        const auto names = names_of(files);
        erase_text_ = files.size() == 1 && !names.empty() ? names[0] : many_text(files.size());
        erase_.open(app);
    }
    void erase(App& app, const std::vector<fs::path>& files) {
        if (!files.empty()) start(app, {FileTask::Erase, FileTask::KeepBoth, files, {}});
    }

    static bool game_folder(const App& app, const fs::path& folder) {
        const auto& all = app.settings.game_folders;
        return std::any_of(all.begin(), all.end(), [&](const fs::path& f) { return is_within(folder, f); });
    }
    void use_for_games(App& app, const fs::path& folder) {
        app.settings.game_folders.push_back(folder), app.settings.save(), app.rescan(), app.mixer.sfx("ok"), find_places(app);
        place_ = place_of(folder_);
    }
    void add_to_library(App& app, const std::vector<fs::path>& files) {
        auto& folders = app.settings.game_folders;
        std::error_code ec;
        if (folders.empty()) folders.push_back(data_dir() / "roms"), fs::create_directories(folders.front(), ec), app.settings.save();
        start(app, {FileTask::Copy, FileTask::KeepBoth, files, folders.front()});
    }

    void facts(App& app, const std::vector<fs::path>& files) {
        const Row* r = row_at(files[0]);
        if (!r) return;
        const bool one = files.size() == 1;
        const Game* g = one ? game_of(app, *r) : nullptr;
        ask_.files = names_of(files), ask_.facts.clear(), ask_.picture = nullptr;
        if (one) ask_.picture = [this, &app, row = *r](Canvas& c, const Rect& at) { draw_tile(app, c, at, &row, 0, 4); };
        if (g) {
            ask_.facts = {{tr("jogo", "game"), title_of(*g)}, {tr("console", "console"), g->system->name}, {tr("roda com", "runs with"), g->runner() ? Library::runner_name(app.library.runner(*g)) : tr("falta o core", "the core is missing")},
                          {tr("na biblioteca", "in the library"), app.library.index_of(r->e.path) >= 0 ? tr("sim", "yes") : tr("não", "no")}};
        } else ask_.facts = {{tr("tipo", "type"), one ? tr(look_of(r->kind).pt, look_of(r->kind).en) : tr("vários", "several")}};
        ask_.facts.push_back({tr("tamanho", "size"), "..."}), weighs_ = ask_.facts.size() - 1;
        if (!one || r->e.folder) ask_.facts.push_back({tr("dentro", "inside"), "..."});
        ask_.facts.push_back({tr("onde", "where"), r->e.path.parent_path().string()});
        if (one) ask_.facts.push_back({tr("modificado", "modified"), when_text(r->e.time)});
        ask_.open(app, tr("propriedades", "properties"), "", {{tr("fechar", "close"), nullptr}});
        *weigh_stop_ = true, weigh_stop_ = std::make_shared<std::atomic<bool>>(false);
        auto job = [files, stop = weigh_stop_] { return weigh_files(files, *stop); };
        if (app.visible) weighing_ = std::async(std::launch::async, std::move(job));
        else weighed(job());
    }
    void weighed(const Weighed& w) {
        if (weighs_ >= ask_.facts.size()) return;
        ask_.facts[weighs_].second = size_text(w.bytes);
        if (auto& [name, value] = ask_.facts[weighs_ + 1]; value == "...") value = std::to_string(w.files) + (w.files == 1 ? tr(" arquivo", " file") : tr(" arquivos", " files"));
    }

    // Choosing the folder of the games: how many there are in the one in focus.
    void count_games(App& app) {
        if (!wanted_ || !wanted_->folder) return;
        if (counting_.valid() && counting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) games_in_ = counting_.get();
        const fs::path folder = aimed_folder();
        if (folder == counted_) return;
        *count_stop_ = true;
        if (counting_.valid() || (app.visible && held_ < 0.25f)) return;
        counted_ = folder, games_in_ = -1, count_stop_ = std::make_shared<std::atomic<bool>>(false);
        auto job = [folder, stop = count_stop_] {
            return int(search_files(folder, [](const fs::path& p) { const System* s = nullptr; return kind_of(p, s) == Kind::Game; }, 9999, *stop).size());
        };
        if (app.visible) counting_ = std::async(std::launch::async, std::move(job));
        else games_in_ = job();
    }

    void draw_title(App& app, Canvas& c, const Rect& r) {
        const int radius = app.look.dock_icon(28);
        const Rect box{r.w > 60 ? r.x : r.cx() - 14, r.y, 28, 28};
        c.fill_round(box, mix(kFilesColor, brand::cream, 0.4f), radius), c.fill_round(box.grown(-1), kFilesColor, std::max(0, radius - 1));
        draw_mask(c, mask::folder, box.cx(), box.cy(), 2, brand::cream);
        if (r.w <= 60) return;
        const std::string name = !wanted_ ? tr("arquivos", "files") : wanted_->folder ? tr("escolha uma pasta", "choose a folder") : tr("escolha um arquivo", "choose a file");
        const int x = box.right() + 7, room = r.right() + kGap - x;
        if (Canvas::text_width(name, Font::Big) <= room) return c.text(x, r.cy() - 5, name, app.theme().text, Font::Big);
        const std::vector<std::string> lines = wrap(name, room);
        int y = r.cy() - (int(lines.size()) * 10 - 5) / 2;
        for (const std::string& line : lines) c.text(x, y, line, app.theme().text), y += 10;
    }

    void draw_path(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        size_t folders = 0;
        uint64_t bytes = 0;
        for (const int i : shown_)
            if (const Row& row = rows_[size_t(i)]; marks_.count(row.e.path)) folders += row.e.folder, bytes += row.e.bytes;
        const Place& here = places_[size_t(place_)];
        std::string said = many_text(shown_.size());
        Color ink = t.dim;
        if (!marks_.empty()) said = std::to_string(marks_.size()) + (marks_.size() == 1 ? tr(" marcado", " selected") : tr(" marcados", " selected")) + (folders ? "" : " // " + size_text(bytes)), ink = app.look.accent;
        else if (wanted_ && wanted_->folder && games_in_ > 0) said = std::to_string(games_in_) + (games_in_ == 1 ? tr(" jogo em ", " game in ") : tr(" jogos em ", " games in ")) + ellipsis(counted_.filename().string(), 90), ink = app.look.accent;
        else if (coming_.valid()) said = !searching() ? tr("lendo...", "reading...") : tr("buscando...", "searching...");
        else if (const uint64_t free = here.trash ? 0 : space_left()) said += " // " + size_text(free) + tr(" livres", " free");
        if (Canvas::text_width(said) > r.w / 2) said = said.substr(0, said.find(" //"));
        const int right = r.right() - 10 - Canvas::text_width(said);
        c.text(right, r.y + 12, said, ink);

        const Rect arrow{r.x + 4, r.y + 3, 22, 22};
        const bool higher = !here.trash && folder_.has_relative_path();
        draw_mask(c, kUp, arrow.cx(), arrow.cy(), 1, higher ? app.look.accent : mix(t.dim, t.panel, 0.5f));
        if (higher) app.spots.add(c, arrow, nullptr, [this](App& a) { up(a); });
        std::vector<std::pair<std::string, fs::path>> crumbs;
        if (here.trash) crumbs.push_back({here.name, {}});
        else {
            // From the largest place it's in, so everything above can be reached.
            const Place* base = &here;
            for (const Place& p : places_)
                if (!p.trash && is_within(folder_, p.root) && p.root.native().size() < base->root.native().size() && (!p.device || !is_within(folder_, home_dir()) || p.root != "/")) base = &p;
            crumbs.push_back({base->name, base->root});
            fs::path at = base->root;
            for (const fs::path& part : folder_.lexically_relative(base->root))
                if (part != ".") at /= part, crumbs.push_back({part.string(), at});
        }
        if (only_games_) crumbs.push_back({tr("só os jogos", "only the games"), {}});
        else if (!query_.empty()) crumbs.push_back({tr("busca: ", "search: ") + query_, {}});
        const int left = arrow.right() + 4, room = right - 10 - left;
        auto width = [&](size_t i) { return Canvas::text_width(crumbs[i].first, i ? Font::Cased : Font::Small) + (i ? 12 : 0); };
        size_t from = 0;
        int all = 0;
        for (size_t i = 0; i < crumbs.size(); ++i) all += width(i);
        while (all > room && from + 1 < crumbs.size()) all -= width(from++);
        int x = left;
        for (size_t i = from; i < crumbs.size(); ++i) {
            const bool last = i + 1 == crumbs.size(), first = i == from;
            if (!first || from) c.text(x + (first ? 0 : 3), r.y + 12, "/", mix(t.dim, t.panel, 0.4f), Font::Thin), x += 12;
            const Font font = i ? Font::Cased : Font::Small;
            const std::string name = ellipsis(crumbs[i].first, std::max(10, right - 10 - x), font);
            const Rect at{x - 3, r.y + 3, Canvas::text_width(name, font) + 6, r.h - 6};
            if (!last) app.spots.add(c, at, nullptr, [this, to = crumbs[i].second](App& a) { a.mixer.sfx("ok"), go(a, to); });
            c.text(x, r.y + (i ? 11 : 12), name, last ? (searching() ? app.look.accent : t.text) : t.dim, font);
            x += at.w - 6;
        }
    }
    uint64_t space_left() const {
        uint64_t free = 0;
        size_t longest = 0;
        for (const Place& p : places_)
            if (p.device && !p.trash && is_within(folder_, p.root) && p.root.native().size() >= longest) free = p.free, longest = p.root.native().size();
        return free;
    }

    void draw_places(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        const bool names = r.w > 60;
        draw_key(app, c, Act::PrevPage, r.x + 6, r.y + 6);
        draw_key(app, c, Act::NextPage, r.right() - 6 - key_width(app, Act::NextPage), r.y + 6);
        if (names) c.text_center(r.cx(), r.y + 10, tr("lugares", "places"), app.look.accent);
        const Rect list{r.x + 5, r.y + 24, r.w - 10, r.h - 29};
        const int most = std::max(0, span_of(int(places_.size()) - 1).bottom - list.h), moved = std::clamp(int(std::lround(side_scroll_)), 0, most);
        side_h_ = list.h;
        side_roll_.area(app, c, r, 1, float(most), float(moved));
        side_melt_.keep(c, list);
        const Rect was = c.clip();
        c.set_clip(intersect(was, list));
        int y = list.y - moved;
        for (size_t i = 0; i < places_.size(); y += high_of(i), ++i) {
            const Place& p = places_[i];
            const bool on = int(i) == place_;
            const int line = i && p.device && !places_[i - 1].device ? 7 : 0;
            if (line) c.fill({list.x + 4, y + 3, list.w - 8, 1}, mix(t.panel, t.text, 0.12f));
            const Rect row{list.x, y + line, list.w, high_of(i) - line - 1};
            if (row.bottom() < list.y || row.y > list.bottom()) continue;
            if (on) c.fill_round(row, mix(app.look.accent, t.panel, 0.45f), app.look.key()), c.fill_round(row.grown(-1), mix(t.panel_light, t.panel, 0.35f), std::max(0, app.look.key() - 1));
            app.spots.add(c, row, nullptr, [this, i](App& a) { go_place(a, int(i)); });
            const Color ink = on ? app.look.accent : t.dim;
            const bool bar = names && p.size > 0;
            draw_mask(c, p.icon, names ? row.x + 14 : row.cx(), row.cy(), 1, ink);
            if (!names) continue;
            c.text(row.x + 26, row.cy() - (bar ? 6 : 2), ellipsis(p.name, row.w - 32), t.text);
            if (!bar) continue;
            const float full = 1 - float(double(p.free) / double(p.size));
            const Rect whole{row.x + 26, row.cy() + 4, row.w - 34, 3};
            c.fill_round(whole, mix(t.panel, t.text, 0.16f), 1);
            c.fill_round({whole.x, whole.y, std::max(2, int(float(whole.w) * full)), 3}, full > 0.88f ? rgb(0xff8a4c) : app.look.accent, 1);
        }
        c.set_clip(was);
        side_melt_.draw(c, moved, most - moved);
    }
    struct Span { int top = 0, bottom = 0; };
    Span span_of(int place) const {
        Span at;
        for (int i = 0; i <= place && i < int(places_.size()); ++i) at.top = at.bottom, at.bottom += high_of(size_t(i));
        return at;
    }
    int high_of(size_t i) const { return (places_[i].size ? kDevice : kPlace) + (i && places_[i].device && !places_[i - 1].device ? 7 : 0); }

    void draw_main(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        draw_columns(app, c, r);
        const Rect body{r.x + 1, r.y + kHead + 3, r.w - 2, r.h - kHead - 4};
        app.spots.turns(c, body);
        if (shown_.empty()) {
            aim_ = {body.cx() - 20, body.cy() - 20, 40, 40};
            if (coming_.valid()) {
                if (came_ > 0.25f) draw_loading(app, c, body.cx(), body.cy(), 9);
                return;
            }
            const char* text = !readable_ ? tr("sem permissão pra ler esta pasta", "no permission to read this folder") : only_games_ ? tr("nenhum jogo aqui", "no games here") : searching() ? tr("nada com esse nome", "nothing by that name")
                             : in_trash() ? tr("a lixeira está vazia", "the trash is empty") : wanted_ && !rows_.empty() ? tr("nada desse tipo aqui", "nothing of that type here") : tr("pasta vazia", "empty folder");
            const Sheet& cat = app.guide;
            c.frame(cat, 0, body.cx() - cat.w / 2, body.cy() - cat.h / 2 - 12);
            return c.text_center(body.cx(), body.cy() + cat.h / 2 - 2, text, t.dim);
        }
        const bool tiles = grid(app);
        const int n = int(shown_.size()), high = tiles ? kCellH : kRow;
        const Rect area{body.x + 5, body.y, body.w - 10 - kMoreRoom, body.h - 2};
        columns_ = std::max(2, area.w / 92), seen_ = std::max(1, area.h / high);
        const int columns = tiles ? columns_ : 1, lines = (n + columns - 1) / columns, above = int(std::lround(scroll_ * float(high))), below = std::max(0, lines * high - area.h - above);
        roll_.area(app, c, body, float(high), float(lines * high - area.h) / float(high), scroll_);
        melt_.keep(c, body);
        const Rect was = c.clip();
        c.set_clip(intersect(was, body));
        const int from = std::max(0, above / high), to = std::min(lines, (above + area.h) / high + 1);
        if (!tiles && !apart_) c.fill_round({area.x, area.y + int(std::lround(lit_ * kRow)) - above, area.w, kRow - 1}, mix(t.panel_light, t.panel, 0.4f), app.look.key());
        for (int i = from * columns; i < std::min(n, to * columns); ++i) {
            const Rect cell = tiles ? Rect{area.x + i % columns * area.w / columns, area.y + i / columns * kCellH - above, area.w / columns, kCellH} : Rect{area.x, area.y + i * kRow - above, area.w, kRow - 1};
            const float in = still() ? 1 : std::clamp((came_ - 0.012f * float(std::min(i - from * columns, 14))) / 0.16f, 0.f, 1.f);
            if (in <= 0) continue;
            if (i == at_) aim_ = apart_ ? cell : intersect(cell, body);
            if (i != at_ || !apart_) draw_item(app, c, cell, i);
        }
        if (!tiles && !apart_) draw_focus(app, c, {area.x, area.y + int(std::lround(lit_ * kRow)) - above, area.w, kRow - 1}, app.look.key(), busy() ? 0.35f : 1);
        c.set_clip(was);
        melt_.draw(c, above, below), draw_more_beside(app, c, area.right(), r.right(), body.grown(-4), above, below);
    }
    bool focus_whole(const App& app, const Rect& main) const {
        const int high = grid(app) ? kCellH : kRow, y = at_ / (grid(app) ? columns_ : 1) * high - int(std::lround(scroll_ * float(high)));
        return y >= 0 && y + high <= main.h - kHead - 6;
    }
    void draw_item(App& app, Canvas& c, const Rect& cell, int i) {
        const Theme& t = app.theme();
        app.spots.pick(c, cell, at_, i, [this](App&) { held_ = 0; });
        app.spots.right([this](App& a) { open_menu(a); });
        if (grid(app)) return draw_cell(app, c, cell, i);
        const bool lit = apart_ && i == at_;
        if (lit) c.fill_round(cell, mix(t.panel_light, t.panel, 0.4f), app.look.key());
        draw_row(app, c, cell, i);
        if (lit) draw_focus(app, c, cell, app.look.key(), busy() ? 0.35f : 1);
    }
    struct Columns {
        int size, when, wide;  // Left of each one, and how wide the date is. 0 if it doesn't fit.
    };
    Columns columns_of(const Rect& r) const {
        const int size = r.right() - 16 - kMoreRoom - 54, wide = searching() || in_trash() ? 96 : 52;
        return {r.w > 240 ? size : 0, r.w > 330 ? size - wide - 8 : 0, wide};
    }
    void draw_check(App& app, Canvas& c, const Rect& box, bool on) {
        const Theme& t = app.theme();
        c.fill_round(box, on ? app.look.accent : mix(t.panel, t.text, 0.22f), 4);
        c.fill_round(box.grown(-1), on ? mix(app.look.accent, t.panel, 0.72f) : t.panel, 3);
        if (on) c.mask(kSmallCheck, 7, box.x + 4, box.y + 3, app.look.accent);
    }
    void draw_columns(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const Rect box{r.x + 11, r.y + 5, 14, 14};
        draw_check(app, c, box, !marks_.empty() && marks_.size() >= shown_.size());
        app.spots.add(c, box.grown(5), nullptr, [this](App& a) { mark_all(a); });
        const Columns at = columns_of(r);
        auto column = [&](int x, int w, const char* name, int order, bool right) {
            const bool on = app.settings.files_order == order;
            const int tx = right ? x + w - Canvas::text_width(name) : x;
            c.text(tx, r.y + 10, name, on ? t.text : t.dim);
            if (on) c.mask(mask::arrow_down, 5, right ? tx - 9 : tx + Canvas::text_width(name) + 4, r.y + 10, app.look.accent);
            app.spots.add(c, {x - 4, r.y + 2, w + 8, kHead - 1}, nullptr, [this, order](App& a) { a.settings.files_order = order, keep(a), arrange(a, {}), a.mixer.sfx("ok"); });
        };
        column(r.x + 32, 60, tr("nome", "name"), ByName, false);
        if (at.when) column(at.when, at.wide, !searching() && !in_trash() ? tr("data", "date") : in_trash() ? tr("era de", "was in") : tr("onde", "where"), ByDate, false);
        if (at.size) column(at.size, 54, tr("tamanho", "size"), BySize, true);
        c.fill({r.x + 8, r.y + kHead + 1, r.w - 16, 1}, mix(t.panel, t.text, 0.12f));
    }
    // The picture of a file, small: its own, or the one of the game. Empty if it has none, or is still coming.
    const Image& thumb(App& app, const fs::path& file, const System* system, int w, int h) {
        const auto [it, fresh] = thumbs_.try_emplace({file.string(), w});
        if (!fresh) return it->second;
        const Game* g = system ? &app.library.meet(file, *system) : nullptr;
        if (g) app.library.want_media(*g);
        const fs::path art = g ? g->wears(app.art.worn(ArtPlace::Library, file)) : is_picture(file) ? file : fs::path();
        if (const auto image = art.empty() ? nullptr : app.art.image(art); image && !image->empty()) it->second = cover_fit(*image, w, h, g ? app.art.crop(ArtPlace::Library, file) : Crop{});
        else if (g && !g->cover.empty() && !app.art.awaits(art)) it->second = cover_fit(g->cover, w, h);
        return it->second;
    }
    static Color color_of(const Row& row) {
        if (row.system) return mix(rgb(row.system->color), brand::black, 0.35f);
        return look_of(row.kind == Kind::Folder && row.inside != Kind::Other ? row.inside : row.kind).color;
    }
    // Null for several files.
    void draw_tile(App& app, Canvas& c, const Rect& r, const Row* row, float faint, int times) {
        const Theme& t = app.theme();
        const int radius = r.w / 5 + 1;
        const Image& small = row ? thumb(app, row->e.path, row->system, r.w, r.h) : none_;
        if (!small.empty()) return c.picture(small, r, radius, 1, 0, 0, 1 - faint);
        const Color color = row ? color_of(*row) : look_of(Kind::Folder).color;
        c.fill_round(r, mix(mix(color, brand::cream, 0.28f), t.panel, faint), radius), c.fill_round(r.grown(-1), mix(color, t.panel, faint), radius - 1);
        draw_mask(c, row ? look_of(row->kind).icon : mask::layers, r.cx(), r.cy(), times, mix(brand::cream, color, faint));
    }
    bool held_by_hand(const App& app, const fs::path& p) const { return app.file_hand.cut && std::find(app.file_hand.files.begin(), app.file_hand.files.end(), p) != app.file_hand.files.end(); }

    void draw_row(App& app, Canvas& c, const Rect& r, int i) {
        const Theme& t = app.theme();
        const Row& row = rows_[size_t(shown_[size_t(i)])];
        const bool on = i == at_, marked = marks_.count(row.e.path) > 0;
        const float faint = held_by_hand(app, row.e.path) ? 0.55f : row.e.hidden ? 0.4f : 0;
        if (marked && !on) c.fill_round(r, mix(app.look.accent, t.panel, 0.86f), app.look.key());
        const Rect box{r.x + 5, r.cy() - 7, 14, 14};
        draw_check(app, c, box, marked);
        app.spots.add(c, {r.x, r.y, 25, r.h}, nullptr, [this, i](App& a) { at_ = i, mark(a, i); });
        const Rect tile{r.x + 27, r.cy() - 11, 22, 22};
        draw_tile(app, c, tile, &row, faint, 2);
        const Columns at = columns_of({r.x - 6, r.y, r.w + 12 + kMoreRoom, r.h});
        const int x = tile.right() + 8, room = (at.when ? at.when : at.size ? at.size : r.right()) - 8 - x;
        const Game* g = game_of(app, row);
        draw_fitted(app, c, x, g ? r.y + 6 : r.cy() - 3, room, row.e.name, mix(t.text, t.panel, faint), on ? held_ : -1, Font::Cased);
        if (g) {
            const int w = draw_tag(c, x, r.y + 16, g->system->tag, mix(rgb(g->system->color), t.panel, faint));
            const std::string title = title_of(*g) + (g->runner() ? "" : tr("  //  falta o core", "  //  the core is missing"));
            c.text(x + w + 6, r.y + 18, ellipsis(title, room - w - 6, Font::Thin), t.dim, Font::Thin);
        }
        if (at.when) {
            const std::string where = in_trash() ? row.e.from.parent_path().filename().string() : !searching() ? day_text(row.e.time) : row.e.path.parent_path() == folder_ ? tr("aqui", "here") : row.e.path.parent_path().filename().string();
            c.text(at.when, r.cy() - 2, ellipsis(where, at.wide, Font::Thin), mix(t.dim, t.text, 0.2f), Font::Thin);
        }
        if (!at.size) return;
        const std::string size = row.e.folder ? (row.e.items < 0 ? "-" : many_text(size_t(row.e.items))) : size_text(row.e.bytes);
        c.text(at.size + 54 - Canvas::text_width(size, Font::Thin), r.cy() - 2, size, mix(t.dim, t.text, 0.2f), Font::Thin);
    }

    void draw_thing(App& app, Canvas& c, const Row& row, int cx, int y) {
        const int x = cx - 46;
        if (row.kind == Kind::Game) {
            MediaThing& thing = games_[row.e.path];
            if (!thing.made()) {
                Image picture = thumb(app, row.e.path, row.system, 128, 128);
                if (picture.empty()) picture = Image(128, 128, row.system ? rgb(row.system->color) : look_of(Kind::Game).color);
                const Color tint = tint_of(picture);
                thing.make(media_shape(row.system ? row.system->id : ""), picture, tint, 54);
            }
            constexpr int kSee = 92;
            return c.blend(thing.seen(kSee, 72, time_), cx - kSee / 2, y + 2);
        }
        const KindLook& look = look_of(row.kind);
        if (row.kind != Kind::Folder) {
            c.frame(things_, look.thing, x, y);
            if (row.kind == Kind::Picture)
                if (const Image& small = thumb(app, row.e.path, nullptr, 55, 51); !small.empty()) c.blend(small, x + 17, y + 17);
            if (row.kind == Kind::Save) draw_mask(c, mask::save, x + 47, y + 57, 3, rgb(0x128c88));
            if (row.kind == Kind::Bios) draw_mask(c, mask::chip, x + 46, y + 48, 3, rgb(0xffc4aa));
            return;
        }
        const int thing = folder_thing(row.inside);
        c.frame(things_, thing, x, y);
        int shown = 0;
        for (const auto& [file, system] : row.peek) {
            const Image& small = thumb(app, file, system, 31, 37);
            if (small.empty()) continue;
            const Rect card{x + 14 + shown * 32, y + 11 + shown * 3, 35, 45};
            c.fill(card, brand::cream), c.blend(small, card.x + 2, card.y + 2), ++shown;
        }
        if (!shown && row.e.items > 0) c.fill({x + 16, y + 18, 63, 24}, rgb(0xeceef6)), c.fill({x + 16, y + 18, 63, 1}, rgb(0xffffff));
        c.frame(things_, thing + 1, x, y);
        if (thing) draw_mask(c, look_of(row.inside).icon, x + 47, y + 60, 3, see_through(brand::cream, 0.75f));
    }
    void draw_cell(App& app, Canvas& c, const Rect& r, int i) {
        const Theme& t = app.theme();
        const Row& row = rows_[size_t(shown_[size_t(i)])];
        const bool on = i == at_, marked = marks_.count(row.e.path) > 0;
        if (marked) c.fill_round({r.x + 2, r.y, r.w - 4, r.h - 3}, mix(app.look.accent, t.panel, 0.82f), app.look.key());
        draw_thing(app, c, row, r.cx(), r.y);
        const Game* g = game_of(app, row);
        const std::string name = ellipsis(g ? title_of(*g) : row.e.folder ? row.e.name : fs::path(row.e.name).stem().string(), r.w - 12, Font::Cased);
        const int w = Canvas::text_width(name, Font::Cased) + 9;
        const Rect plate{r.cx() - w / 2, r.y + 96, w, 15};
        if (on) c.fill_round(plate, mix(t.panel_light, t.panel, 0.2f), app.look.key());
        c.text(plate.x + 5, plate.y + 4, name, on ? t.text : mix(t.text, t.dim, held_by_hand(app, row.e.path) || row.e.hidden ? 0.9f : 0.45f), Font::Cased);
        if (on) draw_focus(app, c, plate, app.look.key(), busy() ? 0.35f : 1);
        if (!marked) return;
        const Rect box{r.x + 6, r.y + 4, 15, 15};
        c.fill_round(box, mix(app.look.accent, brand::cream, 0.5f), 4), c.fill_round(box.grown(-1), app.look.accent, 3);
        c.mask(kSmallCheck, 7, box.x + 4, box.y + 4, brand::ink);
    }

    void draw_foot(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        // Choosing a file covers another screen, which has no dock.
        if (!wanted_) catui::draw_foot(app, c, {}, r);
        int left = r.x + 5 + (wanted_ ? 0 : menu_width(app));
        auto button = [&](Act act, const char* const* icon, const std::string& text) {
            const bool touch = app.input.touching();
            const int key = touch ? 9 : key_width(app, act), w = key + 15 + Canvas::text_width(text);
            const Rect b{left, r.y + (r.h - 20) / 2, w, 20};
            c.fill_round(b, app.look.accent, app.look.key()), c.fill_round(b.grown(-1), mix(app.look.accent, t.panel, 0.78f), std::max(0, app.look.key() - 1));
            if (touch) c.mask(icon, 7, b.x + 6, b.y + 7, app.look.accent);
            else draw_key(app, c, act, b.x + 5, b.y + (b.h - 13) / 2);
            c.text(b.x + key + 9, b.y + 8, text, t.text);
            app.spots.button(c, b, act), left = b.right() + 5;
        };
        if (wanted_ && wanted_->folder && !aimed_folder().empty()) button(Act::NextArea, kCheck, tr("usar ", "use ") + ellipsis(aimed_folder().has_filename() ? aimed_folder().filename().string() : aimed_folder().string(), 90));
        else if (!app.file_hand.files.empty() && !in_trash()) button(Act::NextArea, kPaste, tr("colar ", "paste ") + std::to_string(app.file_hand.files.size()) + tr(" aqui", " here"));
        if (!undo_.empty() && !busy()) button(Act::PrevArea, mask::undo, tr("desfazer", "undo"));
        std::vector<Hint> hints;
        if (focus()) hints.push_back({Act::Ok, in_trash() ? tr("restaurar", "restore") : wanted_ && !wanted_->folder && !focus()->e.folder ? tr("escolher", "choose") : tr("abrir", "open")});
        hints.push_back({Act::Notices, tr("ações", "actions")});
        if (focus()) hints.push_back({Act::Edit, tr("marcar", "select")});
        hints.push_back({Act::Back, tr("voltar", "back")});
        hints.push_back({Act::View, grid(app) ? tr("lista", "list") : tr("grade", "grid")});
        catui::draw_foot(app, c, hints, {left, r.y, r.right() - 2 - left, r.h}, false);
    }
    void draw_job(App& app, Canvas& c, const Rect& main) {
        const Theme& t = app.theme();
        static constexpr const char* kDoing[5][2] = {{"copiando", "copying"}, {"movendo", "moving"}, {"juntando", "packing"}, {"extraindo", "extracting"}, {"apagando", "deleting"}};
        const FileTask& task = app.file_job.task();
        const int w = std::min(280, main.w - 20);
        const Rect r{main.cx() - w / 2, main.bottom() - 40, w, 30};
        draw_panel(app, c, r, true);
        const std::string text = std::string(tr(kDoing[task.what][0], kDoing[task.what][1])) + " " + std::to_string(task.files.size()), much = std::to_string(int(app.file_job.progress() * 100)) + "%";
        c.text(r.x + 11, r.y + 12, text, t.text);
        const Rect stop{r.right() - 25, r.y + 5, 20, 20};
        c.fill_round(stop, mix(t.panel, t.text, 0.1f), app.look.key()), c.mask(mask::stop, 7, stop.x + 7, stop.y + 7, notice_color(NoticeKind::Alert));
        app.spots.add(c, stop, nullptr, [](App& a) { a.file_job.stop(), a.mixer.sfx("back"); });
        const int x = r.x + 18 + Canvas::text_width(text), right = stop.x - 8 - Canvas::text_width("100%") - 6;
        c.text(stop.x - 8 - Canvas::text_width(much), r.y + 12, much, t.dim);
        c.fill_round({x, r.y + 13, right - x, 4}, mix(t.panel, t.text, 0.16f), 2);
        c.fill_round({x, r.y + 13, std::max(4, int(float(right - x) * app.file_job.progress())), 4}, app.look.accent, 2);
    }

    std::optional<FileWanted> wanted_;
    std::set<std::string> extensions_;
    bool all_kinds_ = true, only_games_ = false;
    std::vector<Place> places_;
    int place_ = 0;
    fs::path folder_, want_, playing_;
    std::string query_;
    fs::file_time_type folder_time_;
    std::vector<Row> rows_;
    std::vector<int> shown_;  // Of rows_, in order.
    std::set<fs::path> marks_;
    bool readable_ = true;
    int at_ = 0, columns_ = 1, seen_ = 1, side_h_ = 1000;
    int state_ = 0;  // Changes with anything that is drawn.
    bool apart_ = false;  // The item in focus is drawn over the rest, which is kept.
    Still back_;
    Spots::Kept back_spots_;
    float scroll_ = 0, side_scroll_ = 0, lit_ = 0, held_ = 0, came_ = 0, time_ = 0, look_next_ = 2;
    Stop stop_ = std::make_shared<std::atomic<bool>>(false), count_stop_ = std::make_shared<std::atomic<bool>>(false), weigh_stop_ = std::make_shared<std::atomic<bool>>(false);
    std::future<Loaded> coming_;
    std::vector<std::future<Loaded>> old_;
    std::future<Weighed> weighing_;
    std::future<int> counting_;
    fs::path counted_;
    int games_in_ = -1;
    Undo undo_;
    std::vector<fs::path> erasing_;
    std::string erase_text_;
    std::map<fs::path, MediaThing> games_;
    std::map<std::pair<std::string, int>, Image> thumbs_;
    unsigned arrived_ = 0, changes_ = 0;
    Sheet things_;
    Rect aim_;
    const Image none_;
    FileActions actions_;
    GameEdit edit_;
    FileAsk ask_;
    size_t weighs_ = 0;  // The fact with the size, still being counted.
    FileView view_;
    WordsEdit words_;
    HoldAsk erase_;
    ListRoll roll_, side_roll_;
    EdgeMelt melt_, side_melt_;
    Entrance entrance_;
};

}  // namespace

std::string file_result_text(const FileResult& r) {
    if (r.stopped) return tr("parado", "stopped");
    if (r.failed) return r.trouble;
    static constexpr const char* kDone[5][2] = {{"copiado: ", "copied: "}, {"movido: ", "moved: "}, {"no zip: ", "in the zip: "}, {"extraído: ", "extracted: "}, {"apagado: ", "deleted: "}};
    return tr(kDone[r.task.what][0], kDone[r.task.what][1]) + many_text(size_t(r.done));
}

std::unique_ptr<Screen> make_files(App& app, const fs::path& folder, const fs::path& focus) { return std::make_unique<FilesScreen>(app, std::nullopt, folder, focus); }
std::unique_ptr<Screen> make_file_picker(App& app, const FileWanted& wanted) { return std::make_unique<FilesScreen>(app, wanted); }

}  // namespace catui
