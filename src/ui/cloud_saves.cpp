#include "ui/cloud_saves.hpp"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>

#include "core/kept.hpp"
#include "core/profiles.hpp"
#include "library/saves.hpp"
#include "ui/app.hpp"

namespace catui {
namespace {

constexpr uint64_t kAfterStart = 4000, kAfterGame = 300, kRetry = 60'000, kLater = 3600'000;  // ms
constexpr uint64_t kPatience = 4000;  // A game waits this long for the server.
constexpr uint64_t kLargest = 32 << 20;  // Accepted by the server, see its src/saves.js.
#if defined(__ANDROID__)
constexpr const char* kDevice = "android";
#elif defined(_WIN32)
constexpr const char* kDevice = "windows";
#else
constexpr const char* kDevice = "linux";
#endif

fs::path state_file() { return profile_config_dir() / "cloud_saves.json"; }
fs::path zip_file() { return profile_data_dir() / "cloud_save.zip"; }
std::string text_of(const fs::path& p) {
    const std::u8string text = p.u8string();
    return {text.begin(), text.end()};
}
// Eden and its forks run the games of both.
bool same_console(const std::string& a, const std::string& b) { return a.substr(0, 6) == b.substr(0, 6); }

}  // namespace

bool CloudSaves::on(const App& app) {
    // Tests and screenshots only connect to a server set explicitly.
    static const char* const other = std::getenv(kPartyServerVariable);
    return app.account.in() && app.settings.inside && app.settings.cloud_saves && (other ? *other != 0 : app.visible);
}

void CloudSaves::save_state() const { write_kept(state_file(), state_); }

void CloudSaves::open(App& app) {
    close();
    of_ = app.account.token.substr(0, 20) + "|" + profile_data_dir().string();
    state_ = read_kept(state_file());
    // Of another account, so nothing here is known to be in this one.
    if (const std::string account = app.account.token.substr(0, 20); state_["account"].str_or("") != account) {
        const Json games = state_["games"];
        state_ = Json::object(), state_["account"] = account;
        if (games.is_object()) state_["games"] = games;
    }
    for (const char* key : {"sets", "games"})
        if (!state_[key].is_object()) state_[key] = Json::object();
    for (const auto& [name, one] : state_["sets"].obj())
        if (one["version"].as_int() > 0) states_[name] = CloudSave::Saved, times_[name] = one["time"].as_int();
    for (const auto& [game, names] : std::as_const(state_)["owners"].obj())
        for (const Json& name : names.arr()) by_game_[game].push_back(name.str_or(""));
    // As it was last time, until the server answers.
    const Json& room = std::as_const(state_)["room"];
    used_ = uint64_t(room["used"].as_int()), most_ = uint64_t(room["most"].as_int());
    if (room["consoles"].is_object())
        for (const auto& [console, bytes] : room["consoles"].obj()) by_console_[console] = uint64_t(bytes.as_int());
    due_ = true, at_ = SDL_GetTicks() + (app.visible ? kAfterStart : 0), ++changes_;
}

void CloudSaves::close() {
    worker_.wait(), link_.stop(), reply_.reset(), work_.reset(), tasks_.clear();
    step_ = Step::Idle, due_ = fresh_ = connected_ = full_ = false, of_.clear(), state_ = {};
    local_.clear(), marks_.clear(), theirs_.clear(), states_.clear(), times_.clear(), by_game_.clear(), two_.clear(), told_.clear(), waits_.clear();
    gate_.clear(), gate_done_ = false, playing_.reset(), played_.reset(), used_ = most_ = 0, by_console_.clear(), ++changes_;
    asked_.clear(), asking_ = synced_ = false;
}

bool CloudSaves::is_free(App& app) const { return !app.open_game() && *app.closings.left() == 0 && (!app.on("loading") || (!gate_.empty() && !gate_done_)); }

bool CloudSaves::sync(App& app, const Game& game) {
    if (!on(app) || !is_free(app)) return false;
    asked_ = game.path.string(), asking_ = false, due_ = true, at_ = 0, ++changes_;
    return true;
}

void CloudSaves::watch(App& app) {
    for (const auto& [name, version] : app.friends.take_new_saves())
        if (version > std::as_const(state_)["sets"][name]["version"].as_int() && !(step_ == Step::Send && task_.name == name)) due_ = true, fresh_ = false, at_ = 0;
    // What was sent while it was not connected is not told.
    if (const bool known = app.friends.known(); known != connected_)
        if (fresh_ = false; (connected_ = known)) due_ = true, at_ = std::min(at_, SDL_GetTicks() + 500);

    Screen* open = app.open_game();
    if (const Game* g = open ? open->open_game() : nullptr; g && g->system) {
        if (!playing_ || playing_->game != g->path.string()) playing_ = {g->path.string(), g->system->id, int64_t(std::time(nullptr))};
    } else if (!open && playing_ && *app.closings.left() == 0) {
        played_ = std::exchange(playing_, {}), due_ = true, at_ = SDL_GetTicks() + kAfterGame;
    }
    if (!gate_.empty() && !app.on("loading")) gate_.clear(), gate_done_ = false;
}

void CloudSaves::update(App& app) {
    if (!on(app)) return of_.empty() ? void() : close();
    if (of_ != app.account.token.substr(0, 20) + "|" + profile_data_dir().string()) open(app);
    watch(app), hear();
    switch (step_) {
        case Step::Idle:
            if (!is_free(app) || app.library.scanning()) return;
            if (!gate_.empty() || (due_ && SDL_GetTicks() >= at_)) begin(app);
            return;
        case Step::Look:
            if (work_->done && reply_) plan(app);
            return;
        case Step::Pack: {
            if (!work_->done) return;
            const Work& done = *work_;
            const SaveSet& set = local_[task_.name];
            if (!done.good) return states_[task_.name] = CloudSave::Off, next(app);
            if (task_.kind == Task::Same) {
                const Theirs& there = theirs_[task_.name];
                if (done.hash == there.hash) return kept(task_.name, there.version, set, marks_[task_.name]), next(app);
                two_[task_.name] = {task_.name, set.time, there.time, there.device, there.version, there.hash};
                // Asked when one of its games opens.
                if (gate_.empty() && told_.insert(task_.name).second) {
                    const std::vector<std::string> games = owners(task_.name);
                    std::string title = tr("saves na nuvem", "cloud saves");
                    for (const Game& g : app.library.games())
                        if (games.size() == 1 && g.path.string() == games.front()) title = g.name;
                    app.notices.push(app, NoticeKind::Cloud, title, tr("abra e escolha um dos saves", "open it and choose a save"));
                }
                return next(app);
            }
            if (done.size > kLargest) {
                state_["sets"][task_.name]["refused"] = marks_[task_.name], set_state(task_.name, CloudSave::Off), save_state();
                return next(app);
            }
            Json put = Json::object();
            put["do"] = "put", put["name"] = task_.name, put["file"] = text_of(zip_file()), put["hash"] = done.hash, put["base"] = task_.base, put["time"] = set.time, put["device"] = kDevice;
            reply_.reset(), link_.write(put.dump()), step_ = Step::Send;
            return;
        }
        case Step::Send:
            if (!reply_) return;
            if (const std::string error = (*reply_)["error"].str_or(""); !error.empty()) return fail(app, error);
            if (const Json& save = (*reply_)["save"]; save.is_object()) {
                Theirs& there = theirs_[task_.name];
                const uint64_t size = uint64_t(save["size"].as_int() + save["past"]["size"].as_int());
                used_ = used_ + size - std::min(used_ + size, there.size), there.size = size, count_room();
            }
            kept(task_.name, int((*reply_)["save"]["version"].as_int()), local_[task_.name], marks_[task_.name]);
            if (!state_["told"].as_bool(false)) {
                state_["told"] = true, save_state();
                app.notices.push(app, NoticeKind::Cloud, tr("seus saves estão na nuvem", "your saves are in the cloud"), tr("desligue em ajustes > saves", "turn it off in settings > saves"));
            }
            return next(app);
        case Step::Take: {
            if (!reply_) return;
            if (const std::string error = (*reply_)["error"].str_or(""); !error.empty()) return fail(app, error);
            work_ = std::make_shared<Work>(), step_ = Step::Put;
            worker_.add([work = work_, name = task_.name, only = task_.only_copy, time = theirs_[task_.name].time] {
                work->unpacked = unpack_save(name, zip_file(), only, time);
                if (work->unpacked == Unpacked::Done)
                    for (SaveSet& set : save_sets())
                        if (set.name == name) work->marks[name] = save_mark(set), work->sets.push_back(std::move(set));
                work->done = true;
            });
            return;
        }
        case Step::Put:
            if (!work_->done) return;
            if (work_->unpacked == Unpacked::Done && !work_->sets.empty()) {
                two_.erase(task_.name), local_[task_.name] = work_->sets.front(), marks_[task_.name] = work_->marks[task_.name];
                kept(task_.name, theirs_[task_.name].version, local_[task_.name], marks_[task_.name]);
            } else {
                log("save %s: could not be put back (%d)", task_.name.c_str(), int(work_->unpacked));
                waits_.insert(task_.name), set_state(task_.name, CloudSave::Sending);
            }
            return next(app);
    }
}

void CloudSaves::hear() {
    if (!link_.runs() || reply_) return;
    std::vector<std::string> lines;
    const bool goes_on = link_.read(lines);
    for (const std::string& line : lines) try {
            reply_ = Json::parse(line);
        } catch (const std::exception&) {}
    if (goes_on || reply_) return;
    link_.stop(), reply_ = Json::object(), (*reply_)["error"] = "offline";
}

void CloudSaves::begin(App& app) {
    asking_ = !asked_.empty();
    due_ = full_ = false, step_ = Step::Look, since_ = SDL_GetTicks(), reply_.reset(), tasks_.clear();
    Json list = Json::object();
    list["do"] = "list";
    if (!link_.start("saves", app.my_key()) || !link_.write(list.dump())) link_.stop(), reply_ = Json::object(), (*reply_)["error"] = "offline";

    std::vector<Game> games = ready_saves(app.library);
    stems_.clear(), consoles_.clear();
    for (const Game& g : games)
        if (g.system) stems_.try_emplace(std::string(g.system->id) + "/" + g.stem(), g.path.string()), consoles_.insert(g.system->id);
    std::map<std::string, std::pair<std::string, std::string>> known;
    for (const auto& [name, one] : state_["sets"].obj()) known[name] = {one["stamp"].str_or(""), one["mark"].str_or("")};
    for (const auto& [name, set] : local_) known[name] = {set.stamp, marks_[name]};
    work_ = std::make_shared<Work>();
    worker_.add([this, work = work_, games = std::move(games), known = std::move(known)] {
        work->sets = save_sets();
        for (const SaveSet& set : work->sets) {
            const auto it = known.find(set.name);
            work->marks[set.name] = it != known.end() && it->second.first == set.stamp && !it->second.second.empty() ? it->second.second : save_mark(set);
        }
        for (const Game& g : games) {
            const std::string console = g.system ? g.system->id : "";
            if (console == "ps2") continue;  // Its cards are of all of its games.
            auto [it, added] = known_numbers_.try_emplace(g.path.string());
            if (added) it->second = lower(console_number(g));
            if (!it->second.empty()) work->numbers.push_back({console, it->second, g.path.string()});
        }
        work->done = true;
    });
}

std::vector<std::string> CloudSaves::owners(const std::string& name) const {
    std::vector<std::string> out;
    if (save_set_shared(name)) return out;
    if (const auto it = stems_.find(name); it != stems_.end()) out.push_back(it->second);
    const std::string console = save_set_console(name), number = save_set_number(name);
    for (const Number& n : numbers_)
        if (!number.empty() && same_console(n.console, console) && number == n.number) out.push_back(n.game);
    for (const auto& [game, names] : state_["games"].obj())
        if (names.is_array() && std::any_of(names.arr().begin(), names.arr().end(), [&](const Json& one) { return one.str_or("") == name; })) out.push_back(game);
    return out;
}

bool CloudSaves::belongs(const std::string& name, const Game& game) const {
    if (!game.system || !same_console(save_set_console(name), game.system->id)) return false;
    if (name == std::string(game.system->id) + "/" + game.stem()) return true;  // It may not be in the library.
    const std::vector<std::string> games = owners(name);
    return games.empty() ? save_set_shared(name) : std::find(games.begin(), games.end(), game.path.string()) != games.end();
}

// Some consoles don't say which game a save is of, so it's the one that was open when it changed.
void CloudSaves::learn() {
    const auto played = std::exchange(played_, {});
    if (!played) return;
    for (const auto& [name, set] : local_) {
        if (set.time < played->since || save_set_console(name) != played->console || save_set_shared(name) || !owners(name).empty()) continue;
        Json& names = state_["games"][played->game];
        if (!names.is_array()) names = Json::array();
        names.push(name), save_state();
    }
}

// Saves of games that aren't on this device are left in the account.
bool CloudSaves::wanted(const App& app, const std::string& name) const {
    const std::vector<std::string> games = owners(name);
    if (games.empty()) return !save_set_tells_game(name) && consoles_.contains(save_set_console(name));
    return std::any_of(games.begin(), games.end(), [&](const std::string& g) { return app.settings.cloud_save(g); });
}

bool CloudSaves::turned_off(const App& app, const std::string& name) const {
    const std::vector<std::string> games = owners(name);
    return !games.empty() && std::none_of(games.begin(), games.end(), [&](const std::string& g) { return app.settings.cloud_save(g); });
}

void CloudSaves::plan(App& app) {
    local_.clear(), marks_ = std::move(work_->marks), numbers_ = std::move(work_->numbers);
    for (SaveSet& set : work_->sets) {
        const std::string name = set.name;
        local_[name] = std::move(set);
    }
    learn();
    const std::string error = (*reply_)["error"].str_or("");
    theirs_.clear(), two_.clear(), tasks_.clear();
    for (const Json& s : (*reply_)["saves"].is_array() ? (*reply_)["saves"].arr() : Json::Array{})
        theirs_[s["name"].str_or("")] = {int(s["version"].as_int()), s["hash"].str_or(""), s["device"].str_or(""), int64_t(s["time"].as_int()), uint64_t(s["size"].as_int() + s["past"]["size"].as_int()), s["gone"].as_bool()};
    if (error.empty()) used_ = uint64_t((*reply_)["used"].as_int()), most_ = uint64_t((*reply_)["most"].as_int()), count_room();

    states_.clear(), times_.clear();
    std::set<std::string> names;
    for (const auto& [name, _] : local_) names.insert(name);
    for (const auto& [name, _] : theirs_) names.insert(name);
    std::deque<Task> ups;
    const Json& sets = std::as_const(state_)["sets"];
    by_game_.clear();
    for (const std::string& name : names) {
        const std::vector<std::string> games = owners(name);
        for (const std::string& g : games) by_game_[g].push_back(name);
        if (!save_set_most(name)) continue;
        const Json& had = sets[name];
        const auto mine = local_.find(name);
        const auto there = theirs_.find(name);
        const bool here = mine != local_.end();
        if (here) times_[name] = mine->second.time;
        const bool asked = asking_ && std::find(games.begin(), games.end(), asked_) != games.end();
        const std::string mark = here ? marks_[name] : "";
        int version = int(had["version"].as_int());
        if (turned_off(app, name) || (here && mark.empty())) {
            if (here) states_[name] = CloudSave::Off;
            continue;
        }
        if (!error.empty()) {  // Not reached. Only what changed here is known.
            if (here) states_[name] = had["refused"].str_or("") == mark ? CloudSave::Off : version && had["mark"].str_or("") == mark ? CloudSave::Saved : CloudSave::Sending;
            continue;
        }
        const bool in_cloud = there != theirs_.end() && !there->second.gone;
        const int last = there == theirs_.end() ? 0 : there->second.version;
        if (version > last) version = 0;
        if (in_cloud) times_[name] = std::max(times_[name], there->second.time);
        if (in_cloud && !here) states_[name] = CloudSave::Saved;
        if (!here) {
            // One that was deleted here isn't brought back until another device changes it.
            if (in_cloud && (asked || (version != last && wanted(app, name) && !waits_.contains(name)))) tasks_.push_back({Task::Down, name});
            continue;
        }
        const bool changed = !version || had["mark"].str_or("") != mark;
        states_[name] = CloudSave::Saved;
        if (!changed && (last == version || !in_cloud)) {
            if (!in_cloud && asked) states_[name] = CloudSave::Sending, ups.push_back({Task::Up, name, last});
            else if (!in_cloud) states_[name] = CloudSave::Off;  // Deleted from the account.
        } else if (!changed) states_[name] = CloudSave::Sending, tasks_.push_back({Task::Down, name});
        else if (had["refused"].str_or("") == mark && !asked) states_[name] = CloudSave::Off;
        else if (states_[name] = CloudSave::Sending; last == version || !in_cloud) ups.push_back({Task::Up, name, last});
        else tasks_.push_back({Task::Same, name});
    }
    Json owners = Json::object();
    for (const auto& [game, all] : by_game_) owners[game] = Json(Json::Array(all.begin(), all.end()));
    if (owners.dump() != std::as_const(state_)["owners"].dump()) state_["owners"] = owners, save_state();
    // The newest first, or the one just played would wait for all of them the first time.
    std::stable_sort(ups.begin(), ups.end(), [&](const Task& a, const Task& b) { return local_[a.name].time > local_[b.name].time; });
    tasks_.insert(tasks_.end(), ups.begin(), ups.end());
    if (asking_) std::stable_partition(tasks_.begin(), tasks_.end(), [&](const Task& t) { const auto games = this->owners(t.name); return std::find(games.begin(), games.end(), asked_) != games.end(); });
    if (!gate_.empty()) {  // A game waits, so only what it may use.
        const size_t all = tasks_.size();
        std::erase_if(tasks_, [&](const Task& t) { return t.kind == Task::Up || !same_console(save_set_console(t.name), gate_console_); });
        if (tasks_.size() != all) due_ = true;
    }
    ++changes_;
    if (!error.empty()) return fail(app, error);
    next(app);
}

void CloudSaves::next(App& app) {
    reply_.reset(), ++changes_;
    std::erase_if(tasks_, [&](const Task& t) {
        const bool off = turned_off(app, t.name);  // Since it was planned.
        if (off) states_[t.name] = CloudSave::Off;
        return off || (full_ && t.kind == Task::Up);
    });
    if (tasks_.empty()) return finish(true);
    if (!is_free(app)) return due_ = true, finish(false);
    task_ = tasks_.front(), tasks_.pop_front();
    if (task_.kind != Task::Down) {
        work_ = std::make_shared<Work>(), step_ = Step::Pack;
        worker_.add([work = work_, set = local_[task_.name]] {
            std::error_code ec;
            work->good = pack_save(set, zip_file()), work->size = fs::file_size(zip_file(), ec), work->hash = file_hash(zip_file());
            work->done = true;
        });
        return;
    }
    Json get = Json::object();
    get["do"] = "get", get["name"] = task_.name, get["hash"] = theirs_[task_.name].hash, get["file"] = text_of(zip_file());
    link_.write(get.dump()), step_ = Step::Take;
}

void CloudSaves::finish(bool good) {
    if (std::exchange(asking_, false)) asked_.clear(), synced_ = good;
    link_.stop(), reply_.reset(), work_.reset(), tasks_.clear();
    step_ = Step::Idle, fresh_ = good && connected_ && !due_, gate_done_ = !gate_.empty(), ++changes_;
    worker_.add([] {
        std::error_code ec;
        fs::remove(zip_file(), ec), trim_saves_before();
    });
}

void CloudSaves::fail(App& app, const std::string& error) {
    log("cloud saves: %s %s", error.c_str(), step_ == Step::Look ? "" : task_.name.c_str());
    if (step_ == Step::Send && (error == "not a save" || error == "large")) {
        state_["sets"][task_.name]["refused"] = marks_[task_.name], set_state(task_.name, CloudSave::Off), save_state();
        return next(app);
    }
    if (step_ == Step::Send && error == "full") {
        set_state(task_.name, CloudSave::Off);
        for (const Task& t : tasks_)
            if (t.kind == Task::Up) set_state(t.name, CloudSave::Off);
        full_ = true;
        if (told_.insert("full").second) app.notices.push(app, NoticeKind::Cloud, tr("a nuvem encheu", "the cloud is full"), tr("os saves novos ficam só aqui", "new saves stay only here"));
        return next(app);
    }
    const bool taking = step_ == Step::Take && !gate_.empty();
    due_ = true, at_ = SDL_GetTicks() + (error == "newer" ? 3000 : error == "offline" || error == "damaged" ? kRetry : kLater);
    finish(false);
    if (taking) app.alert(tr("não deu pra baixar o save da nuvem", "the save in the cloud could not be downloaded"));
}

void CloudSaves::kept(const std::string& name, int version, const SaveSet& set, const std::string& mark) {
    Json one = Json::object();
    one["version"] = version, one["mark"] = mark, one["stamp"] = set.stamp, one["time"] = set.time, times_[name] = set.time;
    state_["sets"][name] = one, set_state(name, CloudSave::Saved), save_state();
}

void CloudSaves::count_room() {
    by_console_.clear();
    for (const auto& [name, there] : theirs_)
        if (there.size) by_console_[save_set_console(name)] += there.size;
    Json room = Json::object();
    room["used"] = int64_t(used_), room["most"] = int64_t(most_), room["consoles"] = Json::object();
    for (const auto& [console, bytes] : by_console_) room["consoles"][console] = int64_t(bytes);
    if (room.dump() != std::as_const(state_)["room"].dump()) state_["room"] = room, save_state();
}

void CloudSaves::set_state(const std::string& name, CloudSave state) { states_[name] = state, ++changes_; }

CloudSaves::Gate CloudSaves::before(App& app, const Game& game) {
    if (!on(app) || app.net || !game.system || game.pc() || !app.settings.cloud_save(game.path.string())) return step_ == Step::Put ? Gate::Wait : Gate::Go;  // Never while files are moved.
    if (of_.empty()) return Gate::Wait;  // Opened by the next update.
    if (gate_ != game.path.string()) {
        gate_ = game.path.string(), gate_console_ = game.system->id, gate_done_ = fresh_ && step_ == Step::Idle;
        // Left for later. What was being sent may have arrived, and then it's the same there.
        if (step_ == Step::Send || step_ == Step::Take) link_.stop(), reply_.reset(), tasks_.clear(), step_ = Step::Idle, due_ = true;
        tasks_.clear();
        if (step_ != Step::Idle) due_ = true;
    }
    if (!gate_done_ && step_ == Step::Look && !reply_ && SDL_GetTicks() - since_ > kPatience) {
        // The scan goes on, but nobody waits for it.
        due_ = true, at_ = SDL_GetTicks() + kRetry, finish(false);
    }
    if (!gate_done_) return Gate::Wait;
    return asked() ? Gate::Ask : Gate::Go;
}

const CloudSaves::Two* CloudSaves::asked() const {
    Game game;
    game.path = gate_;
    for (const System& s : systems())
        if (gate_console_ == s.id) game.system = &s;
    for (const auto& [name, two] : two_) {
        const std::vector<std::string> games = owners(name);
        if (belongs(name, game) || (games.empty() && same_console(save_set_console(name), gate_console_))) return &two;
    }
    return nullptr;
}

void CloudSaves::choose(App& app, bool cloud) {
    const Two* asked = this->asked();
    if (!asked) return;
    const Two two = *asked;
    if (cloud) {  // Asked again if it fails.
        if (!link_.start("saves", app.my_key())) return;
        tasks_ = {{Task::Down, two.name, 0, true}}, gate_done_ = false;
        return next(app);
    }
    two_.erase(two.name);
    // As if this device had the one in the account and changed it, so it's sent after the game.
    Json one = Json::object();
    one["version"] = two.version, one["mark"] = "", one["stamp"] = "";
    state_["sets"][two.name] = one, set_state(two.name, CloudSave::Sending), save_state(), due_ = true;
}

CloudSaves::About CloudSaves::of(const fs::path& save) const {
    const fs::path inside = save.lexically_relative(saves_folder());
    std::string name = save_set_of(inside);
    if (name.empty()) name = save_set_of(inside / "file");  // A folder.
    const auto it = states_.find(name);
    if (it == states_.end() || it->second == CloudSave::Off) return {CloudSave::Off, tr("só aqui", "only here"), 0};
    if (two_.contains(name)) return {CloudSave::Sending, tr("dois saves", "two saves"), 0};
    return it->second == CloudSave::Saved ? About{CloudSave::Saved, tr("na nuvem", "in the cloud"), 0} : About{CloudSave::Sending, tr("enviando", "sending"), 0};
}

CloudSaves::About CloudSaves::of(const App& app, const Game& game) const {
    const About only{CloudSave::Off, tr("só aqui", "only here"), 0};
    if (of_.empty() || !game.system || !app.settings.cloud_save(game.path.string())) return only;
    About out{CloudSave::Saved, tr("na nuvem", "in the cloud"), 0};
    int found = 0;
    int64_t last = 0;
    auto add = [&](const std::string& name) {
        const auto it = states_.find(name);
        if (it == states_.end()) return;
        ++found;
        // A card is of all the games, so its time says nothing about this one.
        if (const auto at = times_.find(name); at != times_.end() && !save_set_shared(name)) last = std::max(last, at->second);
        if (two_.contains(name) && out.state != CloudSave::Off) out = {CloudSave::Sending, tr("dois saves", "two saves"), 0};
        else if (it->second == CloudSave::Off) out = only;
        else if (it->second == CloudSave::Sending && out.state == CloudSave::Saved) out = {CloudSave::Sending, tr("enviando", "sending"), 0};
    };
    if (const auto it = by_game_.find(game.path.string()); it != by_game_.end()) for (const std::string& name : it->second) add(name);
    else if (by_game_.empty()) add(std::string(game.system->id) + "/" + game.stem());  // Before the first look.
    for (const auto& [name, _] : states_)
        if (save_set_shared(name) && save_set_console(name) == game.system->id) add(name);
    out.time = last;
    return found ? out : About{CloudSave::Off, tr("sem save", "no save"), 0};
}

}  // namespace catui
