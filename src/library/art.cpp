#include "library/art.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

#include "core/kept.hpp"
#include "core/profiles.hpp"
#include "library/media.hpp"

namespace catui {

static fs::path imported_dir(const Game& game) { return data_dir() / "art" / game.system->id / game.stem(); }

// File names used by each service. Images are sorted by preference for a tile: the plain box comes
// before iiSU's framed one.
struct Service {
    const char* name;
    std::vector<const char*> art;
    const char* logo;
};
static const std::vector<Service>& services() {
    static const std::vector<Service> all = {
        {"iidb", {"boxart", "icon", "hero", "banner", "screenshot"}, "logo"},
        {"launchbox", {std::begin(kLaunchBoxArt), std::end(kLaunchBoxArt)}, kLaunchBoxLogo},
        {"steam", {std::begin(kSteamArt), std::end(kSteamArt)}, kSteamLogo},  // Copied by library/steam.
    };
    return all;
}
static constexpr const char* kArrivals = "arrivals.json";
static fs::path arrivals_file(const Game& game) { return game.media_dir() / kArrivals; }

static std::vector<std::string> names_in(const fs::path& folder) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (std::error_code failed; it->is_regular_file(failed)) out.push_back(it->path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
}
static bool has(const std::vector<std::string>& names, const std::string& name) { return std::binary_search(names.begin(), names.end(), name); }

// without the files of a wrong match (library/media)
static std::vector<std::string> media_names(const Game& game) {
    std::vector<std::string> names = names_in(game.media_dir());
    if (!has(names, kMediaLeft)) return names;
    try {
        std::set<std::string> left;
        const Json all = Json::parse(read_text(game.media_dir() / kMediaLeft));
        for (const Json& name : all.arr()) left.insert(name.str_or(""));
        std::erase_if(names, [&](const std::string& name) { return left.count(name) > 0; });
    } catch (const std::exception&) {
    }
    return names;
}

// Existing files for the given slots, following the names used by catui_media: numbered ones
// (screenshot-2.png), then the ones picked from the gallery (screenshot-id4512.png).
static std::vector<fs::path> files_of(const Game& game, const std::vector<std::string>& names, const std::vector<const char*>& slots,
                                      const std::vector<const char*>& exts = {".png", ".jpg", ".jpeg", ".gif"}) {
    std::vector<fs::path> out;
    const fs::path folder = game.media_dir();
    for (const char* slot : slots) {
        for (int n = 1; n <= 6; ++n)
            for (const char* ext : exts)
                if (const std::string name = std::string(slot) + (n > 1 ? "-" + std::to_string(n) : "") + ext; has(names, name)) out.push_back(folder / name);
        const std::string mark = std::string(slot) + "-id";
        for (auto it = std::lower_bound(names.begin(), names.end(), mark); it != names.end() && it->starts_with(mark); ++it)
            if (const std::string ext = fs::path(*it).extension().string(); std::any_of(exts.begin(), exts.end(), [&](const char* e) { return ext == e; })) out.push_back(folder / *it);
    }
    return out;
}

// Services sorted by arrivals.json. The ones not listed there keep their default order.
static std::vector<const Service*> in_order(const Game& game, const std::vector<std::string>& media) {
    std::vector<const Service*> out;
    if (has(media, kArrivals)) try {
        const Json names = Json::parse(read_text(arrivals_file(game)));
        for (const Json& name : names.arr())
            for (const Service& s : services())
                if (name.str_or("") == s.name && std::find(out.begin(), out.end(), &s) == out.end()) out.push_back(&s);
    } catch (const std::exception&) {
    }
    for (const Service& s : services())
        if (std::find(out.begin(), out.end(), &s) == out.end()) out.push_back(&s);
    return out;
}

void note_arrivals(const Game& game) {
    const std::vector<std::string> media = media_names(game);
    std::vector<std::string> noted;
    if (has(media, kArrivals)) try {
        const Json names = Json::parse(read_text(arrivals_file(game)));
        for (const Json& name : names.arr()) noted.push_back(name.str_or(""));
    } catch (const std::exception&) {
    }
    bool more = false;
    for (const Service& s : services()) {
        if (std::find(noted.begin(), noted.end(), s.name) != noted.end()) continue;
        std::vector<const char*> all = s.art;
        all.push_back(s.logo);
        if (!files_of(game, media, all).empty()) noted.push_back(s.name), more = true;
    }
    if (!more) return;
    Json list = Json::array();
    for (const std::string& n : noted) list.push(n);
    const std::string text = list.dump() + "\n";
    write_file(arrivals_file(game), text.data(), text.size());
}

// Images or logos of all services, followed by the imported ones with the given prefix.
static std::vector<fs::path> pictures(const Game& game, bool logo, const char* own) {
    std::vector<fs::path> out;
    std::error_code ec;
    const std::vector<std::string> media = media_names(game);
    for (const Service* s : in_order(game, media)) {
        const std::vector<fs::path> files = files_of(game, media, logo ? std::vector<const char*>{s->logo} : s->art);
        out.insert(out.end(), files.begin(), files.end());
    }
    std::vector<fs::path> mine;
    for (fs::directory_iterator it(imported_dir(game), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && is_picture(it->path()) && it->path().filename().string().starts_with(own)) mine.push_back(it->path());
    std::sort(mine.begin(), mine.end());
    out.insert(out.end(), mine.begin(), mine.end());
    return out;
}

bool is_picture(const fs::path& file) {
    std::string e = file.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".bmp";
}

std::vector<fs::path> art_of(const Game& game) { return pictures(game, false, "own"); }
fs::path banner_of(const std::vector<fs::path>& art) {
    for (const char* slot : {"hero", "launchbox_hero", "steam_hero", "banner", "launchbox_banner"})
        for (const fs::path& p : art)
            if (is_picture(p) && p.filename().string().starts_with(slot)) return p;
    return {};
}
std::vector<fs::path> logos_of(const Game& game) { return pictures(game, true, "logo"); }
std::vector<fs::path> web_art_of(const Game& game) {
    std::vector<fs::path> out = art_of(game);
    const auto addresses = game.web_addresses();
    std::erase_if(out, [&](const fs::path& p) { return p.parent_path() != game.media_dir() || !addresses.count(p.filename().string()); });
    return out;
}

std::string media_name(const std::vector<fs::path>& files, size_t k) {
    const fs::path media = data_dir() / "media";
    auto of_game = [&](const fs::path& f) {
        const auto [end, _] = std::mismatch(media.begin(), media.end(), f.begin(), f.end());
        return end == media.end();
    };
    if (of_game(files[k])) return files[k].parent_path().filename().string();
    const auto own = std::count_if(files.begin(), files.begin() + ptrdiff_t(k) + 1, [&](const fs::path& f) { return !of_game(f); });
    return tr("custom ", "custom ") + std::to_string(own);
}

std::vector<fs::path> seen_of(const Game& game) {
    std::vector<fs::path> out = art_of(game);
    for (const std::string& name : media_names(game)) {
        std::string e = fs::path(name).extension().string();
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e == ".gif" || e == ".webp" || e == ".mp4" || e == ".webm") out.push_back(game.media_dir() / name);
    }
    return out;
}

bool is_sound(const fs::path& file) {
    std::string e = file.extension().string();
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return e == ".mp3" || e == ".ogg" || e == ".wav";
}

std::vector<fs::path> sounds_of(const Game& game) {
    std::vector<fs::path> out = files_of(game, media_names(game), {"soundbite"}, {".mp3", ".ogg", ".wav"}), mine;
    std::error_code ec;
    for (fs::directory_iterator it(imported_dir(game), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && is_sound(it->path()) && it->path().filename().string().starts_with("sound")) mine.push_back(it->path());
    std::sort(mine.begin(), mine.end());
    out.insert(out.end(), mine.begin(), mine.end());
    return out;
}

std::vector<Offer> offers_of(const Game& game, ArtKind kind) {
    std::vector<Offer> out;
    try {
        const Json j = Json::parse(read_text(game.media_dir() / "iidb.json"));
        std::map<int64_t, std::string> here;
        for (const auto& [name, kept] : j["media"].obj()) here[kept["id"].as_int()] = kept["file"].str_or("");
        const std::vector<const char*> slots = kind == ArtKind::Sound ? std::vector<const char*>{"soundbite"}
                                               : kind == ArtKind::Logo ? std::vector<const char*>{"logo"}
                                                                       : services().front().art;
        std::error_code ec;
        for (const char* slot : slots)
            for (const Json& item : j["gallery"][slot].is_array() ? j["gallery"][slot].arr() : Json::Array{}) {
                Offer o;
                o.id = item["id"].as_int(), o.name = item["display_name"].str_or(""), o.seconds = int((item["duration_ms"].as_int() + 999) / 1000);
                const std::string url = item["url"].str_or("");
                o.moves = item["mime_type"].str_or("") == "image/gif" || url.substr(0, url.find('?')).ends_with(".gif");
                if (const auto it = here.find(o.id); it != here.end() && fs::is_regular_file(game.media_dir() / it->second, ec)) o.file = game.media_dir() / it->second;
                if (const fs::path t = game.media_dir() / item["thumb"].str_or("-"); o.file.empty() && fs::is_regular_file(t, ec)) o.thumb = t;
                out.push_back(std::move(o));
            }
    } catch (const std::exception&) {
    }
    return out;
}

fs::path import_art(const Game& game, const fs::path& file, ArtKind as) {
    if (as == ArtKind::Sound ? !is_sound(file) : load_image(file.string()).empty()) return {};
    const fs::path dir = imported_dir(game);
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int n = 1; n < 1000; ++n) {  // own1.png, own2.jpg... Never overwrite an existing file.
        const char* name = as == ArtKind::Logo ? "logo" : as == ArtKind::Sound ? "sound" : "own";
        const fs::path to = dir / (name + std::to_string(n) + file.extension().string());
        if (fs::exists(to, ec)) continue;
        return fs::copy_file(file, to, ec) ? to : fs::path();
    }
    return {};
}

static fs::path book_file() { return profile_config_dir() / "art.json"; }
static const char* const kSounds[2] = {"hover_sound", "opening_sound"};
// Keys in art.json, by ArtPlace: image and crop.
static const char* const kNames[3][2] = {{"library", "crop"}, {"dock", "dock_crop"}, {"discord", "discord_crop"}};

Json crop_json(const Crop& crop) {
    Json j = Json::array();
    j.push(crop.zoom), j.push(crop.x), j.push(crop.y);
    return j;
}

Crop crop_of(const Json& j) {
    if (!j.is_array() || j.arr().size() != 3) return {};
    const auto& a = j.arr();
    return {std::clamp(float(a[0].as_number(1)), 1.f, kMostCrop), std::clamp(float(a[1].as_number()), -1.f, 1.f), std::clamp(float(a[2].as_number()), -1.f, 1.f)};
}

void ArtBook::load() {
    if (from_ == profile_config_dir()) return;
    from_ = profile_config_dir(), logo_.clear(), sound_[0].clear(), sound_[1].clear();
    for (Worn& p : places_) p = {};
    const Json j = read_kept(book_file());
    for (int p = 0; p < int(std::size(kNames)); ++p) {
        for (const auto& [game, art] : j[kNames[p][0]].obj()) places_[p].art[game] = art.str_or("");
        for (const auto& [game, crop] : j[kNames[p][1]].obj()) places_[p].crop[game] = crop_of(crop);
    }
    for (const auto& [game, logo] : j["logo"].obj()) logo_[game] = logo.str_or("");
    for (int p = 0; p < 2; ++p)
        for (const auto& [game, sound] : j[kSounds[p]].obj()) sound_[p][game] = sound.str_or("");
}

fs::path ArtBook::worn(ArtPlace place, const fs::path& game) {
    load();
    const auto& art = places_[int(place)].art;
    const auto it = art.find(game.string());
    return it == art.end() ? fs::path() : it->second;
}

Crop ArtBook::crop(ArtPlace place, const fs::path& game) {
    load();
    const auto& crop = places_[int(place)].crop;
    const auto it = crop.find(game.string());
    return it == crop.end() ? Crop{} : it->second;
}

void ArtBook::set(ArtPlace place, const fs::path& game, const fs::path& art, const Crop& crop) {
    load();
    Worn& p = places_[int(place)];
    if (art.empty()) p.art.erase(game.string());
    else p.art[game.string()] = art;
    if (crop == Crop{}) p.crop.erase(game.string());
    else p.crop[game.string()] = crop;
    ++chosen_;
    save();
}

std::optional<fs::path> ArtBook::chosen_logo(const fs::path& game) {
    load();
    std::error_code ec;
    if (const auto it = logo_.find(game.string()); it != logo_.end() && (it->second.empty() || fs::exists(it->second, ec))) return it->second;
    return {};
}

fs::path ArtBook::logo(const Game& game) {
    if (const auto chosen = chosen_logo(game.path)) return *chosen;
    for (const fs::path& p : logos_of(game))
        // Don't pick an imported image by default.
        if (p.parent_path() == game.media_dir()) return p;
    return {};
}

void ArtBook::set_logo(const fs::path& game, const fs::path& logo) {
    load();
    logo_[game.string()] = logo;
    save();
}

std::string ArtBook::web_picture(const Game& game) {
    if (const std::string url = game.web_address(worn(ArtPlace::Discord, game.path)); !url.empty()) return url;
    const std::vector<fs::path> all = web_art_of(game);
    return all.empty() ? "" : game.web_address(all.front());
}

fs::path ArtBook::sound(SoundPlace place, const Game& game) {
    load();
    const auto& chosen = sound_[int(place)];
    std::error_code ec;
    if (const auto it = chosen.find(game.path.string()); it != chosen.end() && (it->second == kSilence || fs::exists(it->second, ec))) return it->second;
    if (place == SoundPlace::Opening) return {};
    for (const fs::path& s : sounds_of(game))
        // Don't pick an imported sound by default.
        if (s.parent_path() == game.media_dir()) return s;
    return {};
}

void ArtBook::set_sound(SoundPlace place, const fs::path& game, const fs::path& sound) {
    load();
    if (sound.empty()) sound_[int(place)].erase(game.string());
    else sound_[int(place)][game.string()] = sound;
    save();
}

void ArtBook::save() const {
    Json j = Json::object();
    j["logo"] = Json::object();
    for (int p = 0; p < int(std::size(kNames)); ++p) {
        j[kNames[p][0]] = Json::object(), j[kNames[p][1]] = Json::object();
        for (const auto& [g, a] : places_[p].art) j[kNames[p][0]][g] = a.string();
        for (const auto& [g, c] : places_[p].crop) j[kNames[p][1]][g] = crop_json(c);
    }
    for (const auto& [g, l] : logo_) j["logo"][g] = l.string();
    for (int p = 0; p < 2; ++p) {
        j[kSounds[p]] = Json::object();
        for (const auto& [g, s] : sound_[p]) j[kSounds[p]][g] = s.string();
    }
    write_kept(book_file(), j);
}

// Cache key: file, plus the size if it's not the one used for tiles.
static std::string key_of(const fs::path& file, int longest) {
    return longest == kTilePicture ? file.string() : std::to_string(longest) + "|" + file.string();
}
static fs::path file_of(const std::string& key, int& longest) {
    const size_t bar = key.find('|');
    longest = bar == std::string::npos || bar > 5 ? kTilePicture : std::stoi(key.substr(0, bar));
    return longest == kTilePicture ? fs::path(key) : fs::path(key.substr(bar + 1));
}

// Loads an image at the given size. Resized copies are cached in art-small/, since decoding the
// originals (1024 px or more) is ten times slower.
static Image read_small(const fs::path& file, int most) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) return {};
    const auto time = int64_t(fs::last_write_time(file, ec).time_since_epoch().count());
    const fs::path small = data_dir() / "art-small" / (std::to_string(std::hash<std::string>{}(file.string())) + "-" + std::to_string(size) + "-" +
                                                       std::to_string(time) + (most == kTilePicture ? "" : "-" + std::to_string(most)) + ".png");
    if (Image kept = load_image(small.string()); !kept.empty()) return kept;
    Image whole = load_image(file.string());
    const int longest = std::max(whole.w, whole.h);
    if (longest <= most) return whole;
    whole = fit_inside(whole, int(int64_t(whole.w) * most / longest), int(int64_t(whole.h) * most / longest));
    fs::create_directories(small.parent_path(), ec);
    save_png(small.string(), whole);
    return whole;
}

