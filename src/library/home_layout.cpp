#include "library/home_layout.hpp"

#include "core/profiles.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <unordered_map>

#include "core/kept.hpp"
#include "library/art.hpp"

namespace catui {

static const char* const kDetails[] = {"off", "minimal", "detailed"};

static const Cells kMosaic[2][10] = {
    {{0, 0, 2, 3}, {2, 0, 2, 2}, {4, 0, 2, 2}, {6, 0, 2, 1}, {8, 0, 1, 1}, {2, 2, 1, 1}, {3, 2, 2, 1}, {5, 2, 1, 1}, {6, 1, 2, 2}, {8, 1, 1, 2}},
    {{0, 0, 2, 2}, {2, 0, 1, 1}, {3, 0, 2, 3}, {5, 0, 2, 1}, {7, 0, 2, 2}, {2, 1, 1, 2}, {5, 1, 2, 2}, {0, 2, 2, 1}, {7, 2, 1, 1}, {8, 2, 1, 1}},
};
static constexpr int kPerPage = 10;

// Order in which sizes are offered, same as the Godot version. The longest ones are only for text.
static const int kSizes[][2] = {{1, 1}, {2, 1}, {1, 2}, {2, 2}, {2, 3}, {1, 3}, {3, 1}, {4, 1}, {3, 2}};

static bool inside(const Cells& c) { return Cells{0, 0, HomeLayout::kColumns, HomeLayout::kRows}.holds(c); }
static unsigned g_changes = 0;
unsigned HomeLayout::changes() { return g_changes; }
fs::path HomeLayout::file(bool page) { return profile_config_dir() / (page ? "page.json" : "home.json"); }

std::string game_ref(const Game& game) { return std::string(game.system ? game.system->id : "?") + "/" + game.stem(); }
std::string game_ref(const fs::path& missing) {
    const std::string path = missing.string();
    return path.starts_with(kElsewhere) ? path.substr(std::string_view(kElsewhere).size()) : "?/" + missing.stem().string();
}
std::string missing_name(const fs::path& missing) {
    const std::string ref = game_ref(missing);
    return ref.substr(ref.find('/') + 1);
}

// Finds the games of a layout, by path or by ref.
namespace {
class Finder {
public:
    explicit Finder(const std::vector<Game>& games) : games_(games) {
        for (size_t i = 0; i < games.size(); ++i) paths_[games[i].path.string()] = int(i);
    }
    int find(fs::path& path) {
        if (const auto it = paths_.find(path.string()); it != paths_.end()) return it->second;
        if (!path.string().starts_with(kElsewhere)) return -1;
        if (refs_.empty())
            for (size_t i = 0; i < games_.size(); ++i) refs_.emplace(game_ref(games_[i]), int(i)), refs_.emplace("?/" + games_[i].stem(), int(i));
        const std::string ref = game_ref(path), name = missing_name(path);
        std::vector<std::string> all{ref};
        // the same PC game may have a version for each system
        if (ref.starts_with("linux/")) all.push_back("windows/" + name);
        if (ref.starts_with("windows/")) all.push_back("linux/" + name);
        for (const std::string& one : all)
            if (const auto it = refs_.find(one); it != refs_.end()) return path = games_[size_t(it->second)].path, it->second;
        return -1;
    }

private:
    const std::vector<Game>& games_;
    std::unordered_map<std::string, int> paths_, refs_;
};
}  // namespace

int find_game(const Library& library, fs::path& path) { return Finder(library.games()).find(path); }

void HomeLayout::load(const Library& library) {
    tiles_.clear(), emptied_ = false;
    auto& games = library.games();
    Finder finder(games);

    try {
        if (const Json saved = read_kept(file(page_)); saved.has("tiles")) {
            emptied_ = saved["emptied"].as_bool();
            for (const Json& j : saved["tiles"].arr()) {
                Tile t;
                const std::string kind = j["kind"].str_or("");
                const bool media = kind == "media", collection = kind == "collection";
                if (!kind.empty() && !media && !collection && kind != "casino" && kind != "words" && kind != "divider" && kind != "achievements") continue;
                if (kind == "casino") t.kind = Tile::Kind::Casino;
                if (kind == "achievements") t.kind = Tile::Kind::Achievements;
                if (kind == "divider") t.kind = Tile::Kind::Divider, t.upright = j["upright"].as_bool(false);
                if (kind == "words") t.kind = Tile::Kind::Words, t.words = j["words"].str_or("");
                if (media) t.kind = Tile::Kind::Media, t.media = media_of(j);
                if (collection) {
                    t.kind = Tile::Kind::Collection;
                    for (const Json& d : j["discs"].arr()) {
                        Disc disc;
                        disc.title = d["title"].str_or(""), disc.cover = d["cover"].str_or("");
                        const std::string vinyl = d["vinyl"].str_or("black");
                        for (int v = 0; v < kVinylCount; ++v)
                            if (vinyl == kVinyls[v].id) disc.vinyl = v;
                        for (const Json& g : d["games"].arr()) finder.find(disc.games.emplace_back(g.str_or("")));
                        t.collection.discs.push_back(std::move(disc));
                    }
                }
                const std::string detail = j["detail"].str_or(j["caption"].as_bool(true) ? "detailed" : "off");
                for (int d = 0; d < 3; ++d)
                    if (detail == kDetails[d]) t.detail = Detail(d);
                t.path = j["game"].str_or("");
                t.page = int(j["page"].as_int());
                t.at = {int(j["x"].as_int()), int(j["y"].as_int()), int(j["w"].as_int(1)), int(j["h"].as_int(1))};
                t.art = j["art"].str_or(""), t.crop = crop_of(j["crop"]);
                t.name = j["name"].str_or(""), t.shown = j["shown"].str_or("");
                if (t.is_game()) t.game = finder.find(t.path);
                bool good = t.page >= 0 && t.page < 1000 && t.at.w > 0 && t.at.h > 0 && inside(t.at);
                for (const Tile& o : tiles_) good &= o.page != t.page || !o.at.touches(t.at);
                if (good) tiles_.push_back(std::move(t));
            }
            return;
        }
    } catch (const std::exception& e) {
        log("home.json: %s", e.what());
        tiles_.clear();
    }
    if (page_) return;
    for (size_t i = 0; i < games.size(); ++i) {
        int page = int(i) / kPerPage;
        Cells at = kMosaic[page % 2][i % kPerPage];
        if (page / 2 % 2) at.x = kColumns - at.x - at.w;
        tiles_.push_back({games[i].path, int(i), page, at});
    }
}

Json tile_json(const Tile& t) {
    Json o = Json::object();
    if (t.is_media()) o["kind"] = "media", write_media(o, t.media);
    else if (t.is_casino()) o["kind"] = "casino";
    else if (t.is_achievements()) o["kind"] = "achievements";
    else if (t.is_divider()) o["kind"] = "divider", o["upright"] = t.upright;
    else if (t.is_words()) o["kind"] = "words", o["words"] = t.words;
    else if (t.is_collection()) {
        o["kind"] = "collection", o["discs"] = Json::array();
        for (const Disc& d : t.collection.discs) {
            Json disc = Json::object();
            disc["title"] = d.title, disc["cover"] = d.cover.string(), disc["vinyl"] = kVinyls[std::clamp(d.vinyl, 0, kVinylCount - 1)].id;
            disc["games"] = Json::array();
            for (const fs::path& g : d.games) disc["games"].push(g.string());
            o["discs"].push(std::move(disc));
        }
    } else {
        o["game"] = t.path.string();
        if (t.game < 0 && !t.name.empty()) o["name"] = t.name;
        if (t.game < 0 && !t.shown.empty()) o["shown"] = t.shown.string();
    }
    o["page"] = t.page;
    o["x"] = t.at.x, o["y"] = t.at.y, o["w"] = t.at.w, o["h"] = t.at.h;
    if (!t.art.empty()) o["art"] = t.art.string();
    if (t.crop != Crop{}) o["crop"] = crop_json(t.crop);
    if (t.detail != Detail::Detailed) o["detail"] = kDetails[int(t.detail)];
    return o;
}

void HomeLayout::save() const {
    // Keep the text and color of the profile page (PageLook).
    Json j = page_ ? read_kept(file(page_)) : Json::object();
    j["tiles"] = Json::array(), j.obj().erase("sent");
    if (!page_ && emptied_ && tiles_.empty()) j["emptied"] = true;
    for (const Tile& t : tiles_) j["tiles"].push(tile_json(t));
    write_kept(file(page_), j), ++g_changes;
}

void PageLook::load() {
    const Json j = read_kept(HomeLayout::file(true));
    phrase = j["phrase"].str_or(""), color = j["color"].str_or(""), song = Tune::from(j["song"].str_or("")), sent = j["sent"].as_bool();
}
void PageLook::save() const {
    Json j = read_kept(HomeLayout::file(true));
    j["phrase"] = phrase, j["color"] = color, j["song"] = song.code(), j.obj().erase("sent");
    write_kept(HomeLayout::file(true), j), ++g_changes;
}

int HomeLayout::pages() const {
    if (page_) return 1;
    int n = kMinPages;
    for (const Tile& t : tiles_) n = std::max(n, t.page + 1);
    return n;
}

int HomeLayout::at(int page, int x, int y) const {
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].page == page && tiles_[i].at.touches({x, y})) return int(i);
    return -1;
}

