#include "ui/account_sync.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <system_error>

#include "core/kept.hpp"
#include "core/profiles.hpp"
#include "gfx/blocks.hpp"
#include "library/media.hpp"
#include "ui/app.hpp"
#include "ui/banner.hpp"
#include "ui/tiles.hpp"

namespace catui {
namespace {

constexpr const char* kNames[] = {"settings", "home", "page", "played"};
#if defined(_WIN32)
constexpr const char* kDevice = "windows";
#elif defined(__ANDROID__)
constexpr const char* kDevice = "android";
#else
constexpr const char* kDevice = "linux";
#endif
constexpr const char* kPiece = "piece:";  // Address of a custom image, followed by its hash.
// Limits of the server (KEPT, KEPT_PIECES), and time between messages to stay below its rate limit.
constexpr size_t kMostData = 120 * 1024, kMostPieces = 2200 * 1024;
// A custom wallpaper is sent as files, small ones made for it. The server only takes blocks, so each
// part of a file has the size of an image of kPartW x up to kPartH.
constexpr const char* kPart = "part:";
constexpr int kPartW = 512, kPartH = 480;
constexpr size_t kPartRow = kPartW * 4 / 2, kPartMost = kPartRow * kPartH / 4;  // in bytes
static_assert(kPartMost <= SharedPiece::kMost);
constexpr size_t kMostWallpaper = 448 * 1024, kMostStill = 48 * 1024;
constexpr double kPace = 0.5, kSettle = 3, kPatience = 10, kAnswer = 20, kAgain = 30;

fs::path state_file() { return profile_config_dir() / "synced.json"; }
fs::path pictures_folder() { return data_dir() / "account"; }
Json clone(const Json& j) { return j.is_null() ? Json::object() : Json::parse(j.dump()); }  // Copies share their contents.
bool is_piece(const std::string& address) { return address.starts_with(kPiece); }
bool is_part(const std::string& address) { return address.starts_with(kPart); }
std::string mark_in(const std::string& address) { return address.substr(address.find(':') + 1); }
bool is_address(const std::string& a) {
    if (!is_piece(a) && !is_part(a)) return a.starts_with("https://");
    const std::string mark = mark_in(a);
    return mark.size() == 8 && mark.find_first_not_of("0123456789abcdef") == std::string::npos;
}
std::string time_of(const fs::path& file) {
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    return ec ? "" : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
}

// Three-way merge. What was changed on this device since `base` wins, the rest comes from theirs.
Json merged(const Json& base, const Json& mine, const Json& theirs) {
    if (mine.dump() == base.dump()) return theirs;
    if (theirs.dump() == base.dump() || !mine.is_object() || !theirs.is_object()) return mine;
    Json out = Json::object();
    for (const Json* side : {&mine, &theirs})
        for (const auto& [key, _] : side->obj())
            if (!out.has(key))
                if (Json one = merged(base[key], mine[key], theirs[key]); !one.is_null()) out[key] = std::move(one);
    return out;
}

// What an image depends on: a custom one is uploaded as it's seen on its tile.
std::string look_of(const fs::path& file, const Tile& t) {
    return file.string() + "|" + time_of(file) + "|" + crop_json(t.crop).dump() + "|" + std::to_string(t.at.w) + "x" + std::to_string(t.at.h) + "|" + std::to_string(int(t.media.motion.fit));
}

std::string wallpaper_mark(const fs::path& file) { return file.empty() ? "" : file.string() + "|" + time_of(file); }

SharedPiece part_of(std::string data) {
    data.resize((data.size() + kPartRow - 1) / kPartRow * kPartRow);
    return {kPartW, int(data.size() / kPartRow) * 4, false, std::move(data)};
}

// picture: a URL, or files. Each one is its extension and size ("jpg 1234") followed by its parts.
struct WallpaperFile {
    std::string extension;
    size_t size = 0;
    std::vector<std::string> parts;
};
std::vector<WallpaperFile> files_of(const Json& picture) {
    std::vector<WallpaperFile> out;
    for (const Json& one : picture.arr()) {
        const std::string text = one.str_or("");
        if (is_part(text) && is_address(text) && !out.empty()) out.back().parts.push_back(text);
        for (const char* extension : {"jpg", "png", "gif", "mp4"})
            if (text.starts_with(std::string(extension) + " ")) out.push_back({extension, size_t(std::strtoul(text.c_str() + 4, nullptr, 10)), {}});
    }
    const bool good = std::all_of(out.begin(), out.end(), [](const WallpaperFile& f) { return f.size > 0 && f.size <= kMostWallpaper && f.parts.size() == (f.size + kPartMost - 1) / kPartMost; });
    return good ? out : std::vector<WallpaperFile>();
}
std::vector<std::string> addresses_of(const Json& picture) {
    std::vector<std::string> out;
    if (const std::string one = picture.str_or(""); one.starts_with("https://")) out.push_back(one);
    for (const WallpaperFile& f : files_of(picture)) out.insert(out.end(), f.parts.begin(), f.parts.end());
    return out;
}

// The best quality that fits in `most` bytes, with sides of up to `side`.
std::string small_picture(const Image& image, Color back, int side, size_t most, std::string& extension) {
    for (int step = 0;; ++step) {
        static constexpr int kQualities[] = {92, 86, 80};
        const double scale = std::min(1.0, side * std::pow(0.8, step / 3) / std::max(image.w, image.h));
        Image small = cover_fit(image, std::max(1, int(std::lround(image.w * scale))), std::max(1, int(std::lround(image.h * scale))));
        for (Color& p : small.px) p = mix(back, p | 0xff000000u, float(p >> 24) / 255) | 0xff000000u;
        std::string jpg = jpg_bytes(small, kQualities[step % 3]);
        // pixel art and flat colours are sharper and often smaller as PNG
        if (!step)
            if (std::string png = png_bytes(small); png.size() <= std::max(jpg.size(), most / 3)) return extension = "png", png;
        if (jpg.size() <= most || small.w < 64) return extension = "jpg", jpg;
    }
}

Tile alone(const fs::path& file) {
    Tile t;
    t.art = file, t.at = {0, 0, 2, 2};
    return t;
}

}  // namespace

void AccountSync::save() const { write_kept(state_file(), state_); }

void AccountSync::close() {
    if (of_.empty()) return;
    of_.clear(), state_ = {}, step_ = Step::Idle, versions_.clear(), wanted_.clear(), job_.stop(), bringing_.clear();
    shrinking_.stop(), packing_.reset(), joining_.reset(), missing_.clear(), paper_failed_.clear(), paper_waits_ = refresh_ = false;
}

bool AccountSync::blank(Doc doc) const {
    std::error_code ec;
    const fs::path file = HomeLayout::file(doc == Page);
    if (!fs::exists(file, ec)) return true;
    if (doc != Home) return false;
    const Json home = read_kept(file);
    return home["tiles"].is_array() && !home["tiles"].size() && !home["emptied"].as_bool();
}

// Up to 1.3.1 the empty home of a profile made again replaced the one in the account.
void AccountSync::recover_home(App& app) {
    if (std::as_const(state_)["recovered"].as_bool()) return;
    state_["recovered"] = true;
    if (const Json was = read_backup(HomeLayout::file(false)); std::as_const(state_)["home"]["version"].as_int() && blank(Home) && was["tiles"].size())
        write_kept(HomeLayout::file(false), was), refresh_ = true, refresh_at_ = app.time, log("account: the home is back from its backup");
    save();
}

void AccountSync::open(App& app) {
    const std::string address = app.account.token.substr(0, app.account.token.find('.')), of = state_file().string() + "|" + address;
    if (of == of_) return;
    of_ = of, step_ = Step::Idle, versions_.clear(), wanted_.clear(), job_.stop(), bringing_.clear();
    shrinking_.stop(), packing_.reset(), joining_.reset(), missing_.clear(), paper_failed_.clear();
    state_ = read_kept(state_file());
    if (std::as_const(state_)["of"].str_or("") != address) state_ = Json::object(), state_["of"] = address, state_["recovered"] = true, app.play_log.take({});
    recover_home(app);
    std::error_code ec;
    for (const auto& [address_of_it, own] : std::as_const(state_)["own"].obj())
        if (own["taken"].as_bool() && !fs::exists(own["file"].str_or(""), ec)) wanted_.push_back(address_of_it);
    // its file was deleted, make it again
    if (const fs::path& worn = app.settings.wallpaper.file; worn.parent_path() == pictures_folder() && !fs::exists(worn, ec) && !addresses_of(std::as_const(state_)["wallpaper"]["picture"]).empty())
        state_["wallpaper"]["of"] = wallpaper_mark(worn), state_["wallpaper"]["next"] = true;
    paper_waits_ = std::as_const(state_)["wallpaper"]["next"].as_bool();
    want_ffmpeg(app);
}

void AccountSync::update(App& app) {
    open(app);
    if (!app.friends.known() || app.friends.saved_versions().empty()) return versions_.clear(), step_ = Step::Idle, void();
    const std::string screen = app.screen().name();
    if (app.open_game() || screen == "loading" || screen == "welcome" || app.screen().outside()) return;
    if (versions_ != app.friends.saved_versions()) versions_ = app.friends.saved_versions(), std::fill(std::begin(due_), std::end(due_), true);
    // wait for the player to stop changing things
    if (layouts_ != HomeLayout::changes()) layouts_ = HomeLayout::changes(), due_[Home] = due_[Page] = true, quiet_ = std::max(quiet_, app.time + kSettle);
    if (settings_ != app.settings.changes) settings_ = app.settings.changes, due_[Settings] = true, quiet_ = std::max(quiet_, app.time + kSettle);
    if (played_ != app.play_log.changes()) played_ = app.play_log.changes(), due_[Played] = true;
    if (screen_ != screen) due_[Page] |= screen_ == "profile", screen_ = screen;  // Its cover may have changed.
    hear(app), bring(app);
    if (paper_waits_) wear_wallpaper(app);
    // Pictures are requested over the same connection, one at a time.
    if (step_ == Step::Gather) return doc_ == Settings ? gather_wallpaper(app) : gather(app);
    if (step_ == Step::Send && app.time >= bring_next_) {
        if (missing_.empty()) {
            if (doc_ == Settings) state_[kNames[doc_]].obj().erase("sending");
            else state_[kNames[doc_]]["mark"] = mark_;
            return save(), packed_ = {}, idle(app.time);
        }
        const std::string mark = missing_.back();
        std::error_code ec;
        if (doc_ == Settings && packed_.pieces.empty() && !fs::exists(std::as_const(state_)["own"][kPart + mark]["file"].str_or(""), ec)) return begin_wallpaper(app);
        // The server doesn't answer, but it closes the connection if something is wrong.
        missing_.pop_back(), bring_next_ = app.time + (missing_.empty() ? kSettle : kPace);
        SharedPiece p;
        if (const auto it = packed_.pieces.find(mark); it != packed_.pieces.end()) p = it->second;
        // It came from the account, but the server doesn't have it anymore.
        else if (doc_ == Settings) p = part_of(read_text(std::as_const(state_)["own"][kPart + mark]["file"].str_or("")));
        else if (const Image image = load_image(std::as_const(state_)["own"][kPiece + mark]["file"].str_or("")); !image.empty()) p = pack_blocks(image, image.see_through());
        if (!p.data.empty()) {
            app.friends.ask_saved(Json(Json::Object{{"type", "keep_piece"}, {"of", mark}, {"w", p.w}, {"h", p.h}, {"clear", p.clear}, {"data", base64(p.data)}}));
        }
        return;
    }
    if (step_ == Step::Take || step_ == Step::Keep) return app.time - since_ > kAnswer ? idle(app.time + kAgain) : void();
    if (step_ != Step::Idle || app.time < quiet_) return;
    for (const Doc doc : {Settings, Played, Home, Page}) {
        if (!due_[doc] || !versions_.contains(kNames[doc])) continue;
        // Don't replace what the player is changing. Settings can still be sent if there is nothing new to take.
        // Only send the wallpaper they stay with.
        if (doc == Settings && screen == "settings" && wallpaper_unknown(app)) continue;
        if (doc == Settings ? screen == "settings" && outdated(doc) : doc != Played && (screen == "home" || screen == "profile") && app.screen().goes_back()) continue;
        if (doc != Settings && app.library.scanning()) continue;
        return begin(app, doc);
    }
}

bool AccountSync::outdated(Doc doc) const {
    const auto it = versions_.find(kNames[doc]);
    return it != versions_.end() && it->second > 0 && it->second != int(state_[kNames[doc]]["version"].as_int());
}

void AccountSync::begin(App& app, Doc doc) {
    if (doc == Settings && wallpaper_unknown(app)) return missing_.clear(), begin_wallpaper(app);
    due_[doc] = false, doc_ = doc, since_ = app.time;
    const Json& known = std::as_const(state_)[kNames[doc]];
    const int theirs = versions_[kNames[doc]], mine = int(known["version"].as_int());
    if (doc == Played) {
        if (outdated(doc)) return step_ = Step::Take, app.friends.ask_saved(Json(Json::Object{{"type", "take"}, {"what", kNames[doc]}}));
        data_ = app.play_log.shared(app.library, known["data"]), pieces_.clear();
        played_ = app.play_log.changes();
        if (data_.dump() == known["data"].dump() || !data_.size()) return;
        if (data_.dump().size() > kMostData) return log("account: the time played doesn't fit");
        return keep(app);
    }
    std::error_code ec;
    bool changed, none = false;
    if (doc == Settings) {
        data_ = settings_now(app), changed = data_.dump() != known["data"].dump() || known["sending"].as_bool();
        pieces_.clear();
        for (const std::string& address : addresses_of(std::as_const(data_)["wallpaper"]["picture"]))
            if (is_part(address)) pieces_.push_back(mark_in(address));
    }
    else mark_ = mark(app, doc), none = blank(doc), changed = known["mark"].str_or("") != mark_ && !none;
    // Settings are merged. A layout can't be, so the one changed last on this device wins.
    const bool lost = none && theirs && known["mark"].str_or("") != mark_;
    if (lost || (outdated(doc) && (doc == Settings || !mine || !changed))) {
        step_ = Step::Take;
        return app.friends.ask_saved(Json(Json::Object{{"type", "take"}, {"what", kNames[doc]}}));
    }
    // The server makes one from the page sent to the friends, if there is any.
    if (doc == Page && !theirs && !mine && !fs::exists(HomeLayout::file(true), ec)) {
        step_ = Step::Take;
        return app.friends.ask_saved(Json(Json::Object{{"type", "take"}, {"what", kNames[doc]}}));
    }
    if (!changed) return;
    if (doc == Settings) return keep(app);
    gather_layout(app, doc);
}

void AccountSync::keep(App& app) {
    Json pieces = Json::array();
    for (const std::string& mark : pieces_) pieces.push(mark);
    step_ = Step::Keep, since_ = app.time;
    app.friends.ask_saved(Json(Json::Object{{"type", "keep"}, {"what", kNames[doc_]}, {"base", versions_[kNames[doc_]]}, {"data", data_}, {"pieces", pieces}}));
}

void AccountSync::hear(App& app) {
    for (const Json& j : app.friends.take_saved()) {
        const std::string type = j["type"].str_or("");
        if (type == "took_piece") {
            if (mark_in(bringing_) != j["of"].str_or("-")) continue;
            const std::string data = j["data"].str_or("");
            if (is_part(bringing_)) {
                const std::string bytes = from_base64(data);
                const fs::path to = std::as_const(state_)["own"][bringing_]["file"].str_or("");
                std::error_code ec;
                fs::create_directories(to.parent_path(), ec);
                brought(app, !bytes.empty() && !to.empty() && write_file(to, bytes.data(), bytes.size()));
                continue;
            }
            const Image image = data.empty() ? Image() : unpack_blocks({int(j["w"].as_int()), int(j["h"].as_int()), j["clear"].as_bool(), from_base64(data)});
            const fs::path to = std::as_const(state_)["own"][bringing_]["file"].str_or("");
            std::error_code ec;
            fs::create_directories(to.parent_path(), ec);
            brought(app, !image.empty() && !to.empty() && save_png(to.string(), image));
            continue;
        }
        if ((step_ != Step::Take && step_ != Step::Keep) || j["what"].str_or("") != kNames[doc_]) continue;
        const int version = int(j["version"].as_int());
        versions_[kNames[doc_]] = version;
        if (doc_ == Played) {
            Json& known = state_[kNames[doc_]];
            known = Json::object(), known["version"] = version, known["data"] = clone(type == "took" ? j["data"] : data_);
            app.play_log.take(known["data"]), due_[Played] = type == "took";
            save(), idle(app.time);
            continue;
        }
        if (type == "took") {
            idle(app.time);
            if (doc_ == Settings && (app.on("settings") || wallpaper_unknown(app))) due_[doc_] = true;
            else if (doc_ == Settings) take_settings(app, j["data"], version);
            else if (std::as_const(state_)[kNames[doc_]]["version"].as_int() && std::as_const(state_)[kNames[doc_]]["mark"].str_or("") != mark(app, doc_) && !blank(doc_)) due_[doc_] = true;
            else if (app.screen().goes_back() && (app.on("home") || app.on("profile"))) due_[doc_] = true;
            else if (const Json& home = j["data"]; doc_ == Home && std::as_const(state_)["home"]["version"].as_int() && home.is_object() && !home["tiles"].size() && !home["emptied"].as_bool() &&
                                                   read_kept(HomeLayout::file(false))["tiles"].size()) {
                // nobody emptied it, so send the one of this device back
                state_["home"]["version"] = version, state_["home"]["mark"] = state_["home"]["data"] = "", due_[Home] = true, save();
            } else take_layout(app, doc_, j["data"], version);
            continue;
        }
        Json& known = state_[kNames[doc_]];
        known["version"] = version;
        missing_.clear();
        for (const Json& mark : j["missing"].arr()) missing_.push_back(mark.str_or(""));
        if (doc_ == Settings) {
            known["data"] = data_, known["sending"] = !missing_.empty(), state_["device"] = catui::Settings::shared_device();
            forget_unused(app), save();
            if (missing_.empty()) packed_ = {}, idle(app.time);
            else step_ = Step::Send;
            continue;
        }
        known["data"] = FriendsLink::mark_of(data_.dump());
        // Until they are all sent it counts as changed, so it's sent again if it's interrupted.
        known["mark"] = missing_.empty() ? mark_ : "";
        forget_unused(app), save();
        if (missing_.empty()) packed_ = {}, idle(app.time);
        else step_ = Step::Send;
    }
}

// The settings of this device, in the format of the account. Parts of other devices, and those from
// a newer version, stay as they were.
Json AccountSync::settings_now(App& app) const {
    const Json base = clone(state_["settings"]["data"]);
    Json now = app.settings.shared(app.profiles.all().size() == 1);
    if (const Json wallpaper = wallpaper_now(app); !wallpaper.is_null()) now["wallpaper"] = wallpaper;
    for (const auto& [key, value] : base.obj())
        if (!now.has(key)) now[key] = value;
    if (const Json device = catui::Settings::shared_device(); device.dump() != state_["device"].dump()) now["on"][kDevice] = device;
    return clone(now);
}

void AccountSync::take_settings(App& app, const Json& theirs, int version) {
    if (!theirs.is_object()) return;
    const bool first = !std::as_const(state_)["settings"]["version"].as_int();
    const Json mine = settings_now(app);
    Json now = clone(mine);
    if (first)
        for (const auto& [key, value] : theirs.obj()) now[key] = value;
    else now = merged(std::as_const(state_)["settings"]["data"], mine, theirs);
    // Another device of the same kind may need other values, so these are only for a new installation.
    const Json& device = first ? theirs["on"][kDevice] : std::as_const(state_)["none"];
    state_["settings"] = Json::object(), state_["settings"]["version"] = version, state_["settings"]["data"] = clone(theirs);
    if (now.dump() != mine.dump()) app.take_settings(now, device);
    if (const Json& wallpaper = std::as_const(now)["wallpaper"]; wallpaper.has("picture") && wallpaper.dump() != mine["wallpaper"].dump()) take_wallpaper(app, wallpaper);
    if (device.is_object()) state_["device"] = catui::Settings::shared_device();
    settings_ = app.settings.changes, due_[Settings] = true;
    forget_unused(app), save();
    if (first) app.alert(tr("os ajustes da sua conta estão aqui", "the settings of your account are here"));
}

std::string AccountSync::mark(App& app, Doc doc) const {
    std::string text = read_text(HomeLayout::file(doc == Page));
    if (const Profile* me = app.profiles.active(); doc == Page && me && me->banner == kOwnBanner) text += "|" + time_of(profile_folder(*me) / "banner.png");
    return FriendsLink::mark_of(text);
}

void AccountSync::add_picture(Json at, std::string key, const Tile& tile, fs::path file, size_t index) { pictures_.push_back({std::move(at), std::move(key), index, tile, std::move(file)}); }

void AccountSync::gather_layout(App& app, Doc doc) {
    step_ = Step::Gather, next_ = 0, pictures_.clear(), pieces_.clear(), packed_ = {}, addresses_.clear();
    HomeLayout layout(doc == Page);
    layout.load(app.library);
    const std::vector<Game>& games = app.library.games();
    // In the library, or without anything installed to run it.
    const auto known_game = [&](const fs::path& path) -> const Game* {
        fs::path at = path;
        if (const int game = find_game(app.library, at); game >= 0) return &games[size_t(game)];
        const std::vector<Game>& others = app.library.waiting();
        const auto it = std::find_if(others.begin(), others.end(), [&](const Game& g) { return g.path == path; });
        return it == others.end() ? nullptr : &*it;
    };
    const auto wears = [](const Game& g, const fs::path& chosen) {
        if (!chosen.empty() || !g.art.empty()) return g.wears(chosen);
        const std::vector<fs::path> all = art_of(g);
        return all.empty() ? fs::path() : all.front();
    };
    data_ = Json::object(), data_["tiles"] = Json::array();
    if (doc == Home && layout.tiles().empty()) data_["emptied"] = true;
    if (doc == Page) {
        const Json page = read_kept(HomeLayout::file(true));
        for (const char* key : {"phrase", "color", "song"})
            if (page.has(key)) data_[key] = page[key];
        if (const Profile* me = app.profiles.active(); me && me->banner == kOwnBanner) add_picture(data_, "cover", {}, profile_folder(*me) / "banner.png"), pictures_.back().cover = true;
    }
    for (const Tile& t : layout.tiles()) {
        Json o = tile_json(t);  // Shared with the list, so it can be filled in later.
        data_["tiles"].push(o);
        const bool cover = t.art == Game::kCoverChosen;
        if (!cover) o.obj().erase("art");
        o.obj().erase("shown");
        if (t.is_game()) {
            const Game* g = t.game < 0 ? known_game(t.path) : &games[size_t(t.game)];
            o["game"] = g ? game_ref(*g) : game_ref(t.path);
            if (g) o["name"] = g->name;
            const fs::path file = g ? wears(*g, t.art) : t.picture();
            add_picture(o, t.art.empty() || cover ? "shown" : "art", t, file.empty() && g && !g->cover.empty() ? g->cover_path() : file);
        } else if (t.is_media()) {
            Tile one = t;
            for (size_t i = 0; i < t.media.files.size(); ++i) one.media.files = {t.media.files[i]}, o["files"].arr()[i] = "", add_picture(o["files"], "", one, t.media.files[i], i);
        } else if (t.is_collection()) {
            if (!t.art.empty()) {
                Tile icon = alone(t.art);
                icon.at = t.at, icon.crop = t.crop;
                add_picture(o, "art", icon, t.art);
            }
            for (size_t i = 0; i < t.collection.discs.size(); ++i) {
                const Disc& d = t.collection.discs[i];
                Json disc = o["discs"].arr()[i], refs = Json::array();
                fs::path first;
                for (const fs::path& path : d.games) {
                    const Game* game = known_game(path);
                    refs.push(game ? game_ref(*game) : game_ref(path));
                    if (refs.size() == 1 && game) first = wears(*game, {});
                }
                disc["games"] = refs, disc["cover"] = "";
                if (const fs::path& file = d.cover.empty() ? first : d.cover; !file.empty()) add_picture(disc, d.cover.empty() ? "shown" : "cover", alone(file), file);
            }
        }
    }
}

std::string AccountSync::web_address(const fs::path& file) {
    const fs::path folder = file.parent_path();
    if (folder.parent_path().parent_path() != data_dir() / "media") return "";
    const auto [at, made] = addresses_.try_emplace(folder);
    if (made) at->second = Game::web_addresses_in(folder);
    const auto it = at->second.find(file.filename().string());
    return it != at->second.end() && is_address(it->second) ? it->second : "";
}

// Returns an empty string if there is nothing to show.
std::string AccountSync::address_of(App& app, const Picture& p, bool& waiting) {
    if (p.file.empty()) return "";
    const std::string look = look_of(p.file, p.tile);
    for (const auto& [address, own] : std::as_const(state_)["own"].obj())
        if (own["taken"].as_bool() ? own["file"].str_or("") == p.file.string() : own["look"].str_or("") == look) return address;
    auto known = [&](const std::string& address) {
        Json own = Json::object();
        own["file"] = p.file.string(), own["look"] = look;
        if (p.tile.crop != Crop{}) own["crop"] = crop_json(p.tile.crop);
        state_["own"][address] = own;
        return address;
    };
    if (const std::string address = web_address(p.file); !address.empty()) return known(address);
    SharedPiece piece;
    if (p.cover) {
        const Image own = load_image(p.file.string());
        if (own.empty()) return "";
        piece = pack_blocks(cover_fit(own, 640, 256));
    } else if (const PieceState got = piece_of(app, p.tile, piece); got != PieceState::Ready) return waiting = got == PieceState::Waiting, "";
    size_t all = piece.data.size();
    for (const auto& [_, one] : packed_.pieces) all += one.data.size();
    if (piece.data.size() > SharedPiece::kMost || all * 4 / 3 > kMostPieces) return log("account: no room for %s", p.file.string().c_str()), "";
    return known(kPiece + add_piece(packed_, std::move(piece)));
}

void AccountSync::gather(App& app) {
    if (next_ < pictures_.size()) {
        Picture& p = pictures_[next_];
        bool waiting = false;
        const std::string address = address_of(app, p, waiting);
        if (waiting && app.time - since_ < kPatience) return;
        ++next_, since_ = app.time;
        if (is_piece(address)) {
            const std::string mark = mark_in(address);
            if (std::find(pieces_.begin(), pieces_.end(), mark) == pieces_.end()) pieces_.push_back(mark);
            // It was uploaded already cropped.
            if (!p.key.empty() && !std::as_const(state_)["own"][address]["taken"].as_bool()) p.at.obj().erase("crop");
        }
        if (p.key.empty()) p.at.arr()[p.index] = address;
        else if (!address.empty()) p.at[p.key] = address;
        if (p.cover) state_["cover"] = address;
        return;
    }
    pictures_.clear();
    Json& known = state_[kNames[doc_]];
    const std::string text = data_.dump();
    const bool same = known["data"].str_or("") == FriendsLink::mark_of(text) && int(known["version"].as_int()) == versions_[kNames[doc_]];
    if (same || text.size() > kMostData) {
        if (!same) log("account: the %s is too large", kNames[doc_]);
        return known["mark"] = mark_, save(), idle(app.time);
    }
    known["refs"] = Json::array();
    std::vector<const Json*> all{&data_};
    for (size_t i = 0; i < all.size(); ++i) {
        for (const auto& [_, one] : all[i]->obj()) all.push_back(&one);
        for (const Json& one : all[i]->arr()) all.push_back(&one);
        if (const std::string& s = all[i]->as_string(); is_address(s)) known["refs"].push(s);
    }
    keep(app);
}

fs::path AccountSync::here(const std::string& address) {
    if (!is_address(address)) return {};
    std::error_code ec;
    if (const fs::path file = std::as_const(state_)["own"][address]["file"].str_or(""); !file.empty()) {
        if (fs::exists(file, ec)) return file;
        if (std::as_const(state_)["own"][address]["taken"].as_bool()) return file;  // On its way.
    }
    const fs::path file = pictures_folder() / (is_piece(address) ? mark_in(address) + ".png" : is_part(address) ? mark_in(address) + ".part" : "u" + FriendsLink::mark_of(address) + picture_extension(address));
    Json own = Json::object();
    own["file"] = file.string(), own["taken"] = true;
    state_["own"][address] = own;
    if (!fs::exists(file, ec) && std::find(wanted_.begin(), wanted_.end(), address) == wanted_.end()) wanted_.push_back(address);
    return file;
}

void AccountSync::take_layout(App& app, Doc doc, const Json& theirs, int version) {
    Json& known = state_[kNames[doc]];
    const fs::path file = HomeLayout::file(doc == Page);
    std::error_code ec;
    if (theirs.is_object()) {
        fs::path before = file;
        before += ".before-account";
        if (!known["version"].as_int()) fs::copy_file(file, before, fs::copy_options::skip_existing, ec);
        else if (!theirs["tiles"].size() && !blank(doc)) fs::copy_file(file, before, fs::copy_options::overwrite_existing, ec);
        Json now = clone(theirs), refs = Json::array();
        auto local = [&](Json& at) {
            const std::string address = at.str_or("");
            if (address == Game::kCoverChosen.string()) return;
            const fs::path it = here(address);
            if (!it.empty()) refs.push(address);
            at = it.string();
        };
        if (std::as_const(now)["tiles"].is_array())
            for (Json& o : now["tiles"].arr()) {
                if (!o.is_object()) continue;
                const Json& seen = o;  // Reading a missing key from the other one adds it.
                const std::string art = std::as_const(o)[o.has("art") ? "art" : "shown"].str_or("");
                if (const Json& own = std::as_const(state_)["own"][art]; is_piece(art) && !own["taken"].as_bool() && own["crop"].is_array() && !o.has("crop")) o["crop"] = own["crop"];
                for (const char* key : {"art", "shown"})
                    if (o.has(key)) local(o[key]);
                if (seen["game"].is_string()) o["game"] = kElsewhere + seen["game"].as_string();
                if (seen["files"].is_array())
                    for (Json& f : o["files"].arr()) local(f);
                if (!seen["discs"].is_array()) continue;
                for (Json& d : o["discs"].arr()) {
                    if (!d.is_object()) continue;
                    const Json& one = d;
                    if (one["games"].is_array())
                        for (Json& g : d["games"].arr()) g = kElsewhere + g.str_or("");
                    fs::path first = one["games"].size() ? one["games"].arr().front().str_or("") : "";
                    // Its cover is the one of a game that isn't here.
                    if (d.has("shown") && find_game(app.library, first) < 0) d["cover"] = d["shown"];
                    d.obj().erase("shown");
                    if (d.has("cover")) local(d["cover"]);
                }
            }
        if (doc == Page) {
            const std::string was = std::as_const(state_)["cover"].str_or(""), cover = std::as_const(now)["cover"].str_or("");
            now.obj().erase("cover"), now["sent"] = true;
            state_["cover"] = cover;
            const Profile* me = app.profiles.active();
            if (cover.empty() && !was.empty() && me && me->banner == kOwnBanner) {
                Profile changed = *me;
                changed.banner = 0, app.profiles.update(changed), app.picture_changed();
            } else if (!cover.empty()) {
                refs.push(cover);
                if (cover != was || !me || me->banner != kOwnBanner) here(cover), wear_cover(app);
            }
        }
        known["refs"] = refs, known["data"] = FriendsLink::mark_of(theirs.dump());
        write_kept(file, now);
        refresh_ = true, refresh_at_ = app.time;
    }
    known["version"] = version, known["mark"] = mark(app, doc);
    forget_unused(app), save();
}

void AccountSync::wear_cover(App& app) {
    const std::string cover = std::as_const(state_)["cover"].str_or("");
    const fs::path from = std::as_const(state_)["own"][cover]["file"].str_or("");
    const Profile* me = app.profiles.active();
    std::error_code ec;
    if (!me || from.empty() || !fs::exists(from, ec)) return;
    const fs::path to = profile_folder(*me) / "banner.png";
    if (from != to) fs::create_directories(to.parent_path(), ec), fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec) return;
    // From now on this is the file that is compared, to know if the player chose another one.
    Json own = Json::object();
    own["file"] = to.string(), own["look"] = look_of(to, {});
    state_["own"][cover] = own;
    Profile changed = *me;
    changed.banner = kOwnBanner, app.profiles.update(changed), app.picture_changed();
}

