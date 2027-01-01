#include "ui/player_page.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_gamepad.h>

#include <algorithm>
#include <cmath>

#include "ui/friend_page.hpp"
#include "ui/menu.hpp"
#include "ui/notices.hpp"
#include "ui/party_lobby.hpp"
#include "ui/tiles.hpp"
#include "ui/tune_edit.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr int kWidest = 720, kRail = 40, kList = 214, kNarrow = 480;
static constexpr int kCover = 44, kFace = 45, kTop = 6 + kCover + 36;
static constexpr int kRow = 31, kGap = 3, kMember = 21, kMemberOpen = 35, kTools = 45, kTitle = 15, kAdd = 16, kMargin = 8, kHead = 30, kField = 24;
static constexpr float kGone = 0.32f;
static constexpr float kOpened = 0.6f;  // Light of the row whose content has the focus.
static constexpr int kOptionsHead = 90, kOptionsGap = 3;  // The options after the status, below kOptionsHead.
static constexpr int kWritten = 11, kSong = 54, kSongWide = 226, kSongRim = 4;
static const char* const kOut[7] = {"####.....", "#.....#..", "#......#.", "#..######", "#......#.", "#.....#..", "####....."};

static constexpr const char* kHost = "host";

static bool turns_tab(Act a) { return a == Act::PrevPage || a == Act::NextPage; }
static constexpr const char* kTabKey = "key:tab";  // Not a letter, so it works while typing.
static bool is_narrow(const Canvas& c) { return c.w() < kNarrow; }

static std::string age(double seconds) {
    if (seconds < 60) return "";
    if (seconds < 3600) return std::to_string(int(seconds / 60)) + " min";
    return std::to_string(int(seconds / 3600)) + " h";
}
// Slightly stronger than the theme's dim color, to be readable over any background.
static Color detail(const Theme& t) { return mix(t.dim, t.text, 0.4f); }
// Invites and friend requests that can still be accepted.
static bool can_take(const App& app, const Notice& n) {
    if (n.kind != NoticeKind::Invite || !n.from) return false;
    if (n.code == kAsksFriend) return std::any_of(app.friends.asks().begin(), app.friends.asks().end(), [&](const Friend& f) { return f.address == n.from->address; });
    return n.code.empty() || n.code.rfind(kMadeUp, 0) == 0 ? !const_cast<App&>(app).party.find(n.from->id) : app.party_code() != n.code;
}

// Returns the width.
static int draw_waiting(App& app, Canvas& c, int x, int cy, int count, float since) {
    if (!count) return 0;
    const std::string text = count > 9 ? "9+" : std::to_string(count);
    const int w = std::max(13, Canvas::text_width(text) + 8), hop = since < 0.4f && !still() ? int(std::lround(std::sin(since / 0.4f * 3.14159f) * 4)) : 0;
    c.fill_round({x, cy - 5 - hop, w, 11}, brand::orange, 5);
    c.text_center(x + w / 2 + 1, cy - 2 - hop, text, brand::ink);
    (void)app;
    return w;
}
static void draw_news_dot(App& app, Canvas& c, int x, int y) { c.fill_round({x, y, 6, 6}, app.theme().panel, 3), c.fill_round({x + 1, y + 1, 4, 4}, brand::orange, 2); }

PlayerPage::PlayerPage() : entry_(std::make_unique<TextEntry>()), menu_(std::make_unique<Menu>()), ask_(std::make_unique<HoldAsk>()), page_(std::make_unique<FriendPage>()), lobby_(std::make_unique<PartyLobby>()) {}
PlayerPage::~PlayerPage() = default;
bool PlayerPage::typing() const { return typing_ != Typing::No || lobby_->typing(); }

std::vector<PlayerPage::Line> PlayerPage::lines(const App& app) const {
    std::vector<Line> out;
    if (place_ == Letters) {
        for (const Notice& n : app.notices.all()) out.push_back({Line::Letter, "#" + std::to_string(n.id), nullptr, &n});
        return out;
    }
    if (place_ == Options) return out;
    if (!app.in_party()) out.push_back({Line::Tools, "tools"});
    for (const Notice& n : app.notices.all())
        if (can_take(app, n) && n.code != kAsksFriend && std::none_of(out.begin(), out.end(), [&](const Line& l) { return l.letter && l.letter->from->id == n.from->id; })) out.push_back({Line::Call, "call " + n.from->id, nullptr, &n});
    for (const Friend& f : app.friends.asks()) out.push_back({Line::Ask, "ask " + f.address, &f});
    if (app.in_party()) {
        out.push_back({Line::All, "all"});
        const size_t top = out.size();
        for (const Friend& f : app.party.friends()) out.push_back({Line::Of, f.key(), &f});
        std::stable_sort(out.begin() + long(top), out.end(), [](const Line& a, const Line& b) { return a.who->seat < b.who->seat; });
        const auto after = std::find_if(out.begin() + long(top), out.end(), [&](const Line& l) { return l.who->seat > app.party.mine; });
        out.insert(after, {Line::Me, "me"});
        out.push_back({Line::Leave, "leave"});
        out.push_back({Line::Tools, "tools"}), out.back().title = tr("amigos", "friends");
    }
    const size_t first = out.size();
    for (const bool here : {true, false}) {
        const size_t from = out.size();
        for (const Friend& f : app.friends.friends())
            if (f.here == here && std::none_of(app.party.friends().begin(), app.party.friends().end(), [&](const Friend& in) { return in.key() == f.address; })) out.push_back({Line::Friend, f.address, &f});
        if (out.size() > from) out[from].title = here ? "online" : "offline", out[from].count = int(out.size() - from);
    }
    // The button is on the title of the first group.
    if (app.in_party() && first < out.size()) out[first - 1].count = out[first].count, out[first - 1].title = std::exchange(out[first].title, "");
    return out;
}
static const std::vector<const char*>& quick_words() {
    static const std::vector<const char*> pt{"bora!", "já vou", "espera aí", "boa!", "kkkk", "miau!"}, en{"let's go!", "on my way", "wait a bit", "nice!", "haha", "meow!"};
    return portuguese() ? pt : en;
}
std::vector<PlayerPage::Tool> PlayerPage::tools_of(const App& app) {
    const Tool last = app.account.in() || app.pretend.on() ? Tool::Add : Tool::Account;
    return app.in_party() ? std::vector<Tool>{last} : std::vector<Tool>{Tool::Open, Tool::Enter, last};
}
PlayerPage::Line PlayerPage::chosen(const App& app) const {
    const std::vector<Line> all = lines(app);
    return all.empty() ? Line{Line::Letter, ""} : all[size_t(std::clamp(at_[place_], 0, int(all.size()) - 1))];
}
// Conversations don't open automatically, only when the player selects one.
bool PlayerPage::reads(const App& app) const { return part_ == Part::Body || (place_ == Letters && !app.notices.all().empty() && gone_ < 0); }
float PlayerPage::opened(const App& app) const { return still() ? float(wide_) : wide_ ? ease_back(wide_t_, app.look.bounce * 0.45f) : wide_t_ * wide_t_ * (3 - 2 * wide_t_); }

bool PlayerPage::chats(const App& app) const {
    const Line l = chosen(app);
    return (l.kind == Line::All && !setup_) || l.kind == Line::Of || l.kind == Line::Friend;
}
bool PlayerPage::sets(const App& app) const { return setup_ && chosen(app).kind == Line::All; }
bool PlayerPage::visits(const App& app) const {
    const Line l = chosen(app);
    return paging_ && (l.kind == Line::Of || l.kind == Line::Friend) && app.friends.find(l.who->address);
}
std::string PlayerPage::with(const App& app) const {
    const Line l = chosen(app);
    return l.kind == Line::Of || l.kind == Line::Friend ? l.key : "";
}
void PlayerPage::choose(const App& app, const std::string& key) { key_[place_] = key, sync(app); }

// The selection follows the item, not its index, since rows can appear or disappear at any time.
void PlayerPage::sync(const App& app) {
    const std::vector<Line> all = lines(app);
    const auto it = std::find_if(all.begin(), all.end(), [&](const Line& l) { return l.key == key_[place_]; });
    if (it != all.end()) at_[place_] = int(it - all.begin());
    else at_[place_] = std::clamp(at_[place_], 0, std::max(0, int(all.size()) - 1)), at_[place_] -= !all.empty() && all[size_t(at_[place_])].still(), key_[place_] = all.empty() ? "" : all[size_t(at_[place_])].key;
}
void PlayerPage::remember(const App& app) {
    const std::vector<Line> all = lines(app);
    key_[place_] = all.empty() ? "" : all[size_t(std::clamp(at_[place_], 0, int(all.size()) - 1))].key;
}

void PlayerPage::open(App& app) {
    open_ = true, typing_ = Typing::No, changed_ = greeted_t_ = said_t_ = 9, gone_ = -1, since_ = shown_ = 0, way_ = 0, scroll_ = lit_y_ = back_ = back_to_ = 0;
    // Open the section with new content: chat first, then notifications.
    const auto& letters = app.notices.all();
    const bool news = std::any_of(letters.begin(), letters.end(), [&](const Notice& n) { return !n.read && !can_take(app, n); });
    place_ = news && !app.party.unread() ? Letters : Together;
    part_ = Part::List, quick_ = -1, setup_ = false;
    at_[0] = at_[1] = 0, key_[0].clear(), key_[1].clear(), talks_.clear();
    sync(app);
    if (place_ == Together) {
        const std::string* newest = app.party.newest_unread();
        const std::vector<Line> all = lines(app);
        const auto called = std::find_if(all.begin(), all.end(), [](const Line& l) { return l.kind == Line::Call || l.kind == Line::Ask; });
        tool_ = 0;
        if (!newest && called != all.end()) choose(app, called->key);
        else choose(app, newest && !newest->empty() ? *newest : app.in_party() ? "all" : app.friends.friends().empty() || !app.friends.friends().front().here ? "tools" : app.friends.friends().front().address);
    }
    with_ = with(app);
    wide_ = reads(app), wide_t_ = wide_ ? 1.f : 0.f;
    for (int i = 0; i < 3; ++i) lit_[i] = i == int(part_) ? 1.f : 0.f;
    put_light(app), rail_y_ = float(place_), said_ = app.party.chat().size();
    rows_.clear(), banner_.forget(), own_ = {};
    if (const Profile* me = app.profiles.active(); me && me->banner == kOwnBanner) own_ = load_image((profile_folder(*me) / "banner.png").string());
    app.mixer.sfx("open");
}

void PlayerPage::close(App& app) {
    menu_->close(), open_ = false, typing_ = Typing::No;
    if (gone_ >= 0) app.notices.clear(), gone_ = -1;
    app.notices.read_all();
    app.mixer.sfx("back");
}

int PlayerPage::high_of(const Line& l) const { return l.kind == Line::Tools ? (l.title.empty() ? 0 : kAdd) : l.kind == Line::All ? kMemberOpen : l.kind == Line::Leave || l.kind == Line::Me ? kMember : l.member() ? (l.key == key_[place_] ? kMemberOpen : kMember) : kRow; }
std::vector<int> PlayerPage::tops(const std::vector<Line>& all) const {
    std::vector<int> at;
    int y = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        const Line::Kind kind = all[i].kind;
        const bool member = all[i].member();
        if (i && !member && y > 0) y += kGap;
        if (kind == Line::All) y += 3;
        if (!all[i].title.empty() && kind != Line::Tools) y += kTitle;
        at.push_back(y), y += high_of(all[i]) + (kind == Line::Leave ? 3 : 0);
    }
    at.push_back(y);
    return at;
}
void PlayerPage::put_light(const App& app) {
    const std::vector<Line> all = lines(app);
    if (all.empty()) return;
    const size_t at = size_t(std::clamp(at_[place_], 0, int(all.size()) - 1));
    lit_y_ = float(tops(all)[at]), lit_h_ = float(high_of(all[at]));
}

