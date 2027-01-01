#include "core/party_link.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <utility>

#include "core/json.hpp"
#include "core/platform.hpp"

namespace catui {

std::string party_code(std::string_view typed) {
    std::string code;
    for (unsigned char ch : typed)
        if (!std::isspace(ch) && ch != '-') code += char(std::toupper(ch));
    return code.size() == size_t(kPartyCode) && std::all_of(code.begin(), code.end(), [](unsigned char ch) { return std::isalnum(ch); }) ? code : "";
}

std::string party_key() {
    std::random_device chance;
    std::string key;
    while (key.size() < 16) key += "0123456789abcdef"[chance() & 15];
    return key;
}

std::string guest_name() { return "guest" + std::to_string(1000 + std::random_device{}() % 9000); }

bool PartyProcess::start(const std::string& to, const std::string& key) {
    stop();
    const char* other = std::getenv(kPartyServerVariable);
    const std::string program = beside(kPartyProgram).string(), server = other ? other : kPartyServer;
    const char* args[] = {program.c_str(), server.c_str(), to.c_str(), nullptr};
    process_ = SDL_CreateProcess(args, true);
    if (!process_) return log("party: %s did not start: %s", program.c_str(), SDL_GetError()), false;
    Json j = Json::object();
    j["type"] = "key", j["key"] = key;
    return write(j.dump());  // Don't pass the key as an argument, other processes can read those.
}

void PartyProcess::stop() {
    if (process_) {
        if (SDL_IOStream* to = SDL_GetProcessInput(process_)) SDL_CloseIO(to);
        SDL_DestroyProcess(process_);
    }
    process_ = nullptr, in_.clear(), out_.clear();
}

bool PartyProcess::write(const std::string& line) {
    if (!process_) return false;
    out_ += line, out_ += '\n';
    return flush(), process_ != nullptr;
}

void PartyProcess::flush() {
    SDL_IOStream* to = process_ && !out_.empty() ? SDL_GetProcessInput(process_) : nullptr;
    size_t sent = 0;
    while (to && sent < out_.size()) {
        const size_t n = SDL_WriteIO(to, out_.data() + sent, std::min<size_t>(out_.size() - sent, 4096));
        if (!n) break;
        sent += n;
    }
    out_.erase(0, sent);
}

bool PartyProcess::read(std::vector<std::string>& lines) {
    SDL_IOStream* from = process_ ? SDL_GetProcessOutput(process_) : nullptr;
    if (!from) return false;
    flush();
    char part[2048];
    size_t n = 0;
    while ((n = SDL_ReadIO(from, part, sizeof part)) > 0) in_.append(part, n);
    for (size_t end; (end = in_.find('\n')) != std::string::npos; in_.erase(0, end + 1)) lines.push_back(in_.substr(0, end));
    return SDL_GetIOStatus(from) == SDL_IO_STATUS_NOT_READY;
}

static std::vector<std::string> tags_of(const Json& m) {
    std::vector<std::string> out;
    if (m["tags"].is_array())
        for (const Json& tag : m["tags"].arr()) out.push_back(tag.str_or(""));
    return out;
}

Friend friend_of(const Json& m) {
    const Json& a = m["avatar"];
    Friend f{m["id"].str_or(""), m["name"].str_or("?"), {}, int(m["xp"].as_int()), Status(std::clamp(int(m["status"].as_int()), 0, int(Status::Count) - 1)), m["playing"].str_or("")};
    f.avatar.face = int(a["face"].as_int()), f.avatar.fur = int(a["fur"].as_int()), f.avatar.marks = int(a["marks"].as_int()), f.avatar.color = int(a["color"].as_int()), f.avatar.back = int(a["back"].as_int());
    f.picture = a["picture"].str_or(""), f.address = m["address"].str_or(""), f.handle = m["handle"].str_or(""), f.here = m["here"].as_bool();
    f.page = m["page"].str_or(""), f.banner = int(m["banner"].as_int()), f.tags = tags_of(m);
    if (f.id.empty()) f.id = f.address;
    return f;
}

static Json line_of(const Friend& me) {
    Json j = Json::object(), who = Json::object(), avatar = Json::object();
    avatar["face"] = me.avatar.face, avatar["fur"] = me.avatar.fur, avatar["marks"] = me.avatar.marks, avatar["color"] = me.avatar.color, avatar["back"] = me.avatar.back, avatar["picture"] = me.picture;
    who["name"] = me.name, who["avatar"] = avatar, who["xp"] = me.xp, who["status"] = int(me.status), who["playing"] = me.playing;
    j["type"] = "me", j["me"] = who;
    return j;
}

void FriendsLink::close() { link_.stop(), name_.clear(), address_.clear(), card_.reset(), told_.clear(), friends_ = made_up_, asks_ = made_up_asks_, lost(); }

// what was sent before may not have arrived
void FriendsLink::lost() {
    known_ = false, shown_.clear(), saved_versions_.clear(), saved_.clear();
    std::erase_if(pictures_, [](const auto& one) { return one.second.pixels.empty(); });
    for (auto& [_, visit] : visits_)
        if (!visit.page || visit.page->of != visit.asked) visit.asked.clear();
    sending_ = {}, kept_.clear();
}

void FriendsLink::tell(const Friend& me, int banner, int refuses, int seen) {
    if (!link_.runs()) return;
    Json j = line_of(me);
    j["me"]["banner"] = banner, j["me"]["refuses"] = refuses;
    std::string line = j.dump();
    j["seen"] = seen;  // This alone doesn't count as a change.
    if (line != told_ && link_.write(j.dump())) told_ = std::move(line);
}

void FriendsLink::order(const char* type, const char* a, const std::string& av, const char* b, const std::string& bv) {
    if (av.rfind(kMadeUp, 0) == 0) return void(made_up_orders_.push_back({type, av, bv}));
    Json j = Json::object();
    j["type"] = type, j[a] = av;
    if (b) j[b] = bv;
    if (link_.runs()) link_.write(j.dump());
}

std::string FriendsLink::mark_of(const std::string& pixels) {
    if (pixels.empty()) return "";
    uint32_t h = 2166136261u;
    for (const unsigned char b : pixels) h = (h ^ b) * 16777619u;
    char mark[9];
    std::snprintf(mark, sizeof mark, "%08x", h);
    return mark;
}

void FriendsLink::show(const std::string& mark, const std::string& pixels) {
    if (!known_ || mark == shown_) return;
    shown_ = mark, order("picture", "of", mark, "data", base64(pixels));
}

const std::string* FriendsLink::picture_of(const Friend& f) {
    if (f.picture.empty() || f.address.empty()) return nullptr;
    Picture& p = pictures_[f.picture];
    if (!p.pixels.empty()) return &p.pixels;
    // the card may arrive before the picture
    if (const uint64_t now = SDL_GetTicks(); known_ && now >= p.next) order("look", "address", f.address, "of", f.picture), p.next = now + (uint64_t(1000) << std::min(p.tries++, 6));
    return nullptr;
}

void FriendsLink::publish(SharedPage page) {
    if (!known_) return;
    Json j = Json::object();
    j["type"] = "page", j["of"] = page.of, j["page"] = page_json(page);
    if (link_.write(j.dump())) sending_ = std::move(page);
}

void FriendsLink::visit(const Friend& f) {
    if (f.page.empty() || f.address.empty()) return;
    Visit& visit = visits_[f.address];
    visit.used = ++uses_;
    if (visit.asked != f.page && known_ && f.address.rfind(kMadeUp, 0) != 0) visit.asked = f.page, order("visit", "address", f.address);
    if (visits_.size() > kVisits) visits_.erase(std::min_element(visits_.begin(), visits_.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; }));
}