// Loader thread. Images needed by the current frame go first, newest first, then the preloaded
// ones.
struct ArtBook::Reader {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::string> first, later;
    std::vector<std::pair<std::string, std::shared_ptr<const Image>>> came;
    struct Fit {
        std::shared_ptr<const Image> of;
        int w, h;
        Crop crop;
        Image made;
    };
    std::deque<Fit> fits;
    std::vector<Fit> fitted;
    bool stop = false;
    std::thread thread{[this] {
        for (;;) {
            std::string file;
            Fit fit;
            {
                std::unique_lock hold(lock);
                wake.wait(hold, [&] { return stop || !first.empty() || !fits.empty() || !later.empty(); });
                if (stop) return;
                if (first.empty() && !fits.empty()) fit = std::move(fits.front()), fits.pop_front();
                else {
                    auto& from = first.empty() ? later : first;
                    file = std::move(from.front()), from.pop_front();
                }
            }
            if (fit.of) {
                fit.made = cover_fit(*fit.of, fit.w, fit.h, fit.crop);
                std::lock_guard hold(lock);
                fitted.push_back(std::move(fit));
                continue;
            }
            int longest = kTilePicture;
            Image read = read_small(file_of(file, longest), longest);
            const auto image = read.empty() ? nullptr : std::make_shared<const Image>(std::move(read));
            if (image && longest == kTilePicture) image->see_through(), fit = {image, kOrbPicture, kOrbPicture, {}, cover_fit(*image, kOrbPicture, kOrbPicture)};
            std::lock_guard hold(lock);
            came.emplace_back(std::move(file), image);
            if (fit.of) fitted.push_back(std::move(fit));
        }
    }};
    ~Reader() {
        {
            std::lock_guard hold(lock);
            stop = true;
        }
        wake.notify_one();
        thread.join();
    }
};