void PlayerPage::turn(App& app, Place to) {
    if (to == place_ || to < 0 || to >= kPlaces) return;
    if (gone_ >= 0) app.notices.clear(), gone_ = -1;
    option_ = int(app.settings.status);
    way_ = to > place_ ? 1 : -1, place_ = to, since_ = shown_ = 0, rows_.clear();
    if (part_ == Part::Body) part_ = Part::List;
    scroll_ = 0, roll_.reset(), put_light(app);
    app.mixer.sfx("page");
}

void PlayerPage::answer(App& app, const Friend& who, bool yes) {
    yes ? app.friends.accept(who.address) : app.friends.refuse(who.address);
    std::vector<int> told;
    for (const Notice& n : app.notices.all())
        if (n.code == kAsksFriend && n.from && n.from->address == who.address) told.push_back(n.id);
    for (const int id : told) app.notices.take(id);
    app.mixer.sfx(yes ? "friend" : "back");
}

void PlayerPage::take_invite(App& app, const Notice& n) {
    if (!n.code.empty()) {
        app.enter_party(n.code), app.notices.take(n.id);
        turn(app, Together), choose(app, "all");
        return app.mixer.sfx("friend");
    }
    // Simulated invite, so join a simulated party with them as the leader.
    const Friend host = *n.from;
    app.leave_party(), app.party.join(host), app.party.leader = host.id;
    app.notices.take(n.id);
    turn(app, Together), choose(app, app.party.friends().back().key());
    greeted_ = app.party.friends().back().id, greeted_t_ = 0;
    app.mixer.sfx("friend");
}

void PlayerPage::say(App& app, const std::string& text) {
    back_to_ = 0;
    const std::string whom = with(app);
    if (whom.empty()) return app.say(text);
    if (const Friend* to = app.person(whom)) {
        const Friend one = *to;  // Copy it, the lists may change below.
        app.say(text, &one);
    }
}

void PlayerPage::write() { typing_ = Typing::Words, typing_t_ = 0, back_to_ = 0, entry_->start("", kPartySaid, true, true); }

bool PlayerPage::sings(const App& app, const Tune*& tune, std::string& of) const {
    if (const Said* s = song_of(app, plays_)) return tune = &s->song, of = std::to_string(s->id), true;
    if (!open_ || app.on("play") || place_ != Together || part_ != Part::Body || !visits(app)) return false;
    const Friend& host = *chosen(app).who;
    const SharedPage* page = app.friends.page_of(host);
    return tune = page && !page->song.empty() ? &page->song : nullptr, of = host.address, true;
}

void PlayerPage::to_page(App& app) {
    paging_ = true, typing_ = Typing::No, quick_ = -1, part_ = Part::Body, page_->open();
    app.mixer.sfx("open");
}

void PlayerPage::act_page(App& app, Act a) {
    if (a == Act::Ok) return to_chat(app), app.mixer.sfx("open");
    if (a == Act::Edit) return open_menu(app);
}

void PlayerPage::to_chat(App& app) {
    part_ = Part::Body, quick_ = -1, paging_ = false;
    if (!app.input.without_keys()) write();
}

void PlayerPage::leave_chat(App& app) { typing_ = Typing::No, part_ = Part::List, app.mixer.sfx("back"); }

void PlayerPage::to_list(App& app) {
    if (part_ == Part::List && typing_ == Typing::No && quick_ < 0) return;
    typing_ = Typing::No, quick_ = -1, lobby_->close(), part_ = Part::List;
    app.mixer.sfx("nav");
}

void PlayerPage::act_typing(App& app, Act a) {
    if (typing_ == Typing::Words && turns_tab(a) && !entry_->on_screen(app) && chosen(app).kind == Line::All) return turn_tab(app);
    if (typing_ == Typing::Words && !entry_->on_screen(app)) {
        if (a == Act::Up || a == Act::Down) {
            if (!entry_->text.empty()) return scroll_chat(app, a == Act::Up);
            move_chat(app, a == Act::Up);
            if (song_) typing_ = Typing::No;
            return;
        }
        if (a == Act::Menu) return close(app);
        if (a == Act::Back && app.input.escape()) return leave_chat(app);
        if (a == Act::Ok && entry_->text.find_first_not_of(' ') == std::string::npos) return;
    }
    const TextEntry::Went went = entry_->act(app, a);
    if (went == TextEntry::Went::Back) typing_ = Typing::No, app.mixer.sfx("back");
    if (went != TextEntry::Went::Done) return;
    if (typing_ == Typing::Code) {
        const std::string code = party_code(entry_->text);
        if (code.empty()) return entry_->refuse(), app.mixer.sfx("back");
        typing_ = Typing::No, choose(app, "all"), app.mixer.sfx("ok");
        return app.enter_party(code);
    }
    if (typing_ == Typing::Name) {
        if (entry_->text.empty()) return entry_->refuse(), app.mixer.sfx("back");
        return typing_ = Typing::No, app.friends.befriend(entry_->text), app.mixer.sfx("ok");
    }
    const std::string text = entry_->text.substr(0, entry_->text.find_last_not_of(' ') + 1);
    if (text.empty()) return typing_ = Typing::No, app.mixer.sfx("back");
    say(app, text), entry_->start("", kPartySaid, true, true), app.mixer.sfx("ok");
}

void PlayerPage::act(App& app, Act a) {
    sync(app);
    const Place was = place_;
    const int at = at_[place_];
    press(app, a);
    if (place_ == was && at_[place_] != at) remember(app);
    sync(app);
}

void PlayerPage::to_setup(App& app, bool making) {
    if (place_ != Together) turn(app, Together);
    choose(app, "all"), part_ = Part::Body, typing_ = Typing::No, quick_ = -1, setup_ = true;
    lobby_->open(app, making);
}

// Opens on the tab it was left on, but on the chat if there is something to read.
void PlayerPage::to_party(App& app) { setup_ && !app.party.unread("") ? to_setup(app) : (setup_ = false, to_chat(app)); }

void PlayerPage::turn_tab(App& app) {
    setup_ ? (setup_ = false, lobby_->close(), to_chat(app)) : to_setup(app);
    app.mixer.sfx("page");
}

void PlayerPage::act_setup(App& app, Act a) {
    switch (lobby_->act(app, a)) {
        case PartyLobby::Went::Stay: return;
        case PartyLobby::Went::Game: return close(app), app.back_to_game();
    }
}

void PlayerPage::press(App& app, Act a) {
    if (ask_->act(app, a)) return;
    if (menu_->is_open()) {
        if (a == Act::Back || a == Act::Menu || a == Act::Edit) return menu_->close(), app.mixer.sfx("back");
        return menu_->act(app, a);
    }
    if (typing_ != Typing::No) return act_typing(app, a);
    if (lobby_->picking()) return act_setup(app, a);
    if (quick_ >= 0) return act_chat(app, a);
    if (a == Act::Menu) return close(app);
    if (part_ == Part::Body) {
        if (a == Act::Back && song_) return to_field(app), app.mixer.sfx("back");
        if (a == Act::Back) return leave_chat(app);
        if (visits(app)) return act_page(app, a);
        if (turns_tab(a) && chosen(app).kind == Line::All) return lobby_->making() ? void() : turn_tab(app);
        return sets(app) ? act_setup(app, a) : act_chat(app, a);
    }
    const bool pad = app.input.using_gamepad();
    if (pad && place_ == Together) {
        for (const Tool tool : tools_of(app))
            if (a == button_of(tool)) return pressed_ = tool, pressed_t_ = 0, use(app, tool);
    }
    if (a == Act::Back || a == Act::Notices) return close(app);
    if (a == Act::PrevPage || a == Act::NextPage) return turn(app, Place((place_ + (a == Act::NextPage ? 1 : kPlaces - 1)) % kPlaces));
    if (part_ == Part::Rail) {
        if (a == Act::Up || a == Act::Down) turn(app, Place(place_ + (a == Act::Down ? 1 : -1)));
        else if (a == Act::Right || a == Act::Ok) part_ = Part::List, app.mixer.sfx("nav");
        return;
    }
    if (place_ == Options) return act_options(app, a);
    part_ == Part::List ? act_list(app, a) : act_chat(app, a);
}

bool PlayerPage::roams() const { return part_ != Part::Body && typing_ == Typing::No && !lobby_->picking() && !menu_->is_open() && !ask_->is_open(); }

std::vector<PlayerPage::Choice> PlayerPage::choices(const App& app, const Line& l) const {
    if (l.kind == Line::Leave) return {Choice::Leave};
    if (l.kind == Line::Ask) return {Choice::Accept, Choice::Refuse};
    if (l.kind == Line::Call) return {Choice::Join, Choice::Dismiss};
    if (l.kind == Line::Letter && can_take(app, *l.letter)) return l.letter->code == kAsksFriend ? std::vector<Choice>{Choice::Accept, Choice::Refuse} : std::vector<Choice>{Choice::Join, Choice::Dismiss};
    if (l.kind == Line::Letter) return {Choice::Clear};
    if (l.kind != Line::Friend && l.kind != Line::Of) return {};
    std::vector<Choice> out;
    const bool is_friend = app.friends.find(l.who->address);
    if (part_ == Part::Body && visits(app)) out.push_back(Choice::Talk);
    if (l.kind == Line::Friend && l.who->here && !app.party.full()) out.push_back(Choice::Call);
    if (is_friend && !(part_ == Part::Body && visits(app))) out.push_back(Choice::Page);
    if (!is_friend && !l.who->address.empty() && app.friends.known()) out.push_back(Choice::Befriend);
    if (is_friend) out.push_back(Choice::Remove);
    return out;
}

void PlayerPage::open_menu(App& app) {
    const Line l = chosen(app);
    const std::vector<Choice> all = choices(app, l);
    if (all.empty()) return;
    // Copy it, the lists may change while the menu is open.
    const Friend who = l.who ? *l.who : l.letter && l.letter->from ? *l.letter->from : Friend{};
    const Notice told = l.letter ? *l.letter : Notice{};
    menu_->title = !who.name.empty() && all.front() != Choice::Clear ? who.name : l.kind == Line::Letter ? tr("avisos", "news") : tr("sair da party?", "leave the party?"), menu_->items.clear();
    auto add = [&](const char* text, const char* const* icon, bool danger, std::function<void()> run) {
        menu_->items.push_back({text, [this, run] { menu_->close(), run(); }, nullptr, nullptr, icon, danger});
    };
    for (const Choice one : all) switch (one) {
            case Choice::Page: add(tr("ver perfil", "see profile"), mask::eye, false, [this, &app] { to_page(app); }); break;
            case Choice::Talk: add(tr("conversar", "talk"), mask::chat, false, [this, &app] { to_chat(app); }); break;
            case Choice::Call: add(app.called(who) ? tr("chamar de novo", "call again") : tr("chamar pra party", "call to the party"), mask::people, false, [&app, who] { app.invite(who); }); break;
            case Choice::Befriend: add(tr("adicionar amigo", "add as a friend"), mask::people, false, [&app, who] { app.friends.befriend_address(who.address); }); break;
            case Choice::Remove: add(tr("remover amigo", "remove friend"), mask::trash, true, [this, &app, who] { leaving_ = who.address, ask_->open(app); }); break;
            case Choice::Accept: add(tr("aceitar", "accept"), mask::people, false, [this, &app, who] { answer(app, who, true); }); break;
            case Choice::Refuse: add(tr("recusar", "refuse"), mask::trash, true, [this, &app, who] { answer(app, who, false); }); break;
            case Choice::Join: add(tr("entrar na party", "join the party"), mask::people, false, [this, &app, told] { take_invite(app, told); }); break;
            case Choice::Dismiss: add(tr("recusar", "refuse"), mask::trash, true, [&app, told] { app.notices.take(told.id), app.mixer.sfx("back"); }); break;
            case Choice::Clear: add(tr("limpar avisos", "clear the news"), mask::trash, true, [this, &app] { gone_ = 0, app.mixer.sfx("page"); }); break;
            case Choice::Leave: add(tr("sair", "leave"), kOut, true, [this, &app] { app.leave_party(), choose(app, "tools"); }); break;
        }
    menu_->open(), app.mixer.sfx("open");
}
// On a gamepad each tool has its own button that works from anywhere on the page.
Act PlayerPage::button_of(Tool tool) { return tool == Tool::Add || tool == Tool::Account ? Act::Notices : tool == Tool::Enter ? Act::PrevArea : Act::Start; }