const SharedPage* FriendsLink::page_of(const Friend& f) const {
    const auto it = visits_.find(f.address);
    return f.page.empty() || it == visits_.end() || !it->second.page ? nullptr : &*it->second.page;
}

void FriendsLink::make_up_page(const std::string& address, SharedPage page) { visits_[address] = {page.of, std::move(page), ++uses_}; }

void FriendsLink::make_up(std::vector<Friend> friends, std::vector<Friend> asks) {
    for (std::vector<Friend>* all : {&friends_, &asks_}) std::erase_if(*all, [](const Friend& f) { return f.address.rfind(kMadeUp, 0) == 0; });
    made_up_ = std::move(friends), made_up_asks_ = std::move(asks);
    friends_.insert(friends_.end(), made_up_.begin(), made_up_.end()), asks_.insert(asks_.end(), made_up_asks_.begin(), made_up_asks_.end());
    sort();
}

std::vector<FriendsLink::Order> FriendsLink::take_made_up() { return std::exchange(made_up_orders_, {}); }

const Friend* FriendsLink::find(const std::string& address) const {
    const auto it = std::find_if(friends_.begin(), friends_.end(), [&](const Friend& f) { return f.address == address; });
    return it == friends_.end() ? nullptr : &*it;
}

void FriendsLink::sort() {
    std::stable_sort(friends_.begin(), friends_.end(), [](const Friend& a, const Friend& b) { return a.here != b.here ? a.here : a.name < b.name; });
}