void AccountSync::bring(App& app) {
    if (int code = 0; job_.busy()) {
        if (job_.ended(code)) brought(app, code == int(Fetched::Done));
        return;
    }
    if (!bringing_.empty()) {
        if (app.time > bring_next_ + kAnswer) brought(app, false);
        return;
    }
    if (refresh_ && (wanted_.empty() || app.time >= refresh_at_) && !app.screen().goes_back()) {
        refresh_ = false;
        if (app.on("profile")) app.show(make_profile_page(app));
        else app.screen().reload(app);
    }
    if (wanted_.empty() || app.time < bring_next_ || step_ == Step::Send) return;
    bringing_ = wanted_.front(), wanted_.pop_front(), bring_next_ = app.time + kPace;
    const std::string to = std::as_const(state_)["own"][bringing_]["file"].str_or("");
    if (to.empty()) return bringing_.clear();
    if (is_piece(bringing_) || is_part(bringing_)) app.friends.ask_saved(Json(Json::Object{{"type", "take_piece"}, {"of", mark_in(bringing_)}}));
    else if (!job_.start({beside(kMediaProgram).string(), kMediaPicture, bringing_, to})) brought(app, false);
}

// One that failed is tried again the next time CATui opens.
void AccountSync::brought(App& app, bool good) {
    const std::string address = std::exchange(bringing_, "");
    if (!good) return log("account: no image %s", address.c_str());
    const fs::path file = std::as_const(state_)["own"][address]["file"].str_or("");
    app.art.changed(file), app.animations.changed(file);
    if (!refresh_) refresh_ = true, refresh_at_ = app.time + 2;
    paper_waits_ |= std::as_const(state_)["wallpaper"]["next"].as_bool();
    if (address == std::as_const(state_)["cover"].str_or("")) wear_cover(app), state_[kNames[Page]]["mark"] = mark(app, Page), save();
}