void PlayerPage::use(App& app, Tool tool) {
    switch (tool) {
        case Tool::Open: return app.enter_party(), to_setup(app, true), app.mixer.sfx("ok");
        case Tool::Enter: return typing_ = Typing::Code, typing_t_ = 0, entry_->start("", kPartyCode, false), app.mixer.sfx("open");
        case Tool::Account: return close(app), app.open_settings("system", "sign in or make an account");
        case Tool::Add: return typing_ = Typing::Name, typing_t_ = 0, entry_->start("", 16, false), entry_->of_account(), app.mixer.sfx("open");
    }
}

void PlayerPage::act_list(App& app, Act a) {
    const std::vector<Tool> tools = tools_of(app);
    const bool on_tools = chosen(app).kind == Line::Tools;
    tool_ = std::min(tool_, int(tools.size()) - 1);
    if (on_tools && (a == Act::Left || a == Act::Right) && (a == Act::Right || tool_ > 0)) {
        const int to = std::clamp(tool_ + (a == Act::Right ? 1 : -1), 0, int(tools.size()) - 1);
        if (to != tool_) tool_ = to, shown_ = 0, app.mixer.sfx("nav");
        return;
    }
    if (a == Act::Left) return part_ = Part::Rail, app.mixer.sfx("nav");
    const std::vector<Line> all = lines(app);
    const int n = int(all.size());
    int& at = at_[place_];
    at = std::clamp(at, 0, std::max(0, n - 1));
    if (!n || gone_ >= 0) return;
    if (a == Act::Up || a == Act::Down) {
        const int way = a == Act::Down ? 1 : -1;
        int to = at + way;
        while (to > 0 && to < n && all[size_t(to)].still()) to += way;
        if (to >= 0 && to < n) at = to, shown_ = 0, app.mixer.sfx("nav");
        return;
    }
    if (a == Act::PrevArea || a == Act::NextArea) {
        auto starts = [&](int i) { return i == 0 || !all[size_t(i)].title.empty() || all[size_t(i)].kind == Line::All || (!all[size_t(i)].member() && all[size_t(i)].kind != all[size_t(i - 1)].kind); };
        int to = at + (a == Act::NextArea ? 1 : -1);
        while (to > 0 && to < n && !starts(to)) to += a == Act::NextArea ? 1 : -1;
        // Wrap around on gamepads, since the other trigger is used by a tool.
        if (to >= n && place_ == Together && app.input.using_gamepad()) to = std::min(1, n - 1);
        to = std::clamp(to, 0, n - 1);
        if (to != at) at = to, shown_ = 0, app.mixer.sfx("nav");
        return;
    }
    const Line l = all[size_t(at)];
    if (a == Act::Edit && l.kind != Line::Leave) return open_menu(app);
    if (a != Act::Ok) return;
    switch (l.kind) {
        case Line::Tools: return use(app, tools[size_t(tool_)]);
        case Line::Leave: return open_menu(app);  // Ask for confirmation.
        case Line::Me: return;
        case Line::All: return to_party(app), app.mixer.sfx("open");
        case Line::Of:
        case Line::Friend: return to_chat(app), app.mixer.sfx("open");
        case Line::Ask:
        case Line::Call: return open_menu(app);
        case Line::Letter:
            if (can_take(app, *l.letter)) return open_menu(app);
            if (l.letter->code == kNewVersion) return close(app), app.open_settings("system", "updates");
    }
}

void PlayerPage::scroll_chat(App& app, bool up) {
    const float to = std::clamp(back_to_ + (up ? 40.f : -40.f), 0.f, float(most_));
    if (to != back_to_) back_to_ = to, app.mixer.sfx("nav");
}

const Said* PlayerPage::song_of(const App& app, unsigned id) const {
    const std::vector<Said>& all = app.party.chat();
    const auto it = std::find_if(all.begin(), all.end(), [&](const Said& s) { return id && s.id == id; });
    return it == all.end() ? nullptr : &*it;
}

void PlayerPage::toggle_song(App& app, const Said& s) {
    plays_ = plays_ == s.id ? 0 : s.id, played_ = 0;
    if (!plays_) app.mixer.sfx("back");
}

void PlayerPage::copy_song(App& app, const Said& s) { SDL_SetClipboardText(s.song.code().c_str()), app.alert(tr("código copiado", "code copied")), app.mixer.sfx("ok"); }

void PlayerPage::to_field(App& app) {
    song_ = 0, back_to_ = 0;
    if (!app.input.without_keys()) write();
}

void PlayerPage::move_chat(App& app, bool up) {
    constexpr float kStep = 40, kAround = 8;
    const auto at = std::find_if(songs_.begin(), songs_.end(), [&](const Song& s) { return s.id == song_; });
    const Song* next = nullptr;
    if (up && at != songs_.end()) next = at + 1 != songs_.end() ? &*(at + 1) : nullptr;
    else if (up) {
        const auto first = std::find_if(songs_.begin(), songs_.end(), [&](const Song& s) { return float(s.high) > back_to_; });
        next = first != songs_.end() ? &*first : nullptr;
    } else if (at != songs_.end() && at != songs_.begin()) next = &*(at - 1);
    if (next && (up ? float(next->low) < back_to_ + float(seen_) + kStep : float(next->high) > back_to_ - kStep)) {
        const float least = float(next->high) + kAround - float(seen_), most = std::max(0.f, float(next->low) - kAround);
        song_ = next->id, back_to_ = std::clamp(back_to_, std::max(0.f, std::min(least, most)), std::max(most, least));
        return app.mixer.sfx("nav");
    }
    if (!up && song_ && back_to_ <= 0) return to_field(app), app.mixer.sfx("nav");
    scroll_chat(app, up);
}

void PlayerPage::act_chat(App& app, Act a) {
    const int own = !mine_.empty(), n = int(quick_words().size()) + own;  // The song of the player goes first.
    if (quick_ >= 0) {
        if (a == Act::Left || a == Act::Right) quick_ = (quick_ + (a == Act::Right ? 1 : n - 1)) % n, app.mixer.sfx("nav");
        else if (a == Act::Ok && quick_ < own) say(app, mine_.code()), app.mixer.sfx("ok"), quick_ = -1;
        else if (a == Act::Ok) say(app, quick_words()[size_t(quick_ - own)]), app.mixer.sfx(quick_ == n - 1 ? "meow" : "ok"), quick_ = -1;
        else if (a == Act::Notices || a == Act::Back || a == Act::Menu) quick_ = -1, app.mixer.sfx("back");
        return;
    }
    if (a == Act::Up || a == Act::Down) return move_chat(app, a == Act::Up);
    if (const Said* s = song_of(app, song_)) {
        if (a == Act::Ok) return toggle_song(app, *s);
        if (a == Act::Edit) return copy_song(app, *s);
    }
    if (a == Act::Ok) return write(), app.mixer.sfx("open");
    if (a == Act::Edit) return open_menu(app);
    if (a == Act::Notices) {
        PageLook look;
        look.load(), mine_ = look.song;
        return song_ = 0, quick_ = 0, quick_x_ = quick_to_ = 0, back_to_ = 0, app.mixer.sfx("open");
    }
}

// Least important first, those are dropped when there isn't enough room.
std::vector<Hint> PlayerPage::hints(App& app) const {
    if (menu_->is_open()) return {{Act::Ok, tr("escolher", "select")}, {Act::Back, tr("voltar", "back")}};
    if (typing_ == Typing::Words && !entry_->on_screen(app)) return {{Act::Ok, tr("mandar", "send")}, {Act::Back, tr("voltar", "back"), "key:escape"}};
    if (typing_ != Typing::No) return entry_->hints(app, tr("voltar", "back"));
    if (lobby_->picking()) return lobby_->hints(app);
    if (part_ == Part::Body && sets(app)) {
        std::vector<Hint> out = lobby_->hints(app);
        out.push_back({Act::Back, tr("voltar", "back")});
        return out;
    }
    if (part_ == Part::Body && visits(app)) return {{Act::Edit, tr("opções", "options")}, {Act::Ok, tr("conversar", "talk")}, {Act::Back, tr("voltar", "back")}};
    if (place_ == Options && part_ == Part::List) return {{Act::Ok, option_ < int(Status::Count) ? tr("escolher", "select") : tr("mudar", "change")}, {Act::Back, tr("fechar", "close")}};
    std::vector<Hint> out;
    const std::vector<Line> all = lines(app);
    if (quick_ >= 0) out = {{Act::Ok, tr("mandar", "send")}, {Act::Back, tr("voltar", "back")}};
    else if (part_ == Part::Body && song_) out = {{Act::Edit, tr("copiar", "copy")}, {Act::Ok, plays_ == song_ ? tr("parar", "stop") : tr("tocar", "play")}, {Act::Back, tr("voltar", "back")}};
    else if (part_ == Part::Body) {
        if (!choices(app, chosen(app)).empty()) out.push_back({Act::Edit, tr("opções", "options")});
        out.insert(out.end(), {{Act::Notices, tr("rápidas", "quick")}, {Act::Ok, tr("escrever", "write")}, {Act::Back, tr("voltar", "back")}});
    }
    else {
        if (part_ == Part::List && !all.empty() && gone_ < 0) {
            const Line& l = all[size_t(std::min(at_[place_], int(all.size()) - 1))];
            const bool answers = l.kind == Line::Ask || l.kind == Line::Call || (l.kind == Line::Letter && can_take(app, *l.letter));
            const char* ok = answers ? tr("responder", "answer") : l.kind == Line::Letter ? (l.letter->code == kNewVersion ? tr("atualizar", "update") : nullptr) :
                             l.kind == Line::All ? tr("abrir", "open") : l.kind == Line::Of || l.kind == Line::Friend ? tr("conversar", "talk") : l.kind == Line::Leave ? tr("sair", "leave") : tr("escolher", "select");
            if (!answers && l.kind != Line::Leave && !choices(app, l).empty()) out.push_back({Act::Edit, tr("opções", "options")});
            if (ok) out.push_back({Act::Ok, ok});
        }
        out.push_back({Act::Back, tr("fechar", "close")});
    }
    return out;
}