ArtBook::ArtBook() = default;
ArtBook::~ArtBook() = default;

void ArtBook::read_apart(bool on) {
    if (on && !reader_) reader_ = std::make_unique<Reader>();
    if (!on) reader_.reset(), asked_.clear();
}

void ArtBook::want(const fs::path& file, bool first) {
    const std::string key = file.string();
    std::lock_guard hold(reader_->lock);
    const auto [at, made] = asked_.try_emplace(key, first);
    if (made) (first ? reader_->first.push_front(key) : reader_->later.push_back(key));
    else if (first && !at->second) {  // It was being preloaded, but now a frame needs it.
        at->second = true;
        auto& later = reader_->later;
        if (const auto it = std::find(later.begin(), later.end(), key); it != later.end()) later.erase(it), reader_->first.push_front(key);
    }
    reader_->wake.notify_one();
}

std::shared_ptr<const Image> ArtBook::keep(const std::string& file, std::shared_ptr<const Image> image, bool wanted) {
    // The large ones are only for what is in focus.
    constexpr int kMostLarge = 5;
    for (;;) {
        int large = 0;
        auto oldest = images_.end();
        for (auto it = images_.begin(); it != images_.end(); ++it) {
            int longest = 0;
            if (file_of(it->first, longest); longest == kTilePicture) continue;
            ++large;
            if (it->second.image.use_count() <= 1 && it->second.frame + 1 < frame_ && (oldest == images_.end() || it->second.used < oldest->second.used)) oldest = it;
        }
        if (large < kMostLarge || oldest == images_.end()) break;
        images_.erase(oldest);
    }
    while (images_.size() >= 64) {
        auto oldest = images_.end();
        for (auto it = images_.begin(); it != images_.end(); ++it)
            if (it->second.image.use_count() <= 1 && it->second.frame + 1 < frame_ && (oldest == images_.end() || it->second.used < oldest->second.used)) oldest = it;
        if (oldest == images_.end()) break;
        images_.erase(oldest);
    }
    Kept& k = images_[file];
    return k.used = ++asks_, k.frame = wanted ? frame_ : 0, k.image = std::move(image);
}