Json AccountSync::wallpaper_now(App& app) const {
    const Wallpaper& w = app.settings.wallpaper;
    const Json& known = state_["wallpaper"];
    Json out = Json::object();
    if (known.has("picture") && known["of"].str_or("") == wallpaper_mark(w.file)) {
        Json media = Json::object();
        write_media(media, Media{{}, w.motion});
        for (const char* key : {"fit", "loop", "speed"}) out[key] = media[key];
        out["veil"] = w.veil, out["picture"] = clone(known["picture"]);
    } else if (w.file.empty() && !state_["settings"]["data"]["wallpaper"].is_null()) out["picture"] = "";
    else return {};
    return out;
}

bool AccountSync::wallpaper_unknown(App& app) const {
    const fs::path& file = app.settings.wallpaper.file;
    const std::string mark = wallpaper_mark(file);
    std::error_code ec;
    return !file.empty() && mark != paper_failed_ && state_["wallpaper"]["of"].str_or("") != mark && fs::exists(file, ec);
}

void AccountSync::begin_wallpaper(App& app) {
    step_ = Step::Gather, doc_ = Settings, since_ = app.time;
    paper_of_ = wallpaper_mark(app.settings.wallpaper.file), packing_.reset(), packed_ = {}, addresses_.clear();
    shrinking_.stop(), small_video_.clear();
}