void PlayerPage::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(open_ ? dt / 0.24 : -dt / 0.16), 0.f, 1.f);
    if (!is_seen()) return;
    const float t = float(dt);
    sync(app);
    for (float& one : switched_) one += t;
    waited_t_ += t;
    if (const int now = app.party.unread(); now != waited_) waited_t_ = now > waited_ ? 0 : waited_t_, waited_ = now;
    changed_ += t, pressed_t_ += t, since_ += t, shown_ += t, greeted_t_ += t, said_t_ += t;
    if (typing_ != Typing::No) entry_->update(app, dt), typing_t_ += t;
    if (menu_->is_open() && (part_ == Part::Rail || choices(app, chosen(app)).empty())) menu_->close();
    menu_->update(dt);
    if (menu_->is_seen()) menu_->aim(row_at_, app.canvas.w(), app.canvas.h(), dt);
    page_->update(dt);
    if (part_ == Part::Body && visits(app)) app.friends.visit(*chosen(app).who);
    if (ask_->update(app, dt)) part_ = Part::List, app.friends.unfriend(leaving_), app.mixer.sfx("back"), app.alert(tr("não é mais seu amigo", "is your friend no more"));
    if (part_ != Part::Body || !sets(app)) lobby_->close();
    tab_x_ = still() ? float(setup_) : follow(tab_x_, float(setup_), dt, 20);
    lobby_->update(app, dt, part_ == Part::Body && sets(app));
    // Wait until the selection stops moving before expanding the content.
    if (const bool now = reads(app); now != wide_ && (part_ == Part::Body || shown_ > 0.22f)) wide_ = now;
    wide_t_ = std::clamp(wide_t_ + float(wide_ ? dt / 0.36 : -dt / 0.2), 0.f, 1.f);
    if (gone_ >= 0 && (gone_ += t) > kGone + 0.3f) app.notices.clear(), gone_ = -1;
    if (!chats(app)) {
        if (part_ == Part::Body && !sets(app)) part_ = Part::List;
        if (typing_ == Typing::Words) typing_ = Typing::No;
        quick_ = -1;
    }
    if (const size_t now = app.party.chat().size(); now != said_) {
        said_ = now, said_t_ = 0;
        if (now && !app.party.chat().back().mine && !app.party.chat().back().news) talks_[app.party.chat().back().who.key()] = 0;
    }
    for (auto& [who, since] : talks_) since += t;
    const bool talking = open_ && part_ == Part::Body && chats(app) && !visits(app);
    if (!talking) song_ = plays_ = 0;
    if (const Said* s = song_of(app, plays_)) {
        const float heard = app.mixer.tune_at();
        played_ = std::fmod(heard >= 0 ? heard : played_ + t / float(s->song.step_time()), float(s->song.steps()));
    }
    if (talking) {  // The right stick scrolls the conversation.
        constexpr float kDead = 0.2f, kFastest = 420;
        const float y = float(app.input.axis(SDL_GAMEPAD_AXIS_RIGHTY)) / 32767;
        if (std::fabs(y) > kDead) back_to_ = std::clamp(back_to_ - (y - std::copysign(kDead, y)) / (1 - kDead) * kFastest * t, 0.f, float(most_));
        const auto at = std::find_if(songs_.begin(), songs_.end(), [&](const Song& s) { return s.id == song_; });
        if (song_ && (at == songs_.end() || float(at->high) < back_to_ || float(at->low) > back_to_ + float(seen_))) song_ = 0;
    }
    const std::vector<Line> all = lines(app);
    const int n = int(all.size());
    int& at = at_[place_];
    at = std::clamp(at, 0, std::max(0, n - 1));
    if (place_ == Together) {
        if (const std::string now = with(app); now != with_) with_ = now, back_ = back_to_ = 0, shown_ = 0, song_ = plays_ = 0;
        if (open_ && chats(app) && part_ == Part::Body && !visits(app)) app.party.seen(with_);
    }
    if (open_ && place_ == Letters && n && !all[size_t(at)].letter->read && shown_ > 0.5f) app.notices.read(all[size_t(at)].letter->id);
    for (int i = 0; i < 3; ++i) lit_[i] = follow(lit_[i], i == int(part_) ? 1.f : 0.f, dt, 18);
    rail_y_ = follow(rail_y_, float(place_), dt, 22);
    const std::vector<int> top = tops(all);
    const int here = n ? top[size_t(at)] : 0, tall = n ? high_of(all[size_t(at)]) : kRow;
    lit_y_ = follow(lit_y_, float(here), dt, 24), lit_h_ = follow(lit_h_, float(tall), dt, 24);
    const int least = here + tall - high_, to = app.spots.leads() ? std::clamp(int(std::lround(scroll_)), least, std::max(least, here)) : here - (high_ - tall) / 2;
    // Within the options, the focus is a row under the header.
    const int option = option_ - int(Status::Count), option_top = kOptionsHead + option * (option_high() + kOptionsGap);
    const int options_to = part_ != Part::List || option < 0 ? 0 : std::clamp(int(std::lround(scroll_)), option_top + option_high() - high_, option_top);
    const int focused = place_ == Options ? std::clamp(options_to, 0, options_most_) : std::clamp(to, 0, std::max(0, top.back() - high_));
    scroll_ = follow(scroll_, roll_.to(place_ == Options ? option_ : at, float(focused)), dt, 18);
    back_to_ = std::min(back_to_, float(most_)), back_ = follow(back_, back_to_, dt, 18), quick_x_ = follow(quick_x_, quick_to_, dt, 20);
    for (int i = 0; i < n; ++i) {
        const float y = float(top[size_t(i)]), h = float(high_of(all[size_t(i)]));
        const auto [it, fresh] = rows_.try_emplace(all[size_t(i)].key, Row{y, h, since_ < 0.5f ? 9.f : 0.f});
        Row& row = it->second;
        row.in += t;
        if (!fresh) row.y = follow(row.y, y, dt, 18), row.h = follow(row.h, h, dt, 20);
    }
    std::erase_if(rows_, [&](const auto& one) { return std::none_of(all.begin(), all.end(), [&](const Line& l) { return l.key == one.first; }); });
}

void PlayerPage::draw(App& app, Canvas& c) {
    if (out_ <= 0) return;
    const int edge = is_narrow(c) ? 4 : 10, most = std::min(kWidest, c.w() - 2 * edge), least = kRail + 1 + kList;
    const int w = is_narrow(c) ? most : std::min(c.w() - edge, least + int(std::lround(float(most - least) * opened(app))));
    draw_popup(app, c, layer_, {edge, edge, w, c.h() - 2 * edge}, out_, open_, hints(app), [&](Canvas& on, const Rect& body) { draw_inside(app, on, body, most); }, 0, c.w(), 0.82f);
    if (menu_->is_seen()) menu_->draw_beside(app, c, row_at_);
    if (const Friend* who = app.friends.find(leaving_))
        ask_->draw(app, c, tr("remover amigo?", "remove friend?"), who->name + tr(" sai da sua lista, e você da lista dele", " leaves your list, and you theirs"), tr("dá pra pedir amizade de novo", "you can ask to be friends again"),
                   [&](Canvas& on, const Rect& r) { draw_friend(app, on, r.cx(), r.cy(), 41, *who, false); });
    if (typing_ != Typing::Code && typing_ != Typing::Name) return;
    const int box_w = std::min(kTypingW, c.w() - 20), box_h = std::min(kTypingH, c.h() - 60);
    const Rect box{(c.w() - box_w) / 2, (c.h() - box_h) / 2 - 10, box_w, box_h};
    app.spots.over(c, box);
    draw_panel(app, c, box, true);
    const std::string mine = app.friends.known() ? tr("o seu é ", "yours is ") + handle_text(app.friends.name()) : std::string(tr("sem conexão com os amigos", "no connection to the friends"));
    entry_->draw(app, c, box.grown(-12), typing_ == Typing::Name ? tr("nome do amigo", "name of the friend") : tr("código da party", "code of the party"),
                 typing_ == Typing::Name ? mine.c_str() : tr("6 letras e números", "6 letters and numbers"), typing_t_);
}

void PlayerPage::draw_inside(App& app, Canvas& c, const Rect& body, int most) {
    const Color line = mix(app.theme().panel, app.theme().text, 0.12f);
    const bool narrow = is_narrow(c);
    const Rect rail{body.x, body.y, narrow ? 28 : kRail, body.h};
    const Rect list{rail.right() + 1, body.y, narrow ? body.right() - rail.right() - 1 : kList, body.h};
    // Always laid out at full size and revealed, instead of being resized.
    const Rect rest = narrow ? list : Rect{list.right() + 1, body.y, body.x + most - list.right() - 1, body.h};
    draw_rail(app, c, rail);
    c.fill({rail.right(), body.y + 1, 1, body.h - 1}, line);
    if (!narrow || part_ != Part::Body) {
        draw_me(app, c, list);
        if (roams()) app.spots.turns(c, list);
        const Rect under{list.x + kMargin, list.y + kTop, list.w - 2 * kMargin, list.h - kTop - 6};
        const int tools = app.in_party() ? 0 : kTools + 6;
        if (place_ == Together && tools) draw_tools(app, c, {under.x, under.y, under.w, kTools});
        if (place_ == Together) draw_list(app, c, {under.x, under.y + tools, under.w, under.h - tools});
        else place_ == Options ? draw_options(app, c, under) : draw_list(app, c, under);
        if (narrow) return;
        if (body.right() - list.right() < 4) return;
        c.fill({list.right(), body.y + 1, 1, body.h - 1}, line);
    }
    const Rect was = c.clip();
    if (!narrow) c.set_clip(intersect(was, {list.right() + 1, body.y + 1, body.right() - list.right() - 2, body.h - 1}));
    const Rect at = narrow ? rest : rest.moved(-int(std::lround((1 - std::min(1.f, opened(app))) * 60)), 0);
    if (place_ == Letters) draw_letter(app, c, at);
    else if (visits(app)) draw_page(app, c, at);
    else if (chats(app)) draw_chat(app, c, at);
    else if (sets(app)) draw_setup(app, c, at);
    c.set_clip(was);
}

// Nearly opaque, to be readable over any wallpaper.
static Color surface(const Theme& t, float strong, Color tint = 0, float how = 0) { return see_through(mix(mix(t.panel, t.text, strong), tint, how), 0.86f); }

void PlayerPage::draw_rail(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    static const char* const* const kIcons[kPlaces] = {mask::people, mask::bell, mask::sliders};
    const bool news[kPlaces] = {place_ != Together && app.party.unread() > 0, place_ != Letters && app.notices.unread() > 0, false};
    const int side = std::min(28, r.w - 4), step = side + 8, top = r.cy() - (kPlaces * step - 8) / 2;
    const Rect lit{r.cx() - side / 2, top + int(std::lround(rail_y_ * float(step))), side, side};
    c.fill_round(lit, see_through(t.text, 0.1f), app.look.tile());
    for (int i = 0; i < kPlaces; ++i) {
        const int cy = top + i * step + side / 2;
        const bool under = app.spots.add(c, {r.x, cy - step / 2, r.w, step}, nullptr, [this, i](App& app) { to_list(app), turn(app, Place(i)); });
        draw_mask(c, kIcons[i], r.cx(), cy, side > 24 ? 2 : 1, i == place_ ? app.look.accent : under ? t.text : detail(t));
        if (news[i]) c.fill_round({r.cx() + side / 2 - 7, cy - side / 2 + 1, 6, 6}, brand::orange, 3);
    }
    if (lit_[0] > 0.02f) draw_focus(app, c, lit, app.look.tile(), lit_[0]);
    if (roams()) app.spots.turns(c, r, true);
    if (r.w < kRail) return;
    if (!roams()) return;
    draw_key(app, c, Act::PrevPage, r.cx() - key_width(app, Act::PrevPage) / 2, top - 21, true);
    draw_key(app, c, Act::NextPage, r.cx() - key_width(app, Act::NextPage) / 2, top + kPlaces * step, true);
}