void ArtBook::update() {
    ++frame_;
    if (!reader_) return;
    std::lock_guard hold(reader_->lock);
    // Each one is scaled and sent to the graphics card in the frame it arrives, so only take a few.
    constexpr size_t kAtOnce = 3;
    const auto end = reader_->came.begin() + ptrdiff_t(std::min(kAtOnce, reader_->came.size()));
    for (auto it = reader_->came.begin(); it != end; ++it) {
        auto& [name, picture] = *it;
        const auto asked = asked_.find(name);
        // Nobody is waiting for preloaded images, so don't trigger a redraw.
        const bool wanted = asked != asked_.end() && asked->second;
        if (wanted) ++arrived_;
        if (picture && !picture->see_through() && std::max(picture->w, picture->h) <= kTilePicture) fresh_.push_back(picture);
        ++loaded_;
        keep(name, std::move(picture), wanted);
        if (asked != asked_.end()) asked_.erase(asked);
    }
    reader_->came.erase(reader_->came.begin(), end);
    for (Reader::Fit& f : reader_->fitted) {
        fitting_.erase({f.of.get(), f.w, f.h, f.crop.zoom, f.crop.x, f.crop.y});
        keep_fitted(f.of, f.crop, std::move(f.made));
    }
    reader_->fitted.clear();
}

