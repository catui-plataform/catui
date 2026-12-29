#include "ui/account_sync.hpp"

#include <algorithm>
#include <system_error>

#include "core/kept.hpp"
#include "core/profiles.hpp"
#include "gfx/blocks.hpp"
#include "library/media.hpp"
#include "ui/app.hpp"
#include "ui/banner.hpp"

namespace catui {
namespace {

constexpr const char* kNames[] = {"settings", "home", "page"};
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
constexpr double kPace = 0.5, kSettle = 3, kPatience = 10, kAnswer = 20, kAgain = 30;

fs::path state_file() { return profile_config_dir() / "synced.json"; }
fs::path pictures_folder() { return data_dir() / "account"; }
Json clone(const Json& j) { return j.is_null() ? Json::object() : Json::parse(j.dump()); }  // Copies share their contents.
bool is_piece(const std::string& address) { return address.starts_with(kPiece); }
bool is_address(const std::string& a) {
    if (!is_piece(a)) return a.starts_with("https://");
    const std::string mark = a.substr(std::string_view(kPiece).size());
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

Tile alone(const fs::path& file) {
    Tile t;
    t.art = file, t.at = {0, 0, 2, 2};
    return t;
}

}  // namespace

void AccountSync::save() const { write_kept(state_file(), state_); }

void AccountSync::open(App& app) {
    const std::string address = app.account.token.substr(0, app.account.token.find('.')), of = state_file().string() + "|" + address;
    if (of == of_) return;
    of_ = of, step_ = Step::Idle, versions_.clear(), wanted_.clear(), job_.stop(), bringing_.clear();
    state_ = read_kept(state_file());
    if (std::as_const(state_)["of"].str_or("") != address) state_ = Json::object(), state_["of"] = address;
    std::error_code ec;
    for (const auto& [address_of_it, own] : std::as_const(state_)["own"].obj())
        if (own["taken"].as_bool() && !fs::exists(own["file"].str_or(""), ec)) wanted_.push_back(address_of_it);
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
    if (screen_ != screen) due_[Page] |= screen_ == "profile", screen_ = screen;  // Its cover may have changed.
    hear(app), bring(app);
    // Pictures are requested over the same connection, one at a time.
    if (step_ == Step::Gather) return gather(app);
    if (step_ == Step::Send && app.time >= bring_next_) {
        const std::string mark = missing_.back();
        missing_.pop_back(), bring_next_ = app.time + kPace;
        SharedPiece p;
        if (const auto it = packed_.pieces.find(mark); it != packed_.pieces.end()) p = it->second;
        // It came from the account, but the server doesn't have it anymore.
        else if (const Image image = load_image(std::as_const(state_)["own"][kPiece + mark]["file"].str_or("")); !image.empty()) p = pack_blocks(image, image.see_through());
        if (!p.data.empty()) {
            app.friends.ask_saved(Json(Json::Object{{"type", "keep_piece"}, {"of", mark}, {"w", p.w}, {"h", p.h}, {"clear", p.clear}, {"data", base64(p.data)}}));
        }
        if (missing_.empty()) state_[kNames[doc_]]["mark"] = mark_, save(), packed_ = {}, idle(app.time);
        return;
    }
    if (step_ == Step::Take || step_ == Step::Keep) return app.time - since_ > kAnswer ? idle(app.time + kAgain) : void();
    if (step_ != Step::Idle || app.time < quiet_) return;
    for (const Doc doc : {Settings, Home, Page}) {
        if (!due_[doc]) continue;
        // Don't replace what the player is changing. Settings can still be sent if there is nothing new to take.
        if (doc == Settings ? screen == "settings" && outdated(doc) : (screen == "home" || screen == "profile") && app.screen().goes_back()) continue;
        if (doc != Settings && app.library.scanning()) continue;
        return begin(app, doc);
    }
}

bool AccountSync::outdated(Doc doc) const {
    const auto it = versions_.find(kNames[doc]);
    return it != versions_.end() && it->second > 0 && it->second != int(state_[kNames[doc]]["version"].as_int());
}

void AccountSync::begin(App& app, Doc doc) {
    due_[doc] = false, doc_ = doc, since_ = app.time;
    const Json& known = std::as_const(state_)[kNames[doc]];
    const int theirs = versions_[kNames[doc]], mine = int(known["version"].as_int());
    std::error_code ec;
    bool changed;
    if (doc == Settings) data_ = settings_now(app), pieces_.clear(), changed = data_.dump() != known["data"].dump();
    else mark_ = mark(app, doc), changed = known["mark"].str_or("") != mark_ && fs::exists(HomeLayout::file(doc == Page), ec);
    // Settings are merged. A layout can't be, so the one changed last on this device wins.
    if (outdated(doc) && (doc == Settings || !mine || !changed)) {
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
            if (bringing_ != kPiece + j["of"].str_or("-")) continue;
            const std::string data = j["data"].str_or("");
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
        if (type == "took") {
            idle(app.time);
            if (doc_ == Settings && app.on("settings")) due_[doc_] = true;
            else if (doc_ == Settings) take_settings(app, j["data"], version);
            else if (std::as_const(state_)[kNames[doc_]]["version"].as_int() && std::as_const(state_)[kNames[doc_]]["mark"].str_or("") != mark(app, doc_)) due_[doc_] = true;
            else if (app.screen().goes_back() && (app.on("home") || app.on("profile"))) due_[doc_] = true;
            else take_layout(app, doc_, j["data"], version);
            continue;
        }
        Json& known = state_[kNames[doc_]];
        known["version"] = version;
        if (doc_ == Settings) {
            known["data"] = data_, state_["device"] = catui::Settings::shared_device();
            save(), idle(app.time);
            continue;
        }
        known["data"] = FriendsLink::mark_of(data_.dump());
        missing_.clear();
        for (const Json& mark : j["missing"].arr()) missing_.push_back(mark.str_or(""));
        // Until they are all sent it counts as changed, so it's sent again if it's interrupted.
        known["mark"] = missing_.empty() ? mark_ : "";
        forget_unused(), save();
        if (missing_.empty()) packed_ = {}, idle(app.time);
        else step_ = Step::Send;
    }
}

// The settings of this device, in the format of the account. Parts of other devices, and those from
// a newer version, stay as they were.
Json AccountSync::settings_now(App& app) const {
    const Json base = clone(state_["settings"]["data"]);
    Json now = app.settings.shared(app.profiles.all().size() == 1);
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
    if (device.is_object()) state_["device"] = catui::Settings::shared_device();
    settings_ = app.settings.changes, due_[Settings] = true;
    save();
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
    const fs::path folder = p.file.parent_path();
    if (folder.parent_path().parent_path() == data_dir() / "media") {
        const auto [at, made] = addresses_.try_emplace(folder);
        if (made) at->second = Game::web_addresses_in(folder);
        if (const auto it = at->second.find(p.file.filename().string()); it != at->second.end() && is_address(it->second)) return known(it->second);
    }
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
            const std::string mark = address.substr(std::string_view(kPiece).size());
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
    const fs::path file = pictures_folder() / (is_piece(address) ? address.substr(std::string_view(kPiece).size()) + ".png" : "u" + FriendsLink::mark_of(address) + picture_extension(address));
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
    forget_unused(), save();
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
    if (is_piece(bringing_)) app.friends.ask_saved(Json(Json::Object{{"type", "take_piece"}, {"of", bringing_.substr(std::string_view(kPiece).size())}}));
    else if (!job_.start({beside(kMediaProgram).string(), kMediaPicture, bringing_, to})) brought(app, false);
}

// One that failed is tried again the next time CATui opens.
void AccountSync::brought(App& app, bool good) {
    const std::string address = std::exchange(bringing_, "");
    if (!good) return log("account: no image %s", address.c_str());
    const fs::path file = std::as_const(state_)["own"][address]["file"].str_or("");
    app.art.changed(file), app.animations.changed(file);
    if (!refresh_) refresh_ = true, refresh_at_ = app.time + 2;
    if (address == std::as_const(state_)["cover"].str_or("")) wear_cover(app), state_[kNames[Page]]["mark"] = mark(app, Page), save();
}

void AccountSync::forget_unused() {
    std::vector<std::string> used{std::as_const(state_)["cover"].str_or("")};
    for (const Doc doc : {Home, Page})
        for (const Json& ref : std::as_const(state_)[kNames[doc]]["refs"].arr()) used.push_back(ref.str_or(""));
    if (!state_["own"].is_object()) return;
    std::erase_if(state_["own"].obj(), [&](const auto& one) {
        if (std::find(used.begin(), used.end(), one.first) != used.end()) return false;
        std::error_code ec;
        if (const fs::path file = one.second["file"].str_or(""); one.second["taken"].as_bool() && file.parent_path() == pictures_folder()) fs::remove(file, ec);
        return true;
    });
}

}  // namespace catui