void PlayerPage::draw_me(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect cover{r.x + 6, r.y + 6, r.w - 12, kCover};
    const Profile* me = app.profiles.active();
    banner_.draw(app, c, cover, me ? me->banner : 0, 1, &own_, false, std::max(0, app.look.panel() - 3));
    const int cat = r.x + kMargin + 4 + kFace / 2, cy = cover.bottom() + 2;
    const int hop = changed_ < 0.3f ? int(std::lround(std::sin(changed_ / 0.3f * 3.14159f) * 3)) : 0;
    c.fill_round({cat - kFace / 2 - 3, cy - kFace / 2 - 3, kFace + 6, kFace + 6}, t.panel, app.look.round(float(kFace) / 2 + 3));
    app.player_bubble.draw_me(app, c, cat, cy - hop, kFace);
    const int from = cat + kFace / 2 + 11, room = r.right() - kMargin - from;
    const bool big = Canvas::text_width(app.settings.player, Font::Big) <= room;
    c.text(from, cover.bottom() + (big ? 6 : 8), ellipsis(app.settings.player, room, big ? Font::Big : Font::Small), t.text, big ? Font::Big : Font::Small);
    const Status s = app.settings.status;
    const float in = ease_out(std::min(1.f, changed_ / 0.2f));
    const Color color = status_color(app, s);
    const Rect was = c.clip();
    c.set_clip(intersect(was, {from, cover.bottom() + 18, room, 12}));
    const Game* game = app.shown_game();
    const std::string now = ellipsis(game ? game->name : status_name(s), room);
    c.text(from, cover.bottom() + 21 + int(std::lround((1 - in) * 9)), now, see_through(app.settings.dark ? color : mix(color, brand::ink, 0.45f), in));
    c.set_clip(was);
}

// Settings::refuses is inverted, so an option is on when the bit is not set.

struct Taken {
    int bit;
    const char* const* icon;
    const char *pt, *en, *about_pt, *about_en;
    bool friends;  // Not available for guests.
};
static const Taken kTaken[] = {
    {kNoAsks, mask::people, "pedidos de amizade", "friend requests", "quem quiser pode te pedir", "anybody may ask you", true},
    {kNoCalls, mask::bell, "convites de party", "party invites", "amigos podem te chamar", "friends may call you", true},
    {kNoGame, mask::pad, "mostrar o jogo", "show the game", "o que você joga aparece", "others see what you play", false},
    {kNoDirect, mask::plug, "conexão direta", "direct connection", "seu amigo vê o seu ip", "your friend sees your ip", true},
};

void PlayerPage::act_options(App& app, Act a) {
    static_assert(std::size(kTaken) == kPrivacy);
    constexpr int tiles = int(Status::Count), all = tiles + int(std::size(kTaken));
    int to = option_;
    if (a == Act::Left && (option_ == 0 || option_ >= tiles)) return part_ = Part::Rail, app.mixer.sfx("nav");
    if (option_ < tiles && (a == Act::Left || a == Act::Right)) to = std::min(option_ + (a == Act::Right ? 1 : -1), tiles - 1);
    else if (a == Act::Down) to = option_ < tiles ? tiles : std::min(option_ + 1, all - 1);
    else if (a == Act::Up) to = option_ == tiles ? int(app.settings.status) : option_ > tiles ? option_ - 1 : option_;
    if (to != option_) return option_ = to, shown_ = 0, app.mixer.sfx("nav");
    if (a != Act::Ok) return;
    if (option_ < tiles) {
        if (app.settings.status != Status(option_)) app.settings.status = Status(option_), changed_ = 0;
        return app.settings.save(), app.mixer.sfx("ok");
    }
    const Taken& one = kTaken[option_ - tiles];
    if (one.friends && !app.account.in() && !app.pretend.on()) return app.mixer.sfx("back"), app.alert(tr("precisa de uma conta", "it takes an account"));
    app.settings.refuses ^= one.bit, switched_[option_ - tiles] = 0;
    app.settings.save(), app.mixer.sfx("ok");
}

// Shrinks to fit before it has to scroll.
int PlayerPage::option_high() const { return std::clamp((high_ - kOptionsHead - 2 * kOptionsGap) / kPrivacy, 24, 31); }

void PlayerPage::draw_options(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const bool focused = part_ == Part::List;
    auto in = [&](int turn) { return int(std::lround((1 - ease_back(std::clamp((since_ - 0.045f * float(turn)) / 0.3f, 0.f, 1.f), app.look.bounce)) * float(way_ * (r.w + 12)))); };
    auto spot = [&](const Rect& at, int i) {
        app.spots.add(c, at, [this, i](App& app) {
            if (part_ == Part::List && option_ == i) return;
            part_ = Part::List, option_ = i, shown_ = 0, app.mixer.sfx("nav");
        });
    };
    auto section = [&](int y, const char* name) {
        c.text(r.x + 3, y, name, detail(t), Font::Thin);
        const int from = r.x + 9 + Canvas::text_width(name, Font::Thin);
        c.fill({from, y + 2, std::max(0, r.right() - from), 1}, see_through(detail(t), 0.25f));
    };
    const Rect was = c.clip(), seen = r.grown(3);
    high_ = r.h;
    const int most = std::max(0, kOptionsHead + kPrivacy * (option_high() + kOptionsGap) - kOptionsGap - r.h), scroll = std::min(int(std::lround(scroll_)), most);
    options_most_ = most, roll_.area(app, c, seen, 1, float(most), scroll_);
    melt_.keep(c, seen);
    c.set_clip(intersect(was, seen));
    int y = r.y + 2 - scroll;
    section(y, "status"), y += 12;
    constexpr int tiles = int(Status::Count), gap = 4, high = 45;
    const int w = (r.w - (tiles - 1) * gap) / tiles;
    for (int i = 0; i < tiles; ++i) {
        const Status s = Status(i);
        const bool on = app.settings.status == s, here = focused && option_ == i;
        const Color color = status_color(app, s);
        const Rect at = Rect{r.x + i * (w + gap), y, i + 1 == tiles ? r.right() - r.x - i * (w + gap) : w, high}.moved(in(i), 0);
        spot(at, i);
        c.fill_round(at, on ? surface(t, 0.08f, color, 0.26f) : surface(t, 0.07f), app.look.tile());
        const int hop = on && changed_ < 0.3f && !still() ? int(std::lround(std::sin(changed_ / 0.3f * 3.14159f) * 4)) : 0, cx = at.cx(), cy = at.y + 17 - hop;
        c.circle(cx, cy, 8, on ? color : mix(color, t.panel, 0.45f));
        if (s == Status::Busy) c.fill({cx - 4, cy - 1, 9, 3}, brand::cream);
        else if (s == Status::Hidden) c.circle(cx, cy, 4, on ? mix(t.panel, color, 0.2f) : t.panel);
        else if (on) c.fill_round({cx - 2, cy - 2, 5, 5}, brand::cream, 2);
        c.text_center(cx, at.bottom() - 11, ellipsis(status_name(s), at.w - 4, Font::Thin), on ? t.text : detail(t), Font::Thin);
        if (here) draw_focus(app, c, at, app.look.tile(), lit_[1]);
    }
    y += high + 5;
    const Status told = option_ < tiles && focused ? Status(option_) : app.settings.status;
    c.text_center(r.cx(), y, ellipsis(told == Status::Free ? tr("todos veem você aqui", "all see you are here") : told == Status::Busy ? tr("nada aparece por cima da tela", "nothing comes over the screen") : tr("você aparece como offline", "you are seen as offline"), r.w, Font::Thin), detail(t), Font::Thin);
    y += 14;
    section(y, tr("privacidade", "privacy")), y += 12;
    const int row = option_high();
    for (int i = 0; i < int(std::size(kTaken)); ++i, y += row + kOptionsGap) {
        const Taken& one = kTaken[i];
        const bool can = !one.friends || app.account.in() || app.pretend.on(), on = can && !(app.settings.refuses & one.bit), here = focused && option_ == tiles + i;
        const Rect at = Rect{r.x, y, r.w, row}.moved(in(tiles + i), 0);
        spot(at, tiles + i);
        c.fill_round(at, surface(t, here ? 0.13f : 0.07f), app.look.tile());
        draw_mask(c, one.icon, at.x + 15, at.cy(), 1, on ? app.look.accent : detail(t));
        const int x = at.x + 29, room = at.right() - 36 - x;
        c.text(x, at.cy() - 7, ellipsis(tr(one.pt, one.en), room), can ? t.text : t.dim);
        c.text(x, at.cy() + 3, ellipsis(can ? tr(one.about_pt, one.about_en) : tr("precisa de uma conta", "it takes an account"), room, Font::Thin), detail(t), Font::Thin);
        draw_switch(app, c, at.right() - 8, at.cy(), on, switched_[i], !can);
        if (here) draw_focus(app, c, at, app.look.tile(), lit_[1]);
    }
    c.set_clip(was);
    melt_.draw(c, scroll, most - scroll);
}

// While the content is open, only clicks select a row. Hovering would close it.
void PlayerPage::point_at(App& app, const Canvas& c, const Rect& r, const std::string& key, int tool) {
    const Spots::Do point = [this, key, tool](App& app) {
        const bool same = part_ == Part::List && chosen(app).key == key && (tool < 0 || tool == tool_);
        if (same) return;
        part_ = Part::List, choose(app, key), shown_ = 0, app.mixer.sfx("nav");
        if (tool >= 0) tool_ = tool;
    };
    if (roams()) {
        app.spots.add(c, r, point);
        if (tool < 0) app.spots.right([](App& app) { Spots::press(app, Act::Edit); });
    }
    else {
        app.spots.add(c, r, nullptr, [this, point](App& app) { to_list(app), point(app), Spots::press(app, Act::Ok); });
        if (tool < 0 && !menu_->is_open() && !ask_->is_open()) app.spots.right([this, point](App& app) { to_list(app), point(app), Spots::press(app, Act::Edit); });
    }
}

static const char* const kNewFriend[7] = {"..##.....", ".####....", ".####..#.", "..##..###", ".####..#.", "######...", "######..."};

void PlayerPage::draw_tools(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const std::vector<Tool> tools = tools_of(app);
    const int n = int(tools.size());
    const bool here = chosen(app).kind == Line::Tools, pad = app.input.using_gamepad() && roams();
    for (int i = 0; i < n; ++i) {
        const Tool tool = tools[size_t(i)];
        const bool on = here && i == tool_;
        const int x = r.x + i * (r.w + kGap) / n;
        const Rect at{x, r.y, r.x + (i + 1) * (r.w + kGap) / n - kGap - x, r.h};
        point_at(app, c, at, "tools", i);
        const bool pressed = tool == pressed_ && pressed_t_ < 0.18f;
        c.fill_round(at, on || pressed ? surface(t, 0.1f, app.look.accent, pressed ? 0.45f : 0.24f) : surface(t, 0.07f), app.look.tile());
        const int hop = on && shown_ < 0.12f && !still() ? 2 : 0;
        const char* const* icon = tool == Tool::Open ? mask::people : tool == Tool::Enter ? mask::key : tool == Tool::Add ? kNewFriend : mask::at;
        const char* name = tool == Tool::Open ? tr("criar", "create") : tool == Tool::Enter ? tr("entrar", "join") : tool == Tool::Add ? tr("amigo", "friend") : tr("conta", "account");
        draw_mask(c, icon, at.cx(), at.y + 17 - hop, 2, on ? app.look.accent : detail(t));
        c.text_center(at.cx(), at.bottom() - 12, ellipsis(name, at.w - 6), on ? t.text : detail(t));
        if (pad) draw_key(app, c, button_of(tool), at.x + 3, at.y + 3);
        if (on && lit_[1] > 0.02f) draw_focus(app, c, at, app.look.tile(), lit_[1]);
    }
}