void ArtBook::fit_ahead(const fs::path& file, int w, int h, const Crop& crop) {
    if (!reader_ || file.empty()) return;
    const auto it = images_.find(key_of(file, kTilePicture));
    if (it == images_.end() || !it->second.image) return;
    const auto& image = it->second.image;
    if (fitted_before(image, w, h, crop) || !fitting_.insert({image.get(), w, h, crop.zoom, crop.x, crop.y}).second) return;
    std::lock_guard hold(reader_->lock);
    reader_->fits.push_back({image, w, h, crop, {}});
    reader_->wake.notify_one();
}

std::shared_ptr<const Image> ArtBook::take_fresh() {
    while (!fresh_.empty()) {
        const auto image = fresh_.front().lock();
        fresh_.pop_front();
        if (image) return image;
    }
    return nullptr;
}

std::shared_ptr<const Image> ArtBook::image(const fs::path& file, int longest) {
    if (!reader_) return image_now(file, longest);
    const std::string key = key_of(file, longest);
    if (const auto it = images_.find(key); it != images_.end()) return it->second.used = ++asks_, it->second.frame = frame_, it->second.image;
    want(key, true);
    return nullptr;
}

const Image* ArtBook::fitted_before(const std::shared_ptr<const Image>& image, int w, int h, const Crop& crop) {
    const auto it = fitted_.find({image.get(), w, h, crop.zoom, crop.x, crop.y});
    if (it == fitted_.end() || it->second.of.lock() != image) return nullptr;
    return it->second.used = ++asks_, &it->second.made;
}