int HomeLayout::find(const fs::path& game) const {
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (tiles_[i].is_game() && tiles_[i].path == game) return int(i);
    return -1;
}

bool HomeLayout::nearest(int page, Cells& cells) const {
    int best = 1 << 30;
    Cells found;
    for (int y = 0; y + cells.h <= kRows; ++y)
        for (int x = 0; x + cells.w <= kColumns; ++x) {
            Cells c{x, y, cells.w, cells.h};
            int d = std::abs(x - cells.x) + std::abs(y - cells.y);
            if (d < best && std::none_of(tiles_.begin(), tiles_.end(), [&](const Tile& t) { return t.page == page && t.at.touches(c); })) best = d, found = c;
        }
    if (best < 1 << 30) cells = found;
    return best < 1 << 30;
}

bool HomeLayout::put(const Library& library, int game, int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    tiles_.push_back({library.games()[size_t(game)].path, game, page, {x, y, 1, 1}, {}});
    // Tiles on the profile page have no label by default.
    if (page_) tiles_.back().detail = Detail::Off;
    return true;
}

bool HomeLayout::put_media(const Media& media, int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Media, t.media = media;
    tiles_.push_back(std::move(t));
    return true;
}

bool HomeLayout::put_collection(const Collection& collection, int page, int x, int y) {
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Collection, t.collection = collection;
    return put_big(std::move(t), page, x, y);
}