std::vector<FriendsLink::News> FriendsLink::update() {
    std::vector<News> out;
    if (!link_.runs()) return out;
    std::vector<std::string> lines;
    const bool goes_on = link_.read(lines);
    for (const std::string& line : lines) try {
            const Json j = Json::parse(line);
            const std::string type = j["type"].str_or("");
            const Friend from = friend_of(j["from"]);
            if (type == "you") {
                known_ = true, name_ = j["name"].str_or(""), address_ = j["address"].str_or("");
                card_ = Card{int(j["version"].as_int()), {}, int(j["card"]["banner"].as_int()), int(j["card"]["refuses"].as_int()), j["discord"].as_bool(), name_, int(j["rename"].as_int()), tags_of(j)};
                for (const auto& [what, version] : j["kept"].obj()) saved_versions_[what] = int(version.as_int());
                if (j["card"].is_object()) card_->newer = friend_of(j["card"]);
            } else if (type == "lost") lost();
            else if (type == "took" || type == "kept_as" || type == "took_piece") {
                // the server only sends "you" again to the other devices
                if (type != "took_piece") saved_versions_[j["what"].str_or("")] = int(j["version"].as_int());
                saved_.push_back(j);
            } else if (type == "save") new_saves_.push_back({j["name"].str_or(""), int(j["version"].as_int())});
            else if (type == "end") over_ = j["why"].str_or("") == "over";
            else if (type == "friends") {
                friends_.clear(), asks_.clear();
                if (j["friends"].is_array())
                    for (const Json& f : j["friends"].arr()) friends_.push_back(friend_of(f));
                if (j["asks"].is_array())
                    for (const Json& f : j["asks"].arr()) asks_.push_back(friend_of(f));
                friends_.insert(friends_.end(), made_up_.begin(), made_up_.end()), asks_.insert(asks_.end(), made_up_asks_.begin(), made_up_asks_.end());
                sort();
            } else if (type == "friend") {
                for (Friend& f : friends_)
                    if (f.address == from.address) f = from;
                sort();
            } else if (type == "picture") {
                const std::string pixels = from_base64(j["data"].str_or("")), mark = j["of"].str_or("");
                if (pixels.size() == size_t(kSide * kSide * 3) && mark_of(pixels) == mark) pictures_[mark].pixels = pixels;
            } else if (type == "want") {
                const std::string of = j["of"].str_or("");
                if (const auto it = sending_.pieces.find(of); it != sending_.pieces.end()) {
                    Json piece = Json::object();
                    piece["type"] = "piece", piece["of"] = of, piece["w"] = it->second.w, piece["h"] = it->second.h, piece["clear"] = it->second.clear, piece["data"] = base64(it->second.data);
                    if (it->second.frames) piece["frames"] = it->second.frames, piece["every"] = it->second.every;
                    link_.write(piece.dump());
                }
            } else if (type == "kept") {
                if (j["of"].str_or("") == sending_.of) kept_ = sending_.of, sending_ = {};
            } else if (type == "page") {
                if (const auto it = visits_.find(j["from"].str_or("")); it != visits_.end()) {
                    SharedPage& page = it->second.page.emplace(page_from(j["page"]));
                    page.of = j["of"].str_or("");
                    if (std::any_of(page.tiles.begin(), page.tiles.end(), [](const SharedTile& t) { return !t.film.empty(); })) order("films", "address", it->first);
                }
            } else if (type == "piece") {
                const auto it = visits_.find(j["from"].str_or(""));
                if (it != visits_.end() && it->second.page)
                    it->second.page->pieces[j["of"].str_or("")] = {int(j["w"].as_int()), int(j["h"].as_int()), j["clear"].as_bool(), from_base64(j["data"].str_or("")), int(j["frames"].as_int()), int(j["every"].as_int())};
            } else if (type == "said") out.push_back({What::Said, from, j["text"].str_or("")});
            else if (type == "invite") out.push_back({What::Called, from, party_code(j["code"].str_or(""))});
            else if (type == "asked") out.push_back({What::Asked, from, ""});
            else if (type == "befriended") out.push_back({What::Befriended, from, ""});
            else if (type == "answer") {
                const bool friends = j["about"].str_or("") == "befriend";
                Friend who;
                if (const Friend* f = find(j["name"].str_or(""))) who = *f;
                out.push_back({What::Answer, who, j["how"].str_or(""), friends});
            }
        } catch (const std::exception& e) {
            log("friends: %s", e.what());
        }
    if (!goes_on) close();
    return out;
}