// Finds the URL of the wallpaper, or makes a small copy of it.
void AccountSync::gather_wallpaper(App& app) {
    const fs::path file = app.settings.wallpaper.file;
    const auto end = [&](const Json& picture) {
        packing_.reset();
        if (!picture.is_null()) state_["wallpaper"] = Json(Json::Object{{"of", paper_of_}, {"picture", picture}}), save();
        // a piece was missing on the server
        if (!missing_.empty() && !packed_.pieces.empty()) return void(step_ = Step::Send);
        missing_.clear(), due_[Settings] = true, idle(app.time);
    };
    const auto fail = [&] { log("account: the wallpaper can't be sent: %s", file.string().c_str()), paper_failed_ = paper_of_, end({}); };
    if (paper_of_ != wallpaper_mark(file)) return end({});
    if (packing_) {
        if (!packing_->done) return;
        if (!packing_->good) return fail();
        Json picture = Json::array();
        for (const auto& [extension, data] : packing_->files) {
            picture.push(extension + " " + std::to_string(data.size()));
            for (size_t at = 0; at < data.size(); at += kPartMost) picture.push(kPart + add_piece(packed_, part_of(data.substr(at, kPartMost))));
        }
        return end(picture);
    }
    std::string address = web_address(file);
    for (const auto& [known, own] : std::as_const(state_)["own"].obj())
        if (address.empty() && known.starts_with("https://") && own["file"].str_or("") == file.string()) address = known;
    if (!address.empty()) {
        if (!std::as_const(state_)["own"].has(address)) state_["own"][address]["file"] = file.string();
        return end(address);
    }
    std::error_code ec;
    const bool light = fs::file_size(file, ec) <= kMostWallpaper - kMostStill && !ec, gif = picture_extension(file.string()) == ".gif", moves = !is_picture(file);
    const bool ready = file.parent_path() == pictures_folder() && light;  // from another device
    fs::path video = moves && (ready || (gif && light)) ? file : fs::path();
    if (moves && video.empty() && small_video_.empty() && app.animations.has_tool()) {
        small_video_ = pictures_folder() / "small.mp4";
        fs::create_directories(pictures_folder(), ec), fs::remove(small_video_, ec);
        if (!shrinking_.start(small_video_command(ffmpeg_program(), file, small_video_, kMostWallpaper - kMostStill))) log("account: no small video");
    }
    if (int code = 0; shrinking_.busy()) {
        if (!shrinking_.ended(code)) return void(since_ = app.time);
        if (code) fs::remove(small_video_, ec);
    }
    if (video.empty() && !small_video_.empty() && fs::exists(small_video_, ec)) video = small_video_;
    // With a video this is what is seen without ffmpeg.
    const Color back = app.theme().back;
    std::shared_ptr<const Image> image = gif || !moves ? app.art.image(file, kScreenPicture) : nullptr;
    if (!image && moves) {
        Showing s;
        if (app.animations.state(file) == Animations::Ready && app.animations.show(s, file, 0, {}, 640, 360, back)) image = s.fine;
    }
    if (!image && app.time - since_ < kPatience) return;
    if (!image && video.empty()) return fail();
    packing_ = std::make_shared<Paper>();
    worker_.add([paper = packing_, image, back, video, same = ready && !moves ? file : fs::path()] {
        if (!video.empty()) paper->files.push_back({video.extension() == ".mp4" ? "mp4" : "gif", read_text(video)});
        if (!same.empty()) paper->files.push_back({same.extension().string().substr(1), read_text(same)});
        else if (image && paper->files.empty()) {
            std::string extension, data = small_picture(*image, back, kScreenPicture, kMostWallpaper, extension);
            paper->files.push_back({extension, data});
        } else if (image && video.extension() == ".mp4") {
            std::string extension, data = small_picture(*image, back, 640, kMostStill, extension);
            paper->files.push_back({"jpg", data});  // read by its contents
        }
        paper->good = std::all_of(paper->files.begin(), paper->files.end(), [](const auto& f) { return !f.second.empty(); }), paper->done = true;
    });
}