void PlayerPage::draw_header(App& app, Canvas& c, const Line& l, const Rect& r) {
    const std::string count = std::to_string(l.count);
    const Color ink = detail(app.theme());
    c.text(r.x + 3, r.y, l.title, ink, Font::Thin);
    const int from = r.x + 9 + Canvas::text_width(l.title, Font::Thin), to = r.right() - 9 - Canvas::text_width(count, Font::Thin);
    c.fill({from, r.y + 2, std::max(0, to - from), 1}, see_through(ink, 0.25f));
    c.text(to + 6, r.y, count, ink, Font::Thin);
}

void PlayerPage::draw_add(App& app, Canvas& c, const Line& l, const Rect& r) {
    const Theme& t = app.theme();
    const Tool tool = tools_of(app).front();
    const bool on = chosen(app).kind == Line::Tools, pressed = tool == pressed_ && pressed_t_ < 0.18f, pad = app.input.using_gamepad() && roams();
    const int key = pad ? key_width(app, button_of(tool)) + 4 : 0;
    const Rect at{r.right() - 25 - key, r.y, 25 + key, r.h};
    draw_header(app, c, l, {r.x, r.cy() - 2, at.x - 4 - r.x, 5});
    point_at(app, c, at, "tools", 0);
    c.fill_round(at, on || pressed ? surface(t, 0.1f, app.look.accent, pressed ? 0.45f : 0.24f) : surface(t, 0.12f), std::min(app.look.tile(), 5));
    if (pad) draw_key(app, c, button_of(tool), at.x + 4, at.cy() - 6);
    c.mask(tool == Tool::Add ? kNewFriend : mask::at, 7, at.right() - 17, at.cy() - 3, app.look.accent);
    if (on && lit_[1] > 0.02f) draw_focus(app, c, at, std::min(app.look.tile(), 5), lit_[1]);
}

void PlayerPage::draw_list(App& app, Canvas& c, const Rect& r) {
    const std::vector<Line> all = lines(app);
    const int n = int(all.size()), most = std::max(0, tops(all).back() - r.h);
    if (!n && r.h > 90) return draw_nothing(app, c, r, tr("nada novo", "nothing new"), tr("os avisos chegam aqui", "the news come here"));
    if (n == 1 && all.front().kind == Line::Tools && r.h > 90) draw_nothing(app, c, r, tr("jogue junto", "play together"), app.account.in() || app.pretend.on() ? tr("chame um amigo", "bring a friend") : (tr("você entra como ", "you go by ") + app.guest).c_str());
    if (!n) return;
    const std::vector<int> top = tops(all);
    const int at = std::min(at_[place_], n - 1);
    high_ = r.h;
    const int scroll = std::min(int(std::lround(scroll_)), most);
    const Rect before = c.clip(), seen = r.grown(3);
    roll_.area(app, c, seen, 1, float(most), scroll_);
    melt_.keep(c, seen);
    c.set_clip(intersect(before, seen));
    auto row_of = [&](int i) {
        const auto it = rows_.find(all[size_t(i)].key);
        return it == rows_.end() ? Row{float(top[size_t(i)]), float(high_of(all[size_t(i)])), 9} : it->second;
    };
    auto place_of = [&](int i) { return int(std::lround(row_of(i).y)); };
    auto tall_of = [&](int i) { return int(std::lround(row_of(i).h)); };
    int shown = 0;
    for (int i = 0; i < n; ++i) {
        const int high = tall_of(i), y = r.y - scroll + place_of(i);
        if (all[size_t(i)].kind == Line::Tools) {
            if (!all[size_t(i)].title.empty()) draw_add(app, c, all[size_t(i)], {r.x, y, r.w, high});
            continue;
        }
        if (!all[size_t(i)].title.empty()) draw_header(app, c, all[size_t(i)], {r.x, y - 10, r.w, 5});
        if (all[size_t(i)].kind == Line::All) {
            int last = i;
            while (last + 1 < n && all[size_t(last + 1)].member()) ++last;
            const int end = place_of(last) + tall_of(last) + 3;
            const float in = ease_back(std::clamp(since_ / 0.3f, 0.f, 1.f), app.look.bounce);
            c.fill_round({r.x + int(std::lround((1 - in) * float(way_ * (r.w + 12)))), y - 3 + (way_ ? 0 : int(std::lround((1 - in) * 46))), r.w, end - place_of(i) + 3}, surface(app.theme(), 0.07f), app.look.tile());
        }
        if (y + high < seen.y || y > seen.bottom()) continue;
        const float k = ease_back(std::clamp((since_ - 0.045f * float(shown)) / 0.3f, 0.f, 1.f), app.look.bounce);
        int dx = int(std::lround((1 - k) * float(way_ * (r.w + 12)))), dy = way_ ? 0 : int(std::lround((1 - k) * 46));
        if (gone_ >= 0) {
            const float g = std::clamp((gone_ - 0.05f * float(shown)) / kGone, 0.f, 1.f);
            dx += int(std::lround(g * g * float(r.w + 16)));
        }
        if (i == at) row_at_ = {r.x, y, r.w, high};
        const Row row = row_of(i);
        if (row.in < 0.35f) dx -= int(std::lround((1 - ease_back(row.in / 0.35f, app.look.bounce)) * 40));
        ++shown;
        if (gone_ < 0 && !all[size_t(i)].still()) point_at(app, c, {r.x + dx, y + dy, r.w, high}, all[size_t(i)].key, -1);
        draw_line(app, c, all[size_t(i)], {r.x + dx, y + dy, r.w, high}, i == at);
        if (const Friend* f = all[size_t(i)].who ? all[size_t(i)].who : all[size_t(i)].letter && all[size_t(i)].letter->from ? &*all[size_t(i)].letter->from : nullptr; f && row.in < 0.9f && !still()) {
            const Color colors[] = {all[size_t(i)].kind == Line::Of ? player_color(f->seat) : brand::orange, brand::cream};
            draw_sparks(c, r.x + 19 + dx, y + high / 2, row.in - 0.12f, 14, 24, colors, 2);
        }
    }
    // Fainter while its conversation or its page has the focus.
    const float lit = std::max(lit_[1], kOpened * lit_[2]);
    if (gone_ < 0 && lit > 0.02f && all[size_t(at)].kind != Line::Tools) {
        const int in = all[size_t(at)].kind == Line::All || all[size_t(at)].member() ? 3 : 0;
        draw_focus(app, c, {r.x + in, r.y - scroll + int(std::lround(lit_y_)), r.w - 2 * in, int(std::lround(lit_h_))}, std::max(2, app.look.tile() - (in ? 2 : 0)), lit * std::clamp((since_ - 0.12f) / 0.2f, still() ? 1.f : 0.f, 1.f));
    }
    c.set_clip(before);
    melt_.draw(c, scroll, most - scroll);
}

// Shows the game a friend is playing, using its image if we also have the game. Returns the width.
int PlayerPage::draw_game(App& app, Canvas& c, const std::string& name, int right, int cy, int size) {
    if (name.empty()) return 0;
    if (games_of_ != app.art.arrived() + app.library.changes()) games_.clear(), games_of_ = app.art.arrived() + app.library.changes();
    const Rect at{right - size, cy - size / 2, size, size};
    const auto [it, fresh] = games_.try_emplace({name, size});
    if (fresh) {
        const std::string key = search_key(name);
        const std::vector<Game>& all = app.library.games();
        const auto game = std::find_if(all.begin(), all.end(), [&](const Game& g) { return search_key(g.name) == key; });
        if (game != all.end()) it->second = game_picture(app, int(game - all.begin()), "", size, size, app.art.worn(ArtPlace::Library, game->path), app.art.crop(ArtPlace::Library, game->path));
    }
    if (!it->second.empty()) c.picture(it->second, at, 3, 1, 0, 0);
    else c.fill_round(at, see_through(app.theme().text, 0.1f), 3), draw_mask(c, mask::pad, at.cx(), at.cy(), size > 60 ? 4 : size > 40 ? 2 : 1, detail(app.theme()));
    return size + 6;
}