bool HomeLayout::put_casino(int page, int x, int y) {
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Casino;
    return put_big(std::move(t), page, x, y);
}

bool HomeLayout::put_words(int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Words;
    while (t.at.w < 3 && x + t.at.w < kColumns && at(page, x + t.at.w, y) < 0) ++t.at.w;
    tiles_.push_back(std::move(t));
    return true;
}

bool HomeLayout::put_divider(int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Divider;
    while (x + t.at.w < kColumns && at(page, x + t.at.w, y) < 0) ++t.at.w;
    tiles_.push_back(std::move(t));
    return true;
}

bool HomeLayout::put_achievements(int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    Tile t{{}, -1, page, {x, y, 1, 1}};
    t.kind = Tile::Kind::Achievements;
    if (x + 1 < kColumns && at(page, x + 1, y) < 0) t.at.w = 2;
    tiles_.push_back(std::move(t));
    return true;
}

bool HomeLayout::turn(int tile) {
    Tile& t = tiles_[size_t(tile)];
    const Cells was = t.at;
    const bool upright = !t.upright;
    const int length = std::max(was.w, was.h), room = upright ? kRows : kColumns;
    for (int n = std::min(length, room); n > 0; --n)
        // Start at the chosen cell, extending to the left if needed.
        for (int back = 0; back < n; ++back)
            if (const Cells to = upright ? Cells{was.x, was.y - back, 1, n} : Cells{was.x - back, was.y, n, 1}; free(t.page, to, tile)) return t.at = to, t.upright = upright, true;
    return false;
}

bool HomeLayout::put_big(Tile t, int page, int x, int y) {
    if (at(page, x, y) >= 0) return false;
    // Look for a free 2x2 area around the chosen cell.
    for (const int dy : {0, -1})
        for (const int dx : {0, -1})
            if (const Cells at{std::clamp(x + dx, 0, kColumns - 2), std::clamp(y + dy, 0, kRows - 2), 2, 2}; free(page, at, -1)) {
                t.at = at;
                tiles_.push_back(std::move(t));
                return true;
            }
    return false;
}

bool HomeLayout::free(int page, const Cells& at, int but) const {
    if (!inside(at)) return false;
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (int(i) != but && tiles_[i].page == page && tiles_[i].at.touches(at)) return false;
    return true;
}