// Until its image arrives the previous one stays, and counts as this one.
void AccountSync::take_wallpaper(App& app, const Json& theirs) {
    Wallpaper& w = app.settings.wallpaper;
    if (theirs.has("fit")) w.motion = media_of(theirs).motion;
    if (theirs.has("veil")) w.veil = std::clamp(int(theirs["veil"].as_int()) / Wallpaper::kVeilStep * Wallpaper::kVeilStep, 0, Wallpaper::kVeilMost);
    const std::vector<std::string> addresses = addresses_of(theirs["picture"]);
    const Json& known = std::as_const(state_)["wallpaper"];
    if (addresses.empty()) w.file.clear(), state_["wallpaper"] = Json::object();
    else if (known["of"].str_or("-") != wallpaper_mark(w.file) || known["picture"].dump() != theirs["picture"].dump()) {
        state_["wallpaper"] = Json(Json::Object{{"of", wallpaper_mark(w.file)}, {"picture", clone(theirs)["picture"]}, {"next", true}});
        for (const std::string& address : addresses) here(address);
        paper_waits_ = true;
    }
    app.settings.save();
}

void AccountSync::wear_wallpaper(App& app) {
    Wallpaper& w = app.settings.wallpaper;
    const Json known = std::as_const(state_)["wallpaper"];
    // the player chose another one
    if (std::as_const(known)["of"].str_or("") != wallpaper_mark(w.file)) return paper_waits_ = false, state_["wallpaper"] = Json::object(), save();
    if (app.on("settings")) return;
    const Json& picture = std::as_const(known)["picture"];
    std::error_code ec;
    for (const std::string& address : addresses_of(picture))
        if (!fs::exists(here(address), ec)) return void(paper_waits_ = false);
    fs::path file = here(picture.str_or(""));
    if (const std::vector<WallpaperFile> all = files_of(picture); !all.empty()) {
        const fs::path name = pictures_folder() / ("w" + FriendsLink::mark_of(picture.dump()));
        file = name.string() + "." + all.front().extension;
        if (!joining_ && !fs::exists(file, ec)) {
            joining_ = std::make_shared<Paper>();
            std::vector<std::vector<fs::path>> parts;
            for (const WallpaperFile& f : all) {
                parts.emplace_back();
                for (const std::string& part : f.parts) parts.back().push_back(here(part));
            }
            worker_.add([paper = joining_, all, parts, name] {
                bool good = true;
                for (size_t i = all.size(); i-- > 0;) {  // the first one last, since it's the one that is looked for
                    std::string data;
                    for (const fs::path& part : parts[i]) data += read_text(part);
                    good = good && data.size() >= all[i].size && write_file(name.string() + "." + all[i].extension, data.data(), all[i].size);
                }
                paper->good = good, paper->done = true;
            });
        }
        if (joining_ && !joining_->done) return;
        if (const auto made = std::exchange(joining_, nullptr); made && !made->good) return log("account: the wallpaper can't be read"), void(paper_waits_ = false);
    }
    paper_waits_ = false;
    std::erase_if(w.mine, [&](const fs::path& f) { return f == file || f.parent_path() == pictures_folder(); });
    if (int(w.mine.size()) >= Wallpaper::kMost) w.mine.pop_back();
    w.mine.insert(w.mine.begin(), file), w.file = file;
    app.settings.save();
    state_["wallpaper"] = Json(Json::Object{{"of", wallpaper_mark(file)}, {"picture", picture}});
    forget_unused(app), save();
    want_ffmpeg(app);
}