void PlayerPage::draw_line(App& app, Canvas& c, const Line& l, const Rect& r, bool chosen) {
    const Theme& t = app.theme();
    const int x = r.x + 40, room = r.right() - 8 - x;
    auto small = [&](int seat, int cy, const Image* own, const Avatar& avatar, Status status) {
        c.fill_round({r.x + 6, r.cy() - 5, 2, 11}, player_color(seat), 1);
        if (own && !own->empty()) c.picture(cover_fit(*own, 17, 17), {r.x + 13, cy - 8, 17, 17}, 4, 1, 0, 0);
        else draw_head(c, r.x + 21, cy, avatar);
        if (status != Status::Free) c.fill_round({r.x + 26, cy + 3, 6, 6}, t.panel, 3), c.fill_round({r.x + 27, cy + 4, 4, 4}, status_color(app, status), 2);
    };
    if (l.kind == Line::Me) {
        const Profile* me = app.profiles.active();
        const Game* game = app.shown_game();
        small(app.party.mine, r.cy(), me ? &profile_picture(*me) : nullptr, me ? me->avatar : Avatar{}, app.settings.status);
        const int right = r.right() - 8 - (game ? draw_game(app, c, game->name, r.right() - 8, r.cy(), 15) : 0);
        const char* you = tr("você", "you");
        const std::string name = ellipsis(app.settings.player, right - x - Canvas::text_width(you, Font::Thin) - 6 - (app.leads() ? tag_width(kHost) + 6 : 0));
        c.text(x, r.cy() - 2, name, t.text);
        int beside = x + Canvas::text_width(name) + 6;
        if (app.leads()) beside += draw_tag(c, beside, r.cy() - 4, kHost, brand::orange) + 5;
        return c.text(beside, r.cy() - 2, you, detail(t), Font::Thin);
    }
    if (l.kind == Line::Of) {
        const Friend& f = *l.who;
        const Color color = player_color(f.seat);
        const float k = std::clamp(float(r.h - kMember) / float(kMemberOpen - kMember), 0.f, 1.f);
        if (k > 0.05f) c.fill_round({r.x + 3, r.y, r.w - 6, r.h}, surface(t, 0.1f, color, 0.3f * k), std::max(2, app.look.tile() - 2));
        const auto talk = talks_.find(l.key);
        const float said = talk == talks_.end() ? 9.f : talk->second;
        int lift = still() ? 0 : int(std::lround(0.5f + 0.5f * std::sin(float(app.time) * 2.4f + float(f.seat) * 1.9f)));
        if (said < 0.6f && !still()) lift = int(std::lround(std::fabs(std::sin(said * 10.5f)) * 5 * (1 - said / 0.6f)));
        const bool open = k > 0.5f;
        const int size = open ? 19 + 2 * int(std::lround((k - 0.5f) * 8)) : 15, cy = r.cy() - lift;
        if (open) draw_friend(app, c, r.x + 21, cy, size, f, true);
        else {
            small(f.seat, cy, app.picture_of(f), f.avatar, f.status);
        }
        if (said < 1.8f) {
            const float in = still() ? 1.f : ease_back(std::min(1.f, said / 0.18f), app.look.bounce) * std::clamp((1.8f - said) / 0.15f, 0.f, 1.f);
            const int w = int(std::lround(15 * in)), h = int(std::lround(9 * in)), bx = r.x + 21 + size / 2 - 2, by = cy - size / 2 + 4;
            if (w > 3) c.fill_round({bx, by - h, w, h}, brand::cream, 3);
            if (in > 0.8f)
                for (int i = 0; i < 3; ++i) c.fill({bx + 3 + i * 4, by - 6 - (int(said * 7) % 4 == i ? 1 : 0), 2, 2}, color);
        }
        const int right = r.right() - (open ? 7 : 8) - draw_game(app, c, f.playing, r.right() - (open ? 7 : 8), r.cy(), open ? 25 : 15);
        const bool under = open && !f.playing.empty();
        const bool leads = f.id == app.party.leader;
        const int waiting = app.party.unread(l.key), tag = (leads ? tag_width(kHost) + 6 : 0) + (waiting ? 19 : 0);
        const int all = std::max(0, right - x - tag), name = std::min(Canvas::text_width(f.name), f.playing.empty() || under || (games_.count({f.playing, 15}) && !games_[{f.playing, 15}].empty()) ? all : all * 3 / 5), from = under ? x : x + name + tag + 8;
        const std::string whose = ellipsis(f.name, name);
        c.text(x, under ? r.cy() - 7 : r.cy() - 2, whose, t.text);
        int beside = x + Canvas::text_width(whose) + 6;
        if (leads) beside += draw_tag(c, beside, r.cy() - (under ? 9 : 4), kHost, brand::orange) + 5;
        draw_waiting(app, c, beside, r.cy() - (under ? 5 : 0), waiting, talk == talks_.end() ? 9.f : talk->second);
        const auto game = games_.find({f.playing, 15});
        if (!f.playing.empty() && (under || game == games_.end() || game->second.empty())) c.text(from, under ? r.cy() + 4 : r.cy() - 2, ellipsis(f.playing, std::max(0, right - from), Font::Thin), detail(t), Font::Thin);
        return;
    }
    if (l.kind == Line::Leave) {
        const Color ink = chosen ? notice_color(NoticeKind::Alert) : detail(t);
        if (chosen) c.fill_round({r.x + 3, r.y, r.w - 6, r.h}, surface(t, 0.1f, notice_color(NoticeKind::Alert), 0.2f), std::max(2, app.look.tile() - 2));
        c.mask(kOut, 7, r.x + 15, r.cy() - 3, ink);
        return c.text(x, r.cy() - 2, tr("sair da party", "leave the party"), chosen ? t.text : ink);
    }
    if (l.kind == Line::Friend) {
        const Friend& f = *l.who;
        c.fill_round(r, surface(t, (f.here ? 0.07f : 0.03f) + (chosen ? 0.06f : 0.f)), app.look.tile());
        draw_friend(app, c, r.x + 19, r.cy(), 25, f, f.here);
        const int waiting = app.party.unread(l.key), wide = room - (waiting ? 19 : 0) - draw_game(app, c, f.playing, r.right() - 6, r.cy(), 21);
        const bool called = app.called(f);  // They were invited, but haven't joined yet.
        const int line = r.cy() - (f.playing.empty() && !called ? 2 : 7);
        const std::string whose = ellipsis(f.name, wide);
        c.text(x, line, whose, f.here ? t.text : t.dim);
        draw_waiting(app, c, x + Canvas::text_width(whose) + 6, line + 2, waiting, waited_t_);
        if (called) c.text(x, r.cy() + 3, std::string(tr("chamado", "called")) + std::string(size_t(still() ? 3 : 1 + int(app.time * 2.5) % 3), '.'), app.look.accent, Font::Thin);
        else if (!f.playing.empty()) c.text(x, r.cy() + 3, ellipsis(f.playing, wide, Font::Thin), detail(t), Font::Thin);
        return;
    }
    if (l.kind == Line::Call || l.kind == Line::Ask) {
        const Friend& f = l.who ? *l.who : *l.letter->from;
        c.fill_round(r, surface(t, 0.05f, brand::orange, chosen ? 0.3f : 0.2f), app.look.tile());
        draw_friend(app, c, r.x + 19, r.cy(), 25, f, false);
        c.text(x, r.cy() - 7, ellipsis(f.name, room), t.text);
        return c.text(x, r.cy() + 3, ellipsis(l.kind == Line::Ask ? tr("quer ser seu amigo", "wants to be friends") : tr("chamou você pra party", "calls you to the party"), room, Font::Thin), detail(t), Font::Thin);
    }
    if (l.kind == Line::Letter) {
        const Notice& n = *l.letter;
        c.fill_round(r, surface(t, (n.read ? 0.03f : 0.07f) + (chosen ? 0.06f : 0.f)), app.look.tile());
        if (n.from) draw_friend(app, c, r.x + 19, r.cy(), 25, *n.from, false);
        else draw_envelope(c, r.x + 12, r.cy() - 5 + (n.read ? 2 : 0), notice_color(n.kind), n.read);
        if (!n.read && n.from) draw_news_dot(app, c, r.x + 28, r.y + 2);
        c.text(x, r.cy() - 7, ellipsis(n.title, room), n.read ? detail(t) : t.text);
        return c.text(x, r.cy() + 3, ellipsis(n.text, room, Font::Thin), n.read ? t.dim : detail(t), Font::Thin);
    }
    if (chosen) c.fill_round({r.x + 3, r.y, r.w - 6, r.h}, surface(t, 0.1f, app.look.accent, 0.24f), std::max(2, app.look.tile() - 2));
    if (l.kind == Line::All) {
        const PartyLink& link = app.party_link;
        const bool there = !link.on() || link.state() == PartyLink::State::On;
        if (there) draw_mask(c, mask::people, r.x + 19, r.cy(), 2, chosen ? app.look.accent : detail(t));
        else draw_loading(app, c, r.x + 19, r.cy(), 6);
        if (there) draw_waiting(app, c, x + Canvas::text_width("party") + 8, r.cy() - 5, app.party.unread(""), waited_t_);
        static const char* const kInto[7] = {"#...", "##..", ".##.", "..##", ".##.", "##..", "#..."};
        const int nudge = chosen && !still() && int(app.time * 2.4) % 2 ? 1 : 0, into = r.right() - 13, top = r.cy() - (there ? 7 : 2);
        const Color way = chosen ? app.look.accent : detail(t);
        if (there) c.mask(kInto, 7, into + nudge, r.cy() - 3, way);
        const int edge = into - 8;
        for (int seat = 0; seat < Party::kMost; ++seat) {
            const bool taken = seat == app.party.mine || std::any_of(app.party.friends().begin(), app.party.friends().end(), [&](const Friend& f) { return f.seat == seat; });
            draw_seat(c, edge - (Party::kMost - seat) * 11 + 2, top - 2, 9, seat, taken, see_through(t.text, 0.14f), t.dim);
        }
        if (there) {
            const PartySetup& set = app.party.setup;
            c.text(x, r.cy() + 4, ellipsis(std::string(mode_name(set.mode)) + (set.game.empty() ? "" : " // " + set.game), edge - x, Font::Thin), detail(t), Font::Thin);
        }
        return c.text(x, top, ellipsis(there ? "party" : link.code().empty() ? tr("abrindo...", "opening...") : tr("reconectando...", "reconnecting..."), room), there ? t.text : detail(t));
    }
}

void PlayerPage::draw_page(App& app, Canvas& c, const Rect& r) {
    const Friend& f = *chosen(app).who;
    const Rect cover = page_->draw(app, c, r, f);
    if (f.playing.empty()) return;
    const int text = std::min(Canvas::text_width(f.playing, Font::Thin), cover.w / 2 - 30);
    const Rect chip{cover.right() - 4 - text - 32, f.tags.empty() ? cover.bottom() - 4 - 21 : cover.y + 4, text + 32, 21};
    draw_panel(app, c, chip, true, std::min(app.look.tile(), 6));
    draw_game(app, c, f.playing, chip.x + 18, chip.cy(), 15);
    c.text(chip.x + 24, chip.cy() - 2, ellipsis(f.playing, text, Font::Thin), app.theme().text, Font::Thin);
}

void PlayerPage::draw_title(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect in{r.x + 12, r.y, r.w - 24, r.h};
    int x = in.x;
    if (in.w >= 260) c.text(x, r.y + 11, "party", t.text, Font::Big), x += Canvas::text_width("party", Font::Big) + 14;
    const struct {
        const char* const* icon;
        const char* name;
    } tabs[] = {{mask::chat, "chat"}, {mask::sliders, tr("ajustes", "setup")}};
    // The tabs are only here, always in the same place.
    const bool slim = in.w < 180;
    const int icon = slim ? 0 : 14;
    int from[2], wide[2];
    for (int i = 0; i < 2; ++i) {
        const bool on = setup_ == bool(i);
        const int w = 18 + icon + Canvas::text_width(tabs[i].name);
        const Rect at{x, r.y + 6, w, 19};
        const bool under = app.spots.add(c, {at.x - 2, r.y, w + 4, kHead}, nullptr, [this, on](App& app) { on ? void() : turn_tab(app); });
        if (on || under) c.fill_round(at, see_through(t.text, on ? 0.1f : 0.06f), app.look.key() + 1);
        if (icon) c.mask(tabs[i].icon, 7, at.x + 9, at.cy() - 3, on ? app.look.accent : detail(t));
        c.text(at.x + 9 + icon, at.cy() - 2, tabs[i].name, on ? t.text : detail(t));
        if (!i && !on && app.party.unread("")) draw_news_dot(app, c, icon ? at.x + 15 : at.right() - 6, at.y + 2);
        from[i] = at.x, wide[i] = w, x = at.right() + 4;
    }
    // A finger touches the tabs.
    if (!app.input.touching()) {
        const float pressed = app.input.since(Act::NextPage);
        x += (app.input.using_gamepad() ? draw_key(app, c, Act::NextPage, x + 2, r.y + 9) : draw_prompt(app, c, kTabKey, x + 2, r.y + 9, pressed < 0.14f)) + 6;
    }
    c.fill({r.x + 8, r.y + kHead, r.w - 16, 1}, mix(t.panel, t.text, 0.12f));
    auto between = [&](int a, int b) { return int(std::lround(float(a) + float(b - a) * tab_x_)); };
    c.fill({between(from[0], from[1]), r.y + kHead - 1, between(wide[0], wide[1]), 2}, app.look.accent);
}

