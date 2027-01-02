#include "library/achievements.hpp"

#include <SDL3/SDL_platform.h>
#include <SDL3/SDL_timer.h>
#ifndef _WIN32
#include <sys/utsname.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

#include "core/hash.hpp"
#include "core/kept.hpp"
#include "core/platform.hpp"
#include "core/profiles.hpp"
#include "library/disc.hpp"
#include "library/emulators.hpp"
#include "rc_api_info.h"
#include "rc_api_runtime.h"
#include "rc_api_user.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_hash.h"
#include "rc_runtime_types.h"
#include "session/session.hpp"

namespace catui {
namespace {

constexpr int64_t kWeek = 7 * 24 * 3600;
constexpr double kQuiet = 30;  // Seconds without requests before the program is closed.
constexpr uint32_t kNotes = 101000000;  // Ids from here on are messages from the server, not achievements.
constexpr int kOk = 200;
constexpr uint64_t kAgain = 60000;  // ms before sending again what could not be sent.

thread_local bool t_apart = false;  // In a frame, in the thread of the core.

const char* server() { return std::getenv("CATUI_ACHIEVEMENTS_SERVER"); }  // for the tests

fs::path account_file() { return profile_config_dir() / "retroachievements.json"; }
fs::path progress_file() { return profile_data_dir() / "achievements.json"; }
fs::path waiting_file() { return profile_data_dir() / "achievements-waiting.json"; }
fs::path folder() { return data_dir() / "achievements"; }

unsigned console_of(const Game& game) {
    static const std::map<std::string_view, unsigned> all = {
        {"snes", RC_CONSOLE_SUPER_NINTENDO}, {"gba", RC_CONSOLE_GAMEBOY_ADVANCE}, {"gb", RC_CONSOLE_GAMEBOY}, {"nes", RC_CONSOLE_NINTENDO}, {"megadrive", RC_CONSOLE_MEGA_DRIVE},
        {"n64", RC_CONSOLE_NINTENDO_64}, {"nds", RC_CONSOLE_NINTENDO_DS}, {"dreamcast", RC_CONSOLE_DREAMCAST}, {"ps1", RC_CONSOLE_PLAYSTATION}, {"ps2", RC_CONSOLE_PLAYSTATION_2}, {"psp", RC_CONSOLE_PSP}};
    if (!game.system) return 0;
    const auto it = all.find(game.system->id);
    if (it == all.end()) return 0;
    return it->second == RC_CONSOLE_GAMEBOY && lower(game.path.extension().string()) == ".gbc" ? unsigned(RC_CONSOLE_GAMEBOY_COLOR) : it->second;
}

std::string system_name() {
#ifdef _WIN32
    return "Windows 10.0";
#else
    utsname u{};
    int major = 0, minor = 0;
    if (uname(&u) == 0) std::sscanf(u.release, "%d.%d", &major, &minor);
    return std::string(SDL_GetPlatform()) + " " + std::to_string(major) + "." + std::to_string(minor);
#endif
}

// Reads the compressed discs, rcheevos only knows the plain ones.
struct OpenTrack {
    explicit OpenTrack(const fs::path& file) : disc(file) {}
    DiscImage disc;
    DiscImage::Track track;
};
const rc_hash_cdreader_t kCompressed = {
    [](const char* path, uint32_t which) -> void* {
        auto open = std::make_unique<OpenTrack>(fs::path(path));
        const auto& all = open->disc.tracks();
        const auto size = [](const DiscImage::Track& a, const DiscImage::Track& b) { return a.size < b.size; };
        auto it = all.end();
        if (which == RC_HASH_CDTRACK_FIRST_DATA) it = std::find_if(all.begin(), all.end(), [](const DiscImage::Track& t) { return t.data; });
        else if (which == RC_HASH_CDTRACK_LARGEST) it = std::max_element(all.begin(), all.end(), size);
        else if (which == RC_HASH_CDTRACK_LAST) it = all.empty() ? all.end() : all.end() - 1;
        else if (which && which <= all.size()) it = all.begin() + which - 1;
        if (it == all.end()) return nullptr;
        open->track = *it;
        return open.release();
    },
    [](void* open, uint32_t sector, void* to, size_t most) -> size_t {
        auto& [disc, track] = *static_cast<OpenTrack*>(open);
        if (sector < track.start || (track.size && sector - track.start >= track.size)) return 0;
        const std::string data = disc.sector(sector);
        most = std::min(most, data.size());
        return std::memcpy(to, data.data(), most), most;
    },
    [](void* open) { delete static_cast<OpenTrack*>(open); },
    [](void* open) { return static_cast<OpenTrack*>(open)->track.start; },
    nullptr};

std::string hash_of(const std::string& path, unsigned console) {
    char hash[33] = {};
    rc_hash_iterator_t it;
    rc_hash_initialize_iterator(&it, path.c_str(), nullptr, 0);
    if (const std::string kind = lower(fs::path(path).extension().string()); kind == ".chd" || kind == ".cso") it.callbacks.cdreader = kCompressed;
    const bool found = rc_hash_generate(hash, console, &it);
    rc_hash_destroy_iterator(&it);
    return found ? hash : "";
}

Json read_json(const fs::path& file) {
    try {
        if (const std::string text = read_text(file); !text.empty()) return Json::parse(text);
    } catch (const std::exception& e) {
        log("%s: %s", file.string().c_str(), e.what());
    }
    return Json::object();
}

// "7/10", "1,200/20,000" or "70%"
void read_progress(std::string text, Achievement& a) {
    std::erase(text, ',');
    int now = 0, of = 0;
    a.now = a.of = 0;
    if (std::sscanf(text.c_str(), "%d/%d", &now, &of) == 2 && of > 0) a.now = now, a.of = of;
    else if (std::sscanf(text.c_str(), "%d%%", &now) == 1) a.now = now, a.of = 100;
}

// The same answers after which rc_client tries again.
bool try_again(int status) { return status == RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR || status == 429 || status >= 502; }

std::string field(const std::string& post, const std::string& name) {
    for (size_t at = 0; at < post.size();) {
        const size_t end = std::min(post.find('&', at), post.size());
        if (post.compare(at, name.size() + 1, name + "=") == 0) return post.substr(at + name.size() + 1, end - at - name.size() - 1);
        at = end + 1;
    }
    return "";
}

Achievement from_client(const rc_client_achievement_t& one) {
    Achievement a{one.id, one.title ? one.title : "", one.description ? one.description : "", one.badge_name, int(one.points), one.rarity};
    a.won = one.unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE, a.hardcore = one.unlocked & RC_CLIENT_ACHIEVEMENT_UNLOCKED_HARDCORE;
    read_progress(one.measured_progress, a);
    return a;
}

Json to_json(const AchievementSet& set) {
    Json all = Json::array();
    for (const Achievement& a : set.all) {
        Json one = Json::object();
        one["id"] = a.id, one["title"] = a.title, one["text"] = a.text, one["badge"] = a.badge, one["points"] = a.points, one["rarity"] = a.rarity;
        if (a.part) one["part"] = a.part;
        all.push(std::move(one));
    }
    Json boards = Json::array();
    for (const Leaderboard& b : set.boards) {
        Json one = Json::object();
        one["id"] = b.id, one["title"] = b.title, one["text"] = b.text;
        if (b.part) one["part"] = b.part;
        boards.push(std::move(one));
    }
    Json out = Json::object();
    Json parts = Json::array();
    for (const AchievementSet::Part& p : set.parts) {
        Json one = Json::object();
        one["id"] = p.id, one["game"] = p.game, one["title"] = p.title;
        parts.push(std::move(one));
    }
    out["achievements"] = std::move(all), out["boards"] = std::move(boards), out["parts"] = std::move(parts);
    return out;
}

AchievementSet set_from(const Json& from) {
    AchievementSet set;
    const Json &all = from["achievements"], &boards = from["boards"], &parts = from["parts"];
    if (parts.is_array())
        for (const Json& one : parts.arr()) set.parts.push_back({uint32_t(one["id"].as_int()), uint32_t(one["game"].as_int()), one["title"].str_or("")});
    if (boards.is_array())
        for (const Json& one : boards.arr()) set.boards.push_back({uint32_t(one["id"].as_int()), one["title"].str_or(""), one["text"].str_or(""), int(one["part"].as_int())});
    if (all.is_array())
        for (const Json& one : all.arr())
            set.all.push_back({uint32_t(one["id"].as_int()), one["title"].str_or(""), one["text"].str_or(""), one["badge"].str_or(""), int(one["points"].as_int()), float(one["rarity"].as_number())}), set.all.back().part = int(one["part"].as_int());
    return set;
}

// Keeps what the player earned and the progress, which don't come with the list.
void keep_won(const AchievementSet& from, AchievementSet& to) {
    std::map<uint32_t, const Achievement*> old;
    for (const Achievement& a : from.all) old[a.id] = &a;
    for (Achievement& a : to.all)
        if (const auto it = old.find(a.id); it != old.end()) a.won = it->second->won, a.hardcore = it->second->hardcore, a.now = it->second->now, a.of = it->second->of;
}

rc_api_server_response_t response_of(int status, const std::string& body) { return {body.c_str(), body.size(), status}; }

}  // namespace

AchievementCount AchievementSet::count(int part) const {
    AchievementCount n;
    for (const Achievement& a : all)
        if (a.part == part) ++n.of, n.won += a.won;
    return n;
}
int AchievementSet::points(int part) const {
    int n = 0;
    for (const Achievement& a : all) n += a.part == part ? a.points : 0;
    return n;
}
int AchievementSet::points_won(int part) const {
    int n = 0;
    for (const Achievement& a : all) n += a.part == part && a.won ? a.points : 0;
    return n;
}

Achievements::Achievements() {
    if (server()) rc_api_set_host(server()), rc_api_set_image_host(server()), trying = std::getenv("CATUI_HARDCORE");
}

Achievements::~Achievements() {
    worker_.stop();
    if (client_) rc_client_destroy(client_);
}

// From the emulator support page of RetroAchievements. gpSP, Snes9x 2010, PCSX ReARMed and the cores of
// Dolphin and Citra are refused there. ARMSX2 is there as an app, and our core is the same emulator. PCSX2 earns them by itself, see lend().
bool Achievements::runs_on(const std::string& core) {
    static const std::set<std::string> all = {"snes9x", "mgba", "mesen", "fceumm", "genesis_plus_gx", "picodrive", "mupen64plus_next", "mupen64plus_next_gles3", "parallel_n64",
                                              "melonds", "melondsds", "swanstation", "mednafen_psx_hw", "ppsspp", "flycast", "armsx2", "pcsx2_standalone"};
    return all.count(core) > 0;
}

bool Achievements::supports(const Game& game) { return (game.emulator.empty() ? !game.core.empty() && runs_on(game.core_id) : runs_on(game.emulator_id)) && console_of(game); }

// The account

void Achievements::forget() {
    close();
    if (client_) rc_client_destroy(client_), client_ = nullptr;
    waiting_.clear(), net_.stop();
    name_.clear(), token_.clear(), points_ = 0, entering_ = false, trouble.clear();
    counts_.clear(), sets_.clear(), parts_.clear(), won_.clear(), events_.clear(), earned_.clear(), signing_ = sending_ = sent_ = false, again_at_ = 0, refresh();
    ++changes_;
}

void Achievements::load() {
    forget();
    of_ = profile_config_dir().string();
    const Json me = read_json(account_file());
    name_ = me["name"].str_or(""), token_ = me["token"].str_or(""), points_ = int(me["points"].as_int());
    if (!in()) return;
    load_waiting();
    const Json progress = read_json(progress_file());
    if (progress["games"].is_object())
        for (const auto& [id, one] : progress["games"].obj()) counts_[uint32_t(std::strtoul(id.c_str(), nullptr, 10))] = {int(one["won"].as_int()), int(one["of"].as_int())};
    if (progress["parts"].is_object())
        for (const auto& [id, all] : progress["parts"].obj())
            if (all.is_object())
                for (const auto& [what, one] : all.obj()) parts_[uint32_t(std::strtoul(id.c_str(), nullptr, 10))][uint32_t(std::strtoul(what.c_str(), nullptr, 10))] = {int(one["now"].as_int()), int(one["of"].as_int())};
    if (progress["won"].is_object())
        for (const auto& [id, all] : progress["won"].obj())
            if (all.is_object())
                for (const auto& [what, hard] : all.obj()) won_[uint32_t(std::strtoul(id.c_str(), nullptr, 10))][uint32_t(std::strtoul(what.c_str(), nullptr, 10))] = hard.as_bool();
    if (!files_.empty() || !consoles_.empty()) return;
    const Json known = read_json(folder() / "games.json");
    if (known["files"].is_object())
        for (const auto& [path, one] : known["files"].obj()) files_[path] = {one["size"].as_int(), one["time"].as_int(), unsigned(one["console"].as_int()), one["hash"].str_or("")};
    if (known["consoles"].is_object())
        for (const auto& [id, one] : known["consoles"].obj()) {
            Console& c = consoles_[unsigned(std::strtoul(id.c_str(), nullptr, 10))];
            c.asked = one["asked"].as_int();
            if (one["games"].is_object())
                for (const auto& [hash, game] : one["games"].obj()) c.games[hash] = uint32_t(game.as_int());
        }
}

// What was earned could be written by hand, so it's sealed with something only the server gave.
std::string Achievements::seal(const std::string& text) const { return hex(sha256("catui achievements " + token_ + text)); }

void Achievements::load_waiting() {
    finish_writes();
    const Json all = read_json(waiting_file());
    if (!all["earned"].is_array()) return;
    if (all["seal"].str_or("") != seal(all["earned"].dump())) return log("achievements: what was waiting to be sent was changed, and is ignored");
    for (const Json& one : all["earned"].arr())
        earned_.push_back({one["board"].as_bool(), one["hardcore"].as_bool(), uint32_t(one["id"].as_int()), int(one["score"].as_int()), one["hash"].str_or(""), one["when"].as_int()});
}

void Achievements::save_waiting() const {
    Json all = Json::array();
    for (const Waiting& w : earned_) {
        Json one = Json::object();
        one["board"] = w.board, one["hardcore"] = w.hardcore, one["id"] = w.id, one["score"] = w.score, one["hash"] = w.hash, one["when"] = w.when;
        all.push(std::move(one));
    }
    Json out = Json::object();
    out["seal"] = seal(all.dump()), out["earned"] = std::move(all);
    write_later(waiting_file(), out.dump());
}

// Writes down what is about to be sent, until the server answers.
Achievements::Done Achievements::keep_waiting(const std::string& post, Done done) {
    const std::string what = field(post, "r");
    if (what != "awardachievement" && what != "submitlbentry") return done;
    Waiting w{what == "submitlbentry", field(post, "h") == "1", uint32_t(std::strtoul(field(post, what == "submitlbentry" ? "i" : "a").c_str(), nullptr, 10)), std::atoi(field(post, "s").c_str()), field(post, "m"),
              int64_t(std::time(nullptr)) - std::atoi(field(post, "o").c_str()), true};
    w.hardcore |= w.board;  // There are only leaderboards in hardcore.
    auto same = [w](const Waiting& o) { return o.board == w.board && o.hardcore == w.hardcore && o.id == w.id && o.score == w.score; };
    if (const auto it = std::find_if(earned_.begin(), earned_.end(), same); it == earned_.end()) earned_.push_back(w), save_waiting();
    else it->ours = true;
    return [this, same, done = std::move(done)](int status, const std::string& body) {
        if (!try_again(status)) std::erase_if(earned_, same), save_waiting();
        done(status, body);
    };
}

// What was left from the last time.
void Achievements::send_waiting() {
    const auto it = std::find_if(earned_.begin(), earned_.end(), [](const Waiting& w) { return !w.ours; });
    if (it == earned_.end()) {
        if (std::exchange(sent_, false)) events_.push_back({Event::Online, {}, {}}), refresh();
        return;
    }
    if (sending_ || SDL_GetTicks() < again_at_) return;
    const Waiting w = *it;
    const uint32_t ago = uint32_t(std::max<int64_t>(0, std::time(nullptr) - w.when));
    rc_api_request_t request;
    const rc_api_award_achievement_request_t award{name_.c_str(), token_.c_str(), w.id, w.hardcore, w.hash.c_str(), ago};
    const rc_api_submit_lboard_entry_request_t entry{name_.c_str(), token_.c_str(), w.id, w.score, w.hash.c_str(), ago};
    if ((w.board ? rc_api_init_submit_lboard_entry_request(&request, &entry) : rc_api_init_award_achievement_request(&request, &award)) == RC_OK) {
        sending_ = true;
        Json j = Json::object();
        j["url"] = request.url, j["post"] = request.post_data;
        send(std::move(j), [this, w](int status, const std::string& body) {
            sending_ = false;
            if (try_again(status)) return void(again_at_ = SDL_GetTicks() + kAgain);
            if (status != kOk) log("achievements: %u was refused: %s", w.id, body.c_str());
            std::erase_if(earned_, [&](const Waiting& o) { return !o.ours && o.board == w.board && o.hardcore == w.hardcore && o.id == w.id && o.score == w.score; });
            sent_ |= status == kOk, save_waiting();
        });
    }
    rc_api_destroy_request(&request);
}

void Achievements::save_account() const {
    std::error_code ec;
    if (!in()) return void(fs::remove(account_file(), ec));
    Json me = Json::object();
    me["name"] = name_, me["token"] = token_, me["points"] = points_;
    const std::string text = me.dump(2);
    if (write_file(account_file(), text.data(), text.size(), true)) fs::permissions(account_file(), fs::perms::owner_read | fs::perms::owner_write, ec);
}

void Achievements::save_progress() const {
    Json all = Json::object();
    all["games"] = Json::object();
    for (const auto& [id, count] : counts_) {
        Json one = Json::object();
        one["won"] = count.won, one["of"] = count.of;
        all["games"][std::to_string(id)] = std::move(one);
    }
    all["parts"] = Json::object();
    for (const auto& [id, parts] : parts_)
        for (const auto& [what, part] : parts) {
            Json one = Json::object();
            one["now"] = part.first, one["of"] = part.second;
            all["parts"][std::to_string(id)][std::to_string(what)] = std::move(one);
        }
    all["won"] = Json::object();
    for (const auto& [id, won] : won_)
        for (const auto& [what, hard] : won) all["won"][std::to_string(id)][std::to_string(what)] = hard;
    write_later(progress_file(), all.dump());
}

void Achievements::put_kept(uint32_t game) {
    const auto& parts = parts_[game];
    const auto& won = won_[game];
    for (Achievement& a : sets_[game].all) {
        if (const auto it = won.find(a.id); it != won.end()) a.won = true, a.hardcore |= it->second;
        if (const auto it = parts.find(a.id); it != parts.end() && !a.won) a.now = it->second.first, a.of = it->second.second;
    }
}

void Achievements::save_known() const {
    Json all = Json::object();
    all["files"] = Json::object(), all["consoles"] = Json::object();
    for (const auto& [path, file] : files_) {
        Json one = Json::object();
        one["size"] = file.size, one["time"] = file.time, one["console"] = file.console, one["hash"] = file.hash;
        all["files"][path] = std::move(one);
    }
    for (const auto& [id, console] : consoles_) {
        Json one = Json::object();
        one["asked"] = console.asked, one["games"] = Json::object();
        for (const auto& [hash, game] : console.games) one["games"][hash] = game;
        all["consoles"][std::to_string(id)] = std::move(one);
    }
    write_later(folder() / "games.json", all.dump());
}

void Achievements::keep_user() {
    const rc_client_user_t* user = client_ ? rc_client_get_user_info(client_) : nullptr;
    if (!user || !user->token || !*user->token) return;
    const std::string name = user->display_name ? user->display_name : user->username;
    const int points = int(user->score + user->score_softcore);
    if (name == name_ && token_ == user->token && points == points_) return;
    name_ = name, token_ = user->token, points_ = points;
    save_account(), ++changes_;
}

void Achievements::start() {
    if (client_) return;
    client_ = rc_client_create(
        [](uint32_t address, uint8_t* to, uint32_t size, rc_client_t* client) -> uint32_t {
            auto& self = *static_cast<Achievements*>(rc_client_get_userdata(client));
            if (!self.session_) return 0;
            if (!self.mapped_) {
                const rc_client_game_t* game = rc_client_get_game_info(client);
                self.mapped_ = self.session_->share_memory(game && game->console_id ? game->console_id : self.console_);
                // Some cores only share their memory after the first frame. opened() tries again.
                if (!self.mapped_) return rc_client_is_game_loaded(client) ? 0 : (std::memset(to, 0, size), size);
            }
            if (!self.memory_) return self.session_->peek(address, to, size);
            if (address >= self.memory_->size()) return 0;
            const uint32_t most = std::min(size, uint32_t(self.memory_->size()) - address);
            return std::memcpy(to, self.memory_->data() + address, most), most;
        },
        [](const rc_api_request_t* request, rc_client_server_callback_t callback, void* data, rc_client_t* client) {
            auto& self = *static_cast<Achievements*>(rc_client_get_userdata(client));
            const Done done = [&self, callback, data](int status, const std::string& body) {
                const std::lock_guard hold(self.engine_);
                const rc_api_server_response_t response = response_of(status, body);
                callback(&response, data);
            };
            if (!t_apart) return self.send(*request, done);
            self.later([&self, done, url = std::string(request->url), post = std::string(request->post_data ? request->post_data : "")] {
                rc_api_request_t again{};
                again.url = url.c_str(), again.post_data = post.empty() ? nullptr : post.c_str();
                self.send(again, done);
            });
        });
    rc_client_set_userdata(client_, this);
    if (server()) rc_client_set_host(client_, server());
    rc_client_set_event_handler(client_, [](const rc_client_event_t* event, rc_client_t* client) {
        auto& self = *static_cast<Achievements*>(rc_client_get_userdata(client));
        const Told told = told_of(*event);
        if (t_apart) self.later([&self, told] { self.happened(told); });
        else self.happened(told);
    });
    rc_client_enable_logging(client_, RC_CLIENT_LOG_LEVEL_WARN, [](const char* message, const rc_client_t*) { log("achievements: %s", message); });
    rc_client_set_hardcore_enabled(client_, 0);
}

void Achievements::enter(const std::string& name, const std::string& password) {
    if (entering_) return;
    leave(), start();
    entering_ = true;
    rc_client_begin_login_with_password(
        client_, name.c_str(), password.c_str(),
        [](int result, const char* error, rc_client_t* client, void*) {
            auto& self = *static_cast<Achievements*>(rc_client_get_userdata(client));
            self.entering_ = false;
            if (result == RC_OK) return self.keep_user();
            log("achievements: could not sign in: %s", error ? error : "");
            self.trouble = result == RC_INVALID_CREDENTIALS ? tr("usuário ou senha errados", "wrong user or password") :
                           result == RC_NO_RESPONSE ? tr("sem conexão com o retroachievements", "no connection to retroachievements") :
                                                      tr("o retroachievements não deixou entrar", "retroachievements refused to sign in");
        },
        nullptr);
}

void Achievements::leave() {
    const bool was = in();
    forget();
    if (!was) return;
    save_account();
    share_achievements(*emulator("pcsx2_standalone"), "", "", false, false);
    finish_writes();
    std::error_code ec;
    fs::remove(progress_file(), ec), fs::remove(waiting_file(), ec);
}

// Requests

std::string Achievements::agent() const {
    static const std::string app = std::string("CATui/") + CATUI_VERSION + " (" + system_name() + ")";
    return core_.empty() ? app : app + " " + core_;
}

void Achievements::send(Json request, Done done) {
    if (!net_.runs() && !net_.start("achievements", "")) {
        // Not from inside of the call, the client isn't ready for it.
        return later([done] { done(RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR, ""); });
    }
    request["id"] = ++next_, request["agent"] = agent();
    waiting_[next_] = std::move(done), quiet_ = 0;
    net_.write(request.dump());
}

void Achievements::send(const rc_api_request_t& request, Done done) {
    Json j = Json::object();
    j["url"] = request.url;
    if (request.post_data) j["post"] = request.post_data;
    send(std::move(j), request.post_data ? keep_waiting(request.post_data, std::move(done)) : std::move(done));
}

void Achievements::hear() {
    if (!net_.runs()) return;
    std::vector<std::string> lines;
    const bool goes_on = net_.read(lines);
    for (const std::string& line : lines) {
        char* rest = nullptr;
        const int id = int(std::strtol(line.c_str(), &rest, 10)), status = int(std::strtol(rest, &rest, 10));
        const auto it = waiting_.find(id);
        if (it == waiting_.end()) continue;
        const Done done = std::move(it->second);
        waiting_.erase(it);
        done(status, *rest ? rest + 1 : "");
    }
    if (goes_on) return;
    net_.stop();
    for (auto& [_, done] : std::exchange(waiting_, {})) done(RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR, "");
}

void Achievements::work(std::function<std::function<void()>()> job) {
    worker_.add([this, job = std::move(job)] {
        later(job());
    });
}

void Achievements::later(std::function<void()> job) {
    const std::lock_guard hold(lock_);
    done_.push_back(std::move(job));
}

void Achievements::catch_up() {
    std::vector<std::function<void()>> done;
    {
        const std::lock_guard hold(lock_);
        done.swap(done_);
    }
    for (const auto& one : done) one();
}

// The games of the library

void Achievements::identify(const std::string& path, unsigned console, std::function<void()> then) {
    const auto it = files_.find(path);
    work([this, path, console, then = std::move(then), was = it == files_.end() ? File{} : it->second]() -> std::function<void()> {
        std::error_code ec;
        File now{int64_t(fs::file_size(path, ec)), 0, console, ""};
        now.time = std::chrono::duration_cast<std::chrono::seconds>(fs::last_write_time(path, ec).time_since_epoch()).count();
        const bool same = was.size == now.size && was.time == now.time && was.time;
        now.hash = same ? was.hash : ec ? "" : hash_of(path, console);
        return [this, path, then, now, same] {
            settled_ = false;
            if (!same) files_[path] = now, ++changes_;
            if (unseen_.empty()) save_known();
            if (then) then();
        };
    });
}

uint32_t Achievements::id_of(const Game& game) const {
    const auto file = files_.find(game.path.string());
    if (file == files_.end() || file->second.hash.empty()) return 0;
    const auto console = consoles_.find(console_of(game));
    if (console == consoles_.end()) return 0;
    const auto it = console->second.games.find(file->second.hash);
    return it == console->second.games.end() ? 0 : it->second;
}

void Achievements::look(const std::vector<Game>& games) {
    if (working_ || settled_) return;
    if (!unseen_.empty()) {
        const auto [path, console] = unseen_.back();
        unseen_.pop_back(), working_ = true;
        return identify(path, console, [this] { working_ = false; });
    }
    if (busy()) return;
    std::set<unsigned> known;
    for (const Game& g : games) {
        if (!supports(g)) continue;
        const auto file = files_.find(g.path.string());
        if (file == files_.end() || file->second.hash.empty()) continue;
        const unsigned console = console_of(g);
        const Console& c = consoles_[console];
        const auto it = c.games.find(file->second.hash);
        if ((it == c.games.end() || std::time(nullptr) - c.asked > kWeek) && asked_library_.insert(console).second) return ask_library(console);
        if (it != c.games.end() && it->second) known.insert(console);
    }
    for (const unsigned console : known)
        if (asked_progress_.insert(console).second) return ask_progress(console);
    settled_ = true;
}

void Achievements::ask_library(unsigned console) {
    rc_api_request_t request;
    const rc_api_fetch_hash_library_request_t of{console};
    if (rc_api_init_fetch_hash_library_request(&request, &of) == RC_OK)
        send(request, [this, console](int status, const std::string& body) {
            if (status != kOk) return;
            std::set<std::string> ours;
            for (const auto& [_, file] : files_)
                if (file.console == console && !file.hash.empty()) ours.insert(file.hash);
            work([this, console, body, ours]() -> std::function<void()> {
                std::map<std::string, uint32_t> found;
                rc_api_fetch_hash_library_response_t all;
                const rc_api_server_response_t response = response_of(kOk, body);
                const bool good = rc_api_process_fetch_hash_library_server_response(&all, &response) == RC_OK && all.response.succeeded;
                for (uint32_t i = 0; good && i < all.num_entries; ++i)
                    if (ours.count(all.entries[i].hash)) found[all.entries[i].hash] = all.entries[i].game_id;
                rc_api_destroy_fetch_hash_library_response(&all);
                return [this, console, good, ours, found] {
                    settled_ = false;
                    if (!good) return;
                    consoles_[console].asked = std::time(nullptr);
                    for (const std::string& hash : ours) consoles_[console].games[hash] = 0;
                    for (const auto& [hash, game] : found) consoles_[console].games[hash] = game;
                    save_known(), ++changes_;
                };
            });
        });
    rc_api_destroy_request(&request);
}

void Achievements::ask_progress(unsigned console) {
    rc_api_request_t request;
    const rc_api_fetch_all_user_progress_request_t of{name_.c_str(), token_.c_str(), console};
    if (rc_api_init_fetch_all_user_progress_request(&request, &of) == RC_OK)
        send(request, [this](int status, const std::string& body) {
            rc_api_fetch_all_user_progress_response_t all;
            const rc_api_server_response_t response = response_of(status, body);
            if (rc_api_process_fetch_all_user_progress_server_response(&all, &response) == RC_OK && all.response.succeeded) {
                std::set<uint32_t> ours;
                for (const auto& [_, c] : consoles_)
                    for (const auto& [_, game] : c.games) ours.insert(game);
                for (uint32_t i = 0; i < all.num_entries; ++i)
                    if (const auto& e = all.entries[i]; ours.count(e.game_id) && e.num_achievements)
                        counts_[e.game_id] = {int(std::max(e.num_unlocked_achievements, e.num_unlocked_achievements_hardcore)), int(e.num_achievements)};
                save_progress(), ++changes_;
            }
            rc_api_destroy_fetch_all_user_progress_response(&all);
        });
    rc_api_destroy_request(&request);
}

std::optional<AchievementCount> Achievements::count(const Game& game) const {
    if (!in() || !supports(game)) return {};
    const auto it = counts_.find(id_of(game));
    return it == counts_.end() || !it->second.of ? std::nullopt : std::optional(it->second);
}

const AchievementSet* Achievements::set(const Game& game) const {
    const auto it = in() && supports(game) ? sets_.find(id_of(game)) : sets_.end();
    return it == sets_.end() ? nullptr : &it->second;
}

std::string Achievements::page(const Game& game) const {
    const uint32_t id = supports(game) ? id_of(game) : 0;
    return id ? "https://retroachievements.org/game/" + std::to_string(id) : "";
}

void Achievements::want(const Game& game, bool again) {
    const uint32_t id = in() && supports(game) ? id_of(game) : 0;
    if (!id || (!asked_sets_.insert(id).second && !again)) return;
    work([this, id, hash = files_[game.path.string()].hash, file = folder() / "sets" / (std::to_string(id) + ".json"), of = of_]() -> std::function<void()> {
        AchievementSet kept = set_from(read_json(file));
        return [this, id, hash, of, kept = std::move(kept)]() mutable {
            if (of != of_ || !in()) return;
            if (!kept.all.empty() && !sets_.count(id)) sets_[id] = std::move(kept), put_kept(id), ++changes_;
            ask_set(id, hash);
        };
    });
}

// By the hash, because some subsets only go with some files. By the id if the site doesn't know it.
void Achievements::ask_set(uint32_t id, const std::string& hash) {
    rc_api_request_t request;
    const rc_api_fetch_game_sets_request_t of{name_.c_str(), token_.c_str(), hash.empty() ? id : 0, hash.empty() ? nullptr : hash.c_str()};
    if (rc_api_init_fetch_game_sets_request(&request, &of) == RC_OK)
        send(request, [this, id, by_hash = !hash.empty()](int status, const std::string& body) {
            rc_api_fetch_game_sets_response_t all;
            const rc_api_server_response_t response = response_of(status, body);
            if (rc_api_process_fetch_game_sets_server_response(&all, &response) == RC_OK && all.response.succeeded) {
                AchievementSet set;
                std::vector<const rc_api_achievement_set_definition_t*> sets;
                for (uint32_t s = 0; s < all.num_sets; ++s) sets.push_back(&all.sets[s]);
                std::stable_partition(sets.begin(), sets.end(), [](const auto* one) { return one->type == RC_ACHIEVEMENT_SET_TYPE_CORE; });
                for (const auto* one : sets) {
                    const int part = int(set.parts.size());
                    const size_t had = set.all.size() + set.boards.size();
                    for (uint32_t i = 0; i < one->num_achievements; ++i)
                        if (const auto& a = one->achievements[i]; a.category == RC_ACHIEVEMENT_CATEGORY_CORE && a.id < kNotes)
                            set.all.push_back({a.id, a.title, a.description, a.badge_name, int(a.points), a.rarity}), set.all.back().part = part;
                    for (uint32_t i = 0; i < one->num_leaderboards; ++i)
                        if (const auto& b = one->leaderboards[i]; !b.hidden) set.boards.push_back({b.id, b.title, b.description, part});
                    if (set.all.size() + set.boards.size() > had) set.parts.push_back({one->id, one->game_id ? one->game_id : id, one->type == RC_ACHIEVEMENT_SET_TYPE_CORE || !one->title ? "" : one->title});
                }
                if (by_hash && set.parts.empty()) return rc_api_destroy_fetch_game_sets_response(&all), ask_set(id, "");
                const std::string text = to_json(set).dump();
                write_later(folder() / "sets" / (std::to_string(id) + ".json"), text);
                keep_won(sets_[id], set);
                sets_[id] = std::move(set), put_kept(id), ++changes_;
                std::set<uint32_t> games{id};  // The subsets have a game of their own on the site.
                for (const AchievementSet::Part& p : sets_[id].parts) games.insert(p.game);
                for (const uint32_t game : games) ask_won(id, game, false), ask_won(id, game, true);
            }
            rc_api_destroy_fetch_game_sets_response(&all);
        });
    rc_api_destroy_request(&request);
}

void Achievements::ask_won(uint32_t id, uint32_t part, bool hardcore) {
    rc_api_request_t request;
    const rc_api_fetch_user_unlocks_request_t of{name_.c_str(), token_.c_str(), part, hardcore};
    if (rc_api_init_fetch_user_unlocks_request(&request, &of) == RC_OK)
        send(request, [this, id, hardcore](int status, const std::string& body) {
            rc_api_fetch_user_unlocks_response_t all;
            const rc_api_server_response_t response = response_of(status, body);
            if (rc_api_process_fetch_user_unlocks_server_response(&all, &response) == RC_OK && all.response.succeeded && game_ != id) {
                const std::set<uint32_t> won(all.achievement_ids, all.achievement_ids + all.num_achievement_ids);
                for (Achievement& a : sets_[id].all)
                    if (won.count(a.id)) a.won = true, won_[id][a.id] = a.hardcore |= hardcore;
                save_progress(), ++changes_;
            }
            rc_api_destroy_fetch_user_unlocks_response(&all);
        });
    rc_api_destroy_request(&request);
}

const BoardTop* Achievements::board(uint32_t id) const {
    const auto it = boards_.find(id);
    return it == boards_.end() || !it->second ? nullptr : &*it->second;
}

void Achievements::want_board(uint32_t id) {
    if (!boards_.try_emplace(id).second) return;
    // The first one, and then the player.
    for (const bool mine : {false, true}) {
        rc_api_request_t request;
        const rc_api_fetch_leaderboard_info_request_t of{id, 1, mine ? 0u : 1u, mine ? name_.c_str() : nullptr};
        if (rc_api_init_fetch_leaderboard_info_request(&request, &of) == RC_OK)
            send(request, [this, id, mine](int status, const std::string& body) {
                rc_api_fetch_leaderboard_info_response_t all;
                const rc_api_server_response_t response = response_of(status, body);
                if (rc_api_process_fetch_leaderboard_info_server_response(&all, &response) == RC_OK && all.response.succeeded) {
                    auto& top = boards_[id];
                    if (!top) top.emplace();
                    top->of = int(all.total_entries);
                    for (uint32_t i = 0; i < all.num_entries; ++i) {
                        char score[32];
                        rc_format_value(score, sizeof score, all.entries[i].score, all.format);
                        const BoardTop::Entry entry{all.entries[i].username, score, int(all.entries[i].rank)};
                        if (!mine) top->best = entry;
                        else if (lower(entry.name) == lower(name_)) top->mine = entry;
                    }
                    ++changes_;
                } else log("achievements: leaderboard %u: %s", id, all.response.error_message ? all.response.error_message : "no answer");
                rc_api_destroy_fetch_leaderboard_info_response(&all);
            });
        rc_api_destroy_request(&request);
    }
}

fs::path Achievements::badge(const std::string& name) {
    if (name.empty() || name.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-") != std::string::npos) return {};
    const fs::path file = folder() / "badges" / (name + ".png");
    const auto [it, fresh] = pictures_.try_emplace(name, false);
    if (!fresh) return it->second ? file : fs::path();
    std::error_code ec;
    if (fs::exists(file, ec)) return it->second = true, file;
    rc_api_request_t request;
    const rc_api_fetch_image_request_t of{name.c_str(), RC_IMAGE_TYPE_ACHIEVEMENT};
    if (rc_api_init_fetch_image_request(&request, &of) == RC_OK) {
        Json j = Json::object();
        j["url"] = request.url, j["file"] = file.string();
        send(std::move(j), [this, name](int status, const std::string&) {
            if (status == kOk) pictures_[name] = true, ++badges_;
        });
    }
    rc_api_destroy_request(&request);
    return {};
}

// The open game

void Achievements::open(const Game& game, Session& session, const AchievementRules& rules) {
    close();
    if (!rules.on || !in() || !supports(game) || !game.emulator.empty()) return;
    start();
    session_ = &session, playing_ = game.path.string(), console_ = console_of(game);
    std::string kind = session.kind();
    std::replace(kind.begin(), kind.end(), ' ', '_');
    const size_t slash = kind.find('/');
    core_ = game.core_id + "_libretro" + (slash == std::string::npos ? "" : kind.substr(slash));
    hardcore_ = wanted_ = rules.hardcore;
    if (const std::string why = hardcore_ ? session.refuses_hardcore(console_) : ""; !why.empty()) hardcore_ = false, events_.push_back({Event::Refused, {}, {}, why});
    rc_client_set_hardcore_enabled(client_, hardcore_);
    rc_client_set_encore_mode_enabled(client_, rules.encore);
    rc_client_set_unofficial_enabled(client_, rules.unofficial);
    if (!rc_client_get_user_info(client_) && !std::exchange(signing_, true))
        rc_client_begin_login_with_token(
            client_, name_.c_str(), token_.c_str(),
            [](int result, const char* error, rc_client_t* client, void*) {
                auto& self = *static_cast<Achievements*>(rc_client_get_userdata(client));
                self.signing_ = false;
                if (result == RC_OK) return self.keep_user();
                log("achievements: could not sign in: %s", error ? error : "");
                const bool over = result == RC_EXPIRED_TOKEN || result == RC_INVALID_CREDENTIALS || result == RC_ACCESS_DENIED;
                self.events_.push_back({over ? Event::SignedOut : Event::Offline, {}, {}});
            },
            nullptr);
    identify(playing_, console_, [this, path = playing_] {
        if (playing_ == path && session_) begin(files_[path].hash);
    });
    apart_ = session.on_frame([this] { frame_apart(); });
}

void Achievements::lend(const Game& game, const AchievementRules& rules) {
    const Emulator* e = game.emulator.empty() || !runs_on(game.emulator_id) ? nullptr : emulator(game.emulator_id);
    if (!e) return;
    share_achievements(*e, rules.on ? name_ : "", rules.on ? token_ : "", rules.encore, rules.unofficial);
    refresh();  // What it earns is asked for when the game closes.
}

void Achievements::begin(const std::string& hash) {
    if (hash.empty()) return hardcore_ = false, log("achievements: this file could not be identified");
    rc_client_begin_load_game(
        client_, hash.c_str(), [](int result, const char* error, rc_client_t* client, void*) { static_cast<Achievements*>(rc_client_get_userdata(client))->opened(result, error); }, nullptr);
}

void Achievements::opened(int result, const char* error) {
    if (!session_) return;
    const std::lock_guard hold(engine_);
    const rc_client_game_t* game = rc_client_get_game_info(client_);
    if (result != RC_OK || !game) return hardcore_ = false, log("achievements: %s", error ? error : "no game");
    if (!mapped_ && !(mapped_ = session_->share_memory(game->console_id))) return hardcore_ = false, log("achievements: the core does not share its memory"), rc_client_unload_game(client_);
    game_ = game->id;
    consoles_[console_].games[files_[playing_].hash] = game_, save_known();
    sync();
    if (const auto it = counts_.find(game_); it != counts_.end() && it->second.of) {
        AchievementCount count = it->second;
        if (hardcore_) count.won = int(std::count_if(sets_[game_].all.begin(), sets_[game_].all.end(), [](const Achievement& a) { return !a.part && a.hardcore; }));
        events_.push_back({Event::Started, {}, count});
    }
}

// Takes what the client knows of the open game.
void Achievements::sync() {
    const std::lock_guard hold(engine_);
    if (!game_ || !client_) return;
    rc_client_achievement_list_t* list = rc_client_create_achievement_list(client_, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    AchievementSet& set = sets_[game_];
    rc_client_subset_list_t* subsets = rc_client_create_subset_list(client_);
    const auto part_of = [&](uint32_t id) { return int(std::find_if(set.parts.begin(), set.parts.end(), [&](const AchievementSet::Part& p) { return p.id == id; }) - set.parts.begin()); };
    for (uint32_t i = 0; i < subsets->num_subsets; ++i)
        if (const rc_client_subset_t& one = *subsets->subsets[i]; part_of(one.id) == int(set.parts.size())) set.parts.push_back({one.id, game_, set.parts.empty() || !one.title ? "" : one.title});
    rc_client_destroy_subset_list(subsets);
    std::map<uint32_t, int> parts_of;
    for (const Achievement& a : set.all) parts_of[a.id] = a.part;
    std::map<uint32_t, Achievement> now;
    for (uint32_t b = 0; b < list->num_buckets; ++b)
        for (uint32_t i = 0; i < list->buckets[b].num_achievements; ++i)
            if (const rc_client_achievement_t& one = *list->buckets[b].achievements[i]; one.id < kNotes) {
                // The groups all sets share, like the ones just earned, don't say which it is.
                const uint32_t subset = list->buckets[b].subset_id;
                now[one.id] = from_client(one), now[one.id].part = subset ? part_of(subset) : parts_of[one.id];
            }
    rc_client_destroy_achievement_list(list);
    std::vector<Achievement> all;
    for (const Achievement& a : set.all)  // in the order of the site, if it's known
        if (const auto it = now.find(a.id); it != now.end()) all.push_back(std::move(it->second)), now.erase(it);
    for (auto& [_, a] : now) all.push_back(std::move(a));
    set.all = std::move(all);
    const AchievementCount count = set.count(0);
    auto& parts = parts_[game_];
    auto& won = won_[game_];
    parts.clear(), won.clear();
    for (const Achievement& a : set.all) {
        if (a.won) won[a.id] = a.hardcore;
        if (!a.won && a.of && a.now) parts[a.id] = {a.now, a.of};
    }
    if (count.of) counts_[game_] = count, save_progress();
    ++changes_;
}

Achievements::Told Achievements::told_of(const rc_client_event_t& event) {
    Told told{event.type};
    if (event.achievement) told.what = from_client(*event.achievement);
    if (const rc_client_leaderboard_t* b = event.leaderboard) {
        told.what = {b->id, b->title ? b->title : "", b->description ? b->description : ""};
        if (event.type == RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED) told.text = b->tracker_value ? b->tracker_value : "0";
    }
    if (const auto* s = event.leaderboard_scoreboard) told.place = {int(s->new_rank), int(s->num_entries)}, told.text = s->submitted_score;
    if (const auto* e = event.server_error) told.text = std::string(e->api) + ": " + e->error_message;
    if (const auto* s = event.subset) told.subset = s->id, told.text = s->title ? s->title : "";
    return told;
}

void Achievements::happened(const Told& event) {
    const Achievement& what = event.what;
    if (what.id >= kNotes) return;
    const auto count = [this](uint32_t id) {
        const AchievementSet& set = sets_[game_];
        const auto it = std::find_if(set.all.begin(), set.all.end(), [&](const Achievement& a) { return a.id == id; });
        return it == set.all.end() ? counts_[game_] : set.count(it->part);
    };
    switch (event.type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: sync(), events_.push_back({Event::Won, what, count(what.id)}); break;
        case RC_CLIENT_EVENT_GAME_COMPLETED: events_.push_back({Event::Complete, {}, counts_[game_]}); break;
        case RC_CLIENT_EVENT_SUBSET_COMPLETED: {
            const AchievementSet& set = sets_[game_];
            const auto it = std::find_if(set.parts.begin(), set.parts.end(), [&](const AchievementSet::Part& p) { return p.id == event.subset; });
            events_.push_back({Event::Complete, {}, set.count(int(it - set.parts.begin())), event.text});
            break;
        }
        case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW: events_.push_back({Event::Challenge, what, {}}); break;
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
        case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
            if (what.of) events_.push_back({Event::Progress, what, {}});
            break;
        case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
        case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED: events_.push_back({Event::Board, what, {}, event.text}); break;
        case RC_CLIENT_EVENT_LEADERBOARD_SCOREBOARD:
            boards_.erase(what.id);
            events_.push_back({Event::Board, what, event.place, event.text});
            break;
        case RC_CLIENT_EVENT_RESET: events_.push_back({Event::Restart, {}, {}}); break;
        case RC_CLIENT_EVENT_DISCONNECTED: events_.push_back({Event::Offline, {}, {}}); break;
        case RC_CLIENT_EVENT_RECONNECTED: events_.push_back({Event::Online, {}, {}}); break;
        case RC_CLIENT_EVENT_SERVER_ERROR: log("achievements: %s", event.text.c_str()); break;
        default: break;
    }
}

void Achievements::close(const Session* of) {
    if (!session_ || (of && of != session_)) return;
    // Without engine_, a frame that is running may be waiting for it.
    if (std::exchange(apart_, false)) session_->on_frame({}), catch_up();
    if (!session_) return;
    const std::lock_guard hold(engine_);
    sync();
    rc_client_unload_game(client_);
    session_ = nullptr, mapped_ = false, game_ = 0, playing_.clear(), core_.clear(), console_ = 0, hardcore_ = wanted_ = false;
}

void Achievements::frame(const std::vector<uint8_t>* memory) {
    if (!game_ || apart_) return;
    ran_ = true, memory_ = memory;
    rc_client_do_frame(client_);
    memory_ = nullptr;
}

void Achievements::frame_apart() {
    const std::lock_guard hold(engine_);
    if (!game_) return;
    ran_ = t_apart = true;
    rc_client_do_frame(client_);
    t_apart = false;
}

void Achievements::reset() {
    const std::lock_guard hold(engine_);
    if (game_) rc_client_reset(client_);
}

void Achievements::follow(const AchievementRules& rules) {
    const std::lock_guard hold(engine_);
    if (!session_ || rules.hardcore == std::exchange(wanted_, rules.hardcore) || rules.hardcore == hardcore_) return;
    if (const std::string why = rules.hardcore ? session_->refuses_hardcore(console_) : ""; !why.empty()) return events_.push_back({Event::Refused, {}, {}, why});
    hardcore_ = rules.hardcore;
    rc_client_set_hardcore_enabled(client_, hardcore_);  // Sends a reset, if the game is already loaded.
    if (hardcore_ && !game_) events_.push_back({Event::Restart, {}, {}});
}

bool Achievements::can_pause() {
    const std::lock_guard hold(engine_);
    return !hardcore() || !game_ || rc_client_can_pause(client_, nullptr);
}

std::string Achievements::refuses(const std::string& key, const std::string& value) const { return hardcore() ? session_->refuses_hardcore(console_, key, value) : ""; }

std::vector<uint8_t> Achievements::state() const {
    const std::lock_guard hold(engine_);
    std::vector<uint8_t> out(game_ ? rc_client_progress_size(client_) : 0);
    if (!out.empty() && rc_client_serialize_progress_sized(client_, out.data(), out.size()) != RC_OK) out.clear();
    return out;
}

void Achievements::restore(const std::vector<uint8_t>& state) {
    const std::lock_guard hold(engine_);
    if (game_) rc_client_deserialize_progress_sized(client_, state.empty() ? nullptr : state.data(), state.size());
}

void Achievements::update(const std::vector<Game>& games, unsigned library_changes, bool idle) {
    if (of_ != profile_config_dir().string()) load();
    hear(), catch_up();
    if (client_) {
        const std::lock_guard hold(engine_);
        // Sends the pings and what is pending while no frames run.
        if (!ran_.exchange(false)) rc_client_idle(client_);
        if (in()) keep_user();
    }
    if (busy()) quiet_ = 0;
    else if (net_.runs() && !session_) {
        if (!quiet_) quiet_ = double(SDL_GetTicks());
        else if (double(SDL_GetTicks()) - quiet_ > kQuiet * 1000) net_.stop();
    }
    if (in()) send_waiting();
    if (!in() || !idle || sending_) return;
    if (library_ != library_changes) {
        library_ = library_changes, settled_ = false;
        for (const Game& g : games)
            if (supports(g) && seen_.insert(g.path.string()).second) unseen_.push_back({g.path.string(), console_of(g)});
    }
    look(games);
}

}  // namespace catui