// The player already chose this wallpaper on another device, so don't ask again.
void AccountSync::want_ffmpeg(App& app) {
    const fs::path& file = app.settings.wallpaper.file;
    if (app.visible && file.parent_path() == pictures_folder() && moves(file) && !app.animations.has_tool() && app.store.bringing() != kFfmpeg && !app.store.queued(kFfmpeg)) app.store.wanted = kFfmpeg;
}

void AccountSync::forget_unused(App& app) {
    const Wallpaper& w = app.settings.wallpaper;
    const auto worn = [&](const fs::path& file) { return file == w.file || std::find(w.mine.begin(), w.mine.end(), file) != w.mine.end(); };
    std::error_code ec;
    if (const fs::path joined = std::as_const(state_)["joined"].str_or(""); joined != w.file) {
        if (!joined.empty() && !worn(joined)) {
            for (const char* extension : {".jpg", ".png", ".gif", ".mp4"}) fs::remove(fs::path(joined).replace_extension(extension), ec);
            state_["joined"] = "";
        }
        if (w.file.parent_path() == pictures_folder() && w.file.filename().string().starts_with("w")) state_["joined"] = w.file.string();
    }
    std::vector<std::string> used{std::as_const(state_)["cover"].str_or("")};
    for (const std::string& address : addresses_of(std::as_const(state_)["wallpaper"]["picture"])) used.push_back(address);
    for (const Doc doc : {Home, Page})
        for (const Json& ref : std::as_const(state_)[kNames[doc]]["refs"].arr()) used.push_back(ref.str_or(""));
    if (!state_["own"].is_object()) return;
    std::erase_if(state_["own"].obj(), [&](const auto& one) {
        if (std::find(used.begin(), used.end(), one.first) != used.end() || (one.second["taken"].as_bool() && worn(one.second["file"].str_or("")))) return false;
        if (const fs::path file = one.second["file"].str_or(""); one.second["taken"].as_bool() && file.parent_path() == pictures_folder()) fs::remove(file, ec);
        return true;
    });
}

}  // namespace catui