void PlayerPage::draw_chat(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect in{r.x + 12, r.y, r.w - 24, r.h};
    const std::string whom = with(app);
    const Friend* f = whom.empty() ? nullptr : app.person(whom);
    if (f) draw_friend(app, c, in.x + 11, r.y + 15, 23, *f, f->here || chosen(app).kind == Line::Of);
    if (!f) draw_title(app, c, r);
    else {
        const std::string whose = ellipsis(f->name, in.w - 90, Font::Big);
        const bool opens = app.friends.find(f->address);
        const bool under = opens && app.spots.add(c, {in.x, r.y + 3, 34 + Canvas::text_width(whose, Font::Big), kHead - 5}, nullptr, [this](App& app) { to_page(app); });
        c.text(in.x + 31, r.y + 11, whose, under ? app.look.accent : t.text, Font::Big);
        if (!f->playing.empty()) {
            const int to = in.right() - draw_game(app, c, f->playing, in.right(), r.y + 16, 21), from = in.x + 31 + Canvas::text_width(whose, Font::Big) + 14;
            const std::string game = ellipsis(f->playing, std::max(0, to - from), Font::Thin);
            c.text(to - Canvas::text_width(game, Font::Thin), r.y + 14, game, detail(t), Font::Thin);
        }
        c.fill({r.x + 8, r.y + kHead, r.w - 16, 1}, mix(t.panel, t.text, 0.12f));
    }
    const bool writes = typing_ == Typing::Words, keys = writes && entry_->on_screen(app);
    const float up = keys ? ease_out(std::min(1.f, typing_t_ / 0.18f)) : 0.f;
    std::vector<std::string> words = writes && !keys ? wrap(entry_->text, in.w - 48, Font::Cased) : std::vector<std::string>{};
    if (words.size() > 3) words.erase(words.begin(), words.end() - 3);
    const int high = kField + kWritten * std::max(0, int(words.size()) - 1), foot = high + 14 + int(std::lround(up * 140));
    draw_said(app, c, {in.x, r.y + kHead + 1, in.w, r.h - kHead - 1 - foot});
    const Rect field{in.x, r.bottom() - foot + 6, in.w, high};
    if (keys) return entry_->draw(app, c, {in.x, field.y - 18, in.w, r.bottom() - 6 - field.y + 18}, "", tr("mensagem", "message"), typing_t_);
    if (quick_ >= 0) return draw_quick(app, c, field);
    app.spots.add(c, field, nullptr, [this](App& app) {
        if (typing_ == Typing::No) part_ = Part::Body, write(), app.mixer.sfx("open");
    });
    const int round = app.look.tile();
    const Color inside = mix(t.panel, t.text, 0.1f);
    c.fill_round(field, mix(t.panel, t.text, 0.26f), round), c.fill_round(field.grown(-1), inside, std::max(0, round - 1));
    const int x = field.x + 11, y = field.y + (kField - 7) / 2;
    const bool any = writes && entry_->text.find_first_not_of(' ') != std::string::npos;
    if (!writes || entry_->text.empty()) c.text(x + (writes ? 4 : 0), y, ellipsis(f ? tr("mensagem para ", "message to ") + f->name : std::string(tr("mensagem para a party", "message to the party")), in.w - 50, Font::Cased), mix(t.dim, t.text, 0.15f), Font::Cased);
    if (writes) {
        draw_written(app, c, x, y, kWritten, words, *entry_, t.text, inside);
        if (const int left = kPartySaid - letters(entry_->text); left <= 40) c.text(field.right() - 12 - Canvas::text_width(std::to_string(left), Font::Thin), field.y - 8, std::to_string(left), left <= 10 ? rgb(0xf0506e) : t.dim, Font::Thin);
    }
    if (any || !writes) {
        const int key = key_width(app, Act::Ok);
        draw_key(app, c, Act::Ok, field.right() - 6 - key, field.y + (kField - 13) / 2 + (high - kField));
    }
    if (lit_[2] > 0.02f && !song_) draw_focus(app, c, field, round, lit_[2]);
}

void PlayerPage::draw_quick(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Rect was = c.clip();
    c.set_clip(intersect(was, r.grown(3)));
    int x = r.x - int(std::lround(quick_x_));
    const int own = !mine_.empty();
    for (int i = 0; i < int(quick_words().size()) + own; ++i) {
        const std::string word = i < own ? tr("minha música", "my song") : quick_words()[size_t(i - own)];
        const Rect chip{x, r.y, Canvas::text_width(word, Font::Cased) + 18, r.h};
        app.spots.pick(c, chip, quick_, i);
        c.fill_round(chip, see_through(t.text, i == quick_ ? 0.16f : 0.08f), app.look.key());
        c.text(chip.x + 9, chip.cy() - 3, word, i == quick_ ? t.text : detail(t), Font::Cased);
        if (i == quick_) {
            draw_focus(app, c, chip, app.look.key());
            const float left = float(chip.x) + quick_x_ - float(r.x);
            quick_to_ = std::clamp(quick_to_, left + float(chip.w - r.w), left);
        }
        x = chip.right() + 5;
    }
    c.set_clip(was);
}

// Chat messages, newest at the bottom. The avatar is only shown on the first of several messages by
// the same person.
void PlayerPage::draw_said(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    std::vector<const Said*> all;
    for (const Said& s : app.party.chat())
        if (s.with == with_) all.push_back(&s);
    songs_.clear();
    if (all.empty()) return most_ = 0, c.text_center(r.cx(), r.cy() - 2, with_.empty() && app.party.friends().empty() ? tr("esperando alguém entrar...", "waiting for somebody...") : tr("diga oi!", "say hi!"), t.dim);
    if (r.h < 12) return;
    constexpr int kCat = 32;
    seen_ = r.h;
    app.spots.roll(c, r, [this](float steps) { back_to_ = std::clamp(back_to_ + steps * 40, 0.f, float(most_)); }, 40);
    const int widest = std::max(40, (r.w - kCat) * 3 / 4);
    const Rect before = c.clip();
    chat_melt_.keep(c, r);
    c.set_clip(intersect(before, r));
    const float come = still() ? 1.f : ease_out(std::min(1.f, said_t_ / 0.2f));
    int y = r.bottom() - 4 + int(std::lround(back_)), high = 8;
    for (size_t i = all.size(); i-- > 0;) {
        const Said& s = *all[i];
        const bool first = i == 0 || all[i - 1]->news || all[i - 1]->mine != s.mine || all[i - 1]->who.id != s.who.id;
        const std::vector<std::string> words = s.news ? std::vector<std::string>{} : s.words.empty() && !s.song.empty() ? std::vector<std::string>{} : wrap(s.words, widest - 14, Font::Cased);
        const bool sings = !s.news && !s.song.empty();
        const int box = s.news ? 5 : sings ? (words.empty() ? kSongRim : int(words.size()) * kWritten + 10) + kSong + kSongRim : int(words.size()) * kWritten + 6, name = first && !s.mine && !s.news && with_.empty() ? 10 : 0, tall = box + name + (first || s.news ? 9 : sings || !all[i - 1]->song.empty() ? 5 : 3);
        if (sings) songs_.push_back({s.id, high, high + box});
        high += tall;
        const int top = y - box;
        y -= tall;
        if (top > r.bottom() || top + box < r.y - name) continue;
        const int rise = i + 1 == all.size() ? int(std::lround((1 - come) * 8)) : 0;
        if (s.news) {
            c.text_center(r.cx(), top + rise, ellipsis(s.who.name + " " + s.text, r.w, Font::Thin), t.dim, Font::Thin);
            continue;
        }
        int w = 0;
        for (const std::string& line : words) w = std::max(w, Canvas::text_width(line, Font::Cased));
        if (sings) w = std::max(w, std::min(kSongWide, r.w - kCat) - 14);
        const Color color = s.mine ? app.look.accent : player_color(s.who.seat);
        const Rect bubble{s.mine ? r.right() - w - 14 : r.x + kCat, top + rise, w + 14, box};
        c.fill_round(bubble, see_through(mix(t.panel, color, s.mine ? 0.34f : 0.24f), 0.94f), app.look.tile());
        for (size_t k = 0; k < words.size(); ++k) c.text(bubble.x + (sings ? 9 : 7), bubble.y + (sings ? 7 : 5) + int(k) * kWritten, words[k], t.text, Font::Cased);
        if (sings) draw_song(app, c, {bubble.x + kSongRim, bubble.bottom() - kSongRim - kSong, bubble.w - 2 * kSongRim, kSong}, s);
        if (first && !s.mine) draw_friend(app, c, r.x + 12, bubble.y + (name ? 3 : 7), 25, s.who, false);
        if (name) {
            c.text(bubble.x + 1, bubble.y - 9, s.who.name, mix(color, t.text, 0.35f));
            c.text(bubble.x + 7 + Canvas::text_width(s.who.name), bubble.y - 9, s.hour, t.dim, Font::Thin);
        }
    }
    most_ = std::max(0, high - r.h);
    c.set_clip(before);
    chat_melt_.draw(c, most_ - int(std::lround(back_)), int(std::lround(back_)));
}

// A song sent in a conversation: play, the song in small, and copy.
void PlayerPage::draw_song(App& app, Canvas& c, const Rect& r, const Said& s) {
    const Theme& t = app.theme();
    const bool plays = plays_ == s.id;
    const int round = std::max(0, app.look.tile() - kSongRim + 1);
    c.fill_round(r, see_through(mix(t.panel, t.back, 0.5f), 0.8f), round);
    const unsigned id = s.id;
    const bool over = app.spots.add(c, r, nullptr, [this, id](App& app) {
        if (const Said* one = song_of(app, id)) toggle_song(app, *one);
    });
    const int edge = r.w < 160 ? 5 : 9;
    const Rect play{r.x + edge, r.cy() - 11, 22, 22}, copy{r.right() - 18 - edge / 2, r.cy() - 9, 18, 18};
    c.fill_round(play, plays || over ? app.look.accent : mix(t.panel_light, t.text, 0.12f), app.look.round(11));
    c.mask(plays ? mask::stop : mask::play, 7, play.x + 8 + (plays ? 0 : 1), play.y + 8, plays || over ? brand::ink : t.text);
    draw_tune_small(c, {play.right() + edge, r.y + 8, copy.x - edge / 2 - play.right() - edge, r.h - 16}, s.song, plays ? int(played_) : -1, t.text);
    const bool copies = app.spots.add(c, copy, nullptr, [this, id](App& app) {
        if (const Said* one = song_of(app, id)) copy_song(app, *one);
    });
    if (copies) c.fill_round(copy, see_through(t.text, 0.14f), app.look.key());
    c.mask(mask::copy, 7, copy.x + 5, copy.y + 6, copies ? t.text : t.dim);
    if (song_ == s.id) draw_focus(app, c, r, round);
}

void PlayerPage::draw_letter(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const std::vector<Line> all = lines(app);
    if (all.empty() || gone_ >= 0) return;
    const Notice& n = *all[size_t(std::min(at_[Letters], int(all.size()) - 1))].letter;
    const float in = ease_out(std::min(1.f, shown_ / 0.2f));
    const int room = r.w - 48, dy = int(std::lround((1 - in) * 8));
    const std::vector<std::string> title = wrap(upper(n.title), room, Font::Big), words = wrap(upper(n.text), room);
    const int high = 46 + 14 + int(title.size()) * 14 + 6 + int(words.size()) * 10;
    int y = std::max(r.y + 12, r.cy() - high / 2 - 8) + dy;
    if (n.from) draw_friend(app, c, r.cx(), y + 23, 45, *n.from, false);
    else if (n.won) draw_badge(app, c, {r.cx() - 19, y + 4, 38, 38}, *n.won);
    else draw_notice_sign(app, c, {r.cx() - 19, y + 4, 38, 38}, n.kind);
    y += 46 + 14;
    for (const std::string& line : title) c.text_center(r.cx(), y, line, see_through(t.text, in), Font::Big), y += 14;
    y += 6;
    for (const std::string& line : words) c.text_center(r.cx(), y, line, see_through(detail(t), in)), y += 10;
    if (const std::string when = age(app.time - n.at); !when.empty()) c.text_center(r.cx(), y + 8, when, t.dim, Font::Thin);
}

void PlayerPage::draw_setup(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    if (lobby_->picking() || lobby_->making()) {
        c.text(r.x + 12, r.y + 11, ellipsis(lobby_->picking() ? tr("jogo da party", "game of the party") : tr("nova party", "new party"), r.w - 24, Font::Big), t.text, Font::Big);
        c.fill({r.x + 8, r.y + kHead, r.w - 16, 1}, mix(t.panel, t.text, 0.12f));
    } else draw_title(app, c, r);
    lobby_->draw(app, c, {r.x, r.y + kHead + 1, r.w, r.h - kHead - 1}, part_ == Part::Body ? lit_[2] : 0);
}

void PlayerPage::draw_nothing(App& app, Canvas& c, const Rect& r, const char* title, const char* about) {
    const Theme& t = app.theme();
    const Sheet& cat = app.guide;
    const int rest = std::max(1, cat.count() / 2), y = r.cy() - (cat.h + 34) / 2;
    c.frame(cat, still() ? 0 : int(app.time * 12.5) % rest, r.cx() - cat.w / 2, y);
    c.text_center(r.cx(), y + cat.h + 10, title, t.text, Font::Big);
    c.text_center(r.cx(), y + cat.h + 27, ellipsis(about, r.w - 16), detail(t));
}

}  // namespace catui