bool PartyLink::open(const std::string& code, const std::string& key) {
    leave(), end_ = End::None;
    if (!link_.start(code.empty() ? "new" : code, key)) return link_.stop(), end_ = End::Offline, false;
    return state_ = State::Opening, true;
}

void PartyLink::leave() { link_.stop(), state_ = State::Off, code_.clear(), told_.clear(), me_.clear(), leader_.clear(), setup_ = {}, others_.clear(), said_.clear(), raw_.clear(), mine_ = 0; }

void PartyLink::tell(const Friend& me) {
    if (!link_.runs()) return;
    std::string line = line_of(me).dump();
    if (line != told_ && link_.write(line)) told_ = std::move(line);
}

void PartyLink::say(const std::string& text, const std::string& to) {
    if (state_ != State::On) return;
    Json j = Json::object();
    j["type"] = "say", j["text"] = text;
    if (!to.empty()) j["to"] = to;
    link_.write(j.dump());
}

void PartyLink::set(const PartySetup& setup) {
    if (state_ != State::On) return;
    Json j = Json::object(), one = Json::object();
    one["mode"] = int(setup.mode), one["game"] = setup.game, one["system"] = setup.system;
    j["type"] = "set", j["set"] = one;
    link_.write(j.dump());
}

std::vector<PartyLink::Words> PartyLink::take_said() { return std::exchange(said_, {}); }

bool PartyLink::update() {
    if (!link_.runs()) return end_ != End::None;
    std::vector<std::string> lines;
    const bool goes_on = link_.read(lines);
    bool changed = false;
    for (const std::string& line : lines)
        if (!line.empty() && (line[0] == '~' || line[0] == '=' || line[0] == '%')) raw_.push_back(line);
        else if (link_.runs()) changed = hear(line) || changed;
    if (goes_on || !link_.runs()) return changed;
    return leave(), end_ = End::Offline, true;
}

bool PartyLink::hear(const std::string& line) try {
    const Json j = Json::parse(line);
    const std::string type = j["type"].str_or("");
    if (type == "lost") return state_ = State::Lost, true;
    if (type == "end") {
        const std::string why = j["why"].str_or("");
        leave(), end_ = why == "none" ? End::NoSuch : why == "full" ? End::Full : why == "often" ? End::Often : why == "spent" ? End::Spent : End::Offline;
        return true;
    }
    if (type == "said") {
        const std::string id = j["id"].str_or(""), to = j["to"].str_or("");
        return said_.push_back({id == me_ ? "" : id, j["text"].str_or(""), to.empty() || id != me_ ? (to.empty() ? "" : id) : to}), false;
    }
    if (type != "party" || !j["members"].is_array()) return false;
    state_ = State::On, code_ = j["code"].str_or("");
    me_ = j["you"].str_or(""), leader_ = j["leader"].str_or("") == me_ ? "" : j["leader"].str_or("");
    setup_ = {PartySetup::Mode(std::clamp(int(j["set"]["mode"].as_int()), 0, int(PartySetup::kModes) - 1)), j["set"]["game"].str_or(""), j["set"]["system"].str_or("")};
    others_.clear();
    for (const Json& m : j["members"].arr()) {
        Friend f = friend_of(m);
        f.seat = std::clamp(int(m["player"].as_int(m["seat"].as_int())), 0, Party::kMost - 1);
        if (f.id == me_) mine_ = f.seat;
        if (!f.id.empty() && f.id != me_) others_.push_back(std::move(f));
    }
    return true;
} catch (const std::exception& e) {
    return log("party: %s", e.what()), false;
}

PartyLink::End PartyLink::took_end() { return std::exchange(end_, End::None); }

}  // namespace catui