bool HomeLayout::place(int tile, const Cells& at) {
    if (!inside(at)) return false;
    const std::vector<Tile> before = tiles_;
    const int page = tiles_[size_t(tile)].page;
    tiles_[size_t(tile)].at = at;
    std::vector<int> out;
    for (size_t i = 0; i < tiles_.size(); ++i)
        if (int(i) != tile && tiles_[i].page == page && tiles_[i].at.touches(at)) out.push_back(int(i));
    // Place the biggest tiles first, they have fewer options.
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
        return tiles_[size_t(a)].at.w * tiles_[size_t(a)].at.h > tiles_[size_t(b)].at.w * tiles_[size_t(b)].at.h;
    });
    for (int i : out) tiles_[size_t(i)].page = -1;
    for (int i : out) {
        Cells c = tiles_[size_t(i)].at;
        if (!nearest(page, c)) return tiles_ = before, false;
        tiles_[size_t(i)].page = page;
        tiles_[size_t(i)].at = c;
    }
    return true;
}

bool HomeLayout::move(int tile, int dx, int dy) {
    Tile& t = tiles_[size_t(tile)];
    const Cells from = t.at;
    for (int depth = 1; depth <= 3; ++depth) {
        Cells strip = from;
        if (dx) strip.x = dx > 0 ? from.x + from.w : from.x - depth, strip.w = depth;
        else strip.y = dy > 0 ? from.y + from.h : from.y - depth, strip.h = depth;
        if (!inside(strip)) break;
        std::vector<Tile*> there;
        bool whole = true;
        for (Tile& o : tiles_)
            if (&o != &t && o.page == t.page && o.at.touches(strip)) there.push_back(&o), whole &= strip.holds(o.at);
        if (!whole) continue;
        for (Tile* o : there) o->at.x -= dx * from.w, o->at.y -= dy * from.h;
        t.at.x += dx * depth, t.at.y += dy * depth;
        return true;
    }
    return place(tile, {from.x + dx, from.y + dy, from.w, from.h});
}

bool HomeLayout::to_page(int tile, int way) {
    Tile& t = tiles_[size_t(tile)];
    int page = t.page + way;
    if (page_ || page < 0 || page >= std::max(kMaxPages, pages())) return false;
    Cells c = t.at;
    c.x = way > 0 ? 0 : kColumns - c.w;
    if (!nearest(page, c)) return false;
    t.page = page, t.at = c;
    return true;
}

bool HomeLayout::resize(int tile, int way, const std::vector<Tile>& before) {
    const Cells size = tiles_[size_t(tile)].at, from = before[size_t(tile)].at;
    const Tile& t = tiles_[size_t(tile)];
    std::vector<std::array<int, 2>> sizes;
    if (t.is_divider())
        for (int n = 1; n <= (t.upright ? kRows : kColumns); ++n) sizes.push_back(t.upright ? std::array{1, n} : std::array{n, 1});
    else
        for (const auto& s : kSizes)
            // Collections and slot machines need at least 2x2.
            if ((s[0] <= 3 || t.is_words()) && (!t.big() || (s[0] > 1 && s[1] > 1))) sizes.push_back({s[0], s[1]});
    const int count = int(sizes.size());
    const int k = int(std::find(sizes.begin(), sizes.end(), std::array{size.w, size.h}) - sizes.begin()) % count;
    const int page = t.page;
    for (int n = 1; n < count; ++n) {
        const std::array<int, 2>& s = sizes[size_t((k + way * n + count) % count)];
        // Range of positions that still overlaps the original one. Sizes that don't fit without
        // moving other tiles are skipped.
        auto span = [](int at, int was, int will, int room) {
            const int a = std::clamp(at, 0, room - will), b = std::clamp(at + was - will, 0, room - will);
            return std::pair{std::min(a, b), std::max(a, b)};
        };
        const auto [x0, x1] = span(from.x, from.w, s[0], kColumns);
        const auto [y0, y1] = span(from.y, from.h, s[1], kRows);
        std::optional<Cells> best;
        int moved = 1 << 30;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (const Cells at{x, y, s[0], s[1]}; free(page, at, tile) && std::abs(x - from.x) + std::abs(y - from.y) < moved)
                    best = at, moved = std::abs(x - from.x) + std::abs(y - from.y);
        if (best) return tiles_[size_t(tile)].at = *best, true;
    }
    return false;
}

}  // namespace catui