void ArtBook::keep_fitted(const std::shared_ptr<const Image>& image, const Crop& crop, Image made) {
    constexpr size_t kMost = 2 << 20;  // Pixels, 8 MB.
    const size_t size = made.px.size();
    if (size > kMost / 4) return;
    Fitted& f = fitted_[{image.get(), made.w, made.h, crop.zoom, crop.x, crop.y}];
    fitted_pixels_ += size - f.made.px.size(), f = {image, std::move(made), ++asks_};
    while (fitted_pixels_ > kMost) {
        const auto oldest = std::min_element(fitted_.begin(), fitted_.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
        fitted_pixels_ -= oldest->second.made.px.size(), fitted_.erase(oldest);
    }
}

Image ArtBook::fitted(const std::shared_ptr<const Image>& image, int w, int h, const Crop& crop) {
    if (const Image* before = fitted_before(image, w, h, crop)) return *before;
    Image made = cover_fit(*image, w, h, crop);
    keep_fitted(image, crop, made);
    return made;
}

bool ArtBook::awaits(const fs::path& file) const { return reader_ && !file.empty() && asked_.count(key_of(file, kTilePicture)); }

void ArtBook::ahead(const fs::path& file) {
    if (file.empty() || images_.count(file.string())) return;
    if (!reader_) return void(image_now(file));
    want(file, false);
}

std::shared_ptr<const Image> ArtBook::image_now(const fs::path& file, int longest) {
    const std::string key = key_of(file, longest);
    if (const auto it = images_.find(key); it != images_.end()) return it->second.used = ++asks_, it->second.frame = frame_, it->second.image;
    Image read = read_small(file, longest);
    return keep(key, read.empty() ? nullptr : std::make_shared<const Image>(std::move(read)));
}

}  // namespace catui
