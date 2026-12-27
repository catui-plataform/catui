#include "ui/pretend.hpp"

#include <algorithm>
#include <utility>

#include "ui/app.hpp"
#include "ui/page_share.hpp"

namespace catui {

static Friend made_up(int n, bool here) {
    Friend f = made_up_friend(n);
    f.handle = f.id, f.address = kMadeUp + f.id, f.id = f.address, f.here = here;
    if (n == 0) f.tags = {"founder", "tester", "night"};
    if (n == 1) f.tags = {"tester", "party"};
    if (n == 2) f.tags = {"night", "party", "hours"};
    if (n == 3) f.tags = {"dev"};
    return f;
}

Friend* Pretend::find(const std::string& address) {
    for (std::vector<Friend>* all : {&friends_, &asks_})
        for (Friend& f : *all)
            if (f.address == address) return &f;
    return nullptr;
}

void Pretend::later(App& app, double seconds, std::function<void()> run) { due_.push_back({app.time + seconds, std::move(run)}); }
void Pretend::show(App& app) { app.friends.make_up(friends_, asks_); }

// Different pages, made with the games of the library. The last one never arranged theirs.
void Pretend::dress(App& app, Friend& f, int n) {
    struct Block {
        Tile::Kind kind;
        Cells at;
        Detail detail = Detail::Off;
        const char *pt = "", *en = "";
    };
    struct Design {
        const char *pt, *en, *color;
        int banner;
        std::vector<Block> blocks;
        const char* song = "";
    };
    using enum Tile::Kind;
    static const Design designs[] = {
        {"só mais uma fase e eu durmo", "one more level and i sleep", "pink", 5,
         {{Game, {0, 0, 2, 3}, Detail::Detailed}, {Words, {2, 0, 3, 1}, {}, "meus favoritos de sempre", "my all time favorites"}, {Game, {2, 1, 2, 2}}, {Game, {4, 1, 1, 1}}, {Game, {4, 2, 1, 1}},
          {Media, {5, 0, 3, 2}}, {Game, {8, 0, 1, 1}}, {Game, {8, 1, 1, 1}}, {Game, {5, 2, 2, 1}, Detail::Detailed}, {Game, {7, 2, 2, 1}}},
         "catui-Nxm5SJSoYzcpEqQIQxiUsYhDGMYhCe+e+e+e+e+e+e+XZE"},
        {"zerando tudo que tem gato", "finishing every game with a cat", "blue", 2,
         {{Media, {0, 0, 3, 3}}, {Divider, {3, 0, 6, 1}}, {Game, {3, 1, 2, 2}, Detail::Detailed}, {Game, {5, 1, 2, 2}, Detail::Detailed}, {Game, {7, 1, 2, 2}, Detail::Detailed}},
         "catui-Jpj2La9qmvaxaUIECxY0aMGCOro6ujq6OrgI"},
        {"", "", "", 4, {{Game, {0, 0, 1, 1}}, {Game, {1, 0, 1, 1}}, {Game, {2, 0, 1, 1}}, {Game, {0, 1, 3, 2}, Detail::Detailed}, {Words, {4, 1, 4, 1}, {}, "aceito desafio no bomberman", "challenge me at bomberman"}}},
        {"jogo de noite, me chama", "i play at night, call me", "purple", 0,
         {{Game, {0, 0, 2, 2}}, {Game, {2, 0, 2, 2}}, {Game, {4, 0, 2, 2}}, {Media, {6, 0, 3, 2}}, {Words, {0, 2, 6, 1}, {}, "procurando gente pra party todo sábado", "looking for a party every saturday"}, {Game, {6, 2, 1, 1}}, {Game, {7, 2, 2, 1}}},
         "catui-L9n81isoWvbYxveIFDBAsWMGMQ8PRxDw9ZhVA"},
    };
    if (n >= int(std::size(designs))) return void(f.banner = 6);
    const Design& design = designs[n];
    SharedPage page;
    page.phrase = tr(design.pt, design.en), page.color = design.color, page.song = Tune::from(design.song), f.banner = design.banner;
    std::vector<int> games;
    for (int i = 0; i < int(app.library.games().size()); ++i)
        if (!app.library.games()[size_t(i)].art.empty()) games.push_back(i);
    size_t turn = size_t(n) * 7;
    for (const Block& b : design.blocks) {
        Tile t;
        t.kind = b.kind, t.at = b.at, t.detail = b.detail, t.words = tr(b.pt, b.en);
        if ((t.is_game() || t.is_media()) && !games.empty()) {
            const int game = games[turn++ * 5 % games.size()];
            const catui::Game& g = app.library.games()[size_t(game)];
            if (t.is_game()) t.game = game, t.path = g.path;
            else if (const std::vector<fs::path> seen = seen_of(g); !seen.empty()) t.media.files = {seen.back()};
        }
        SharedPiece piece;
        SharedTile& out = page.tiles.emplace_back(shared_tile(app, t));
        if (piece_of(app, t, piece, true) == PieceState::Ready) out.picture = add_piece(page, std::move(piece));
    }
    page.of = f.page = FriendsLink::mark_of(page_json(page).dump());
    app.friends.make_up_page(f.address, std::move(page));
}

PartySetup Pretend::some_game(App& app) {
    PartySetup set;
    std::vector<const Game*> all;
    for (const Game& g : app.library.games())
        if (!g.emulated() && !g.core.empty()) all.push_back(&g);
    // A game that the player doesn't have.
    if (all.empty()) return set.game = "Super Catui World", set.system = "snes", set;
    const Game& g = *all[size_t(turn_++ * 5 + 2) % all.size()];
    return set.game = g.name, set.system = g.system ? g.system->id : "", set;
}

void Pretend::turn(App& app, bool on) {
    if (on == on_) return;
    on_ = on, due_.clear(), friends_.clear(), asks_.clear();
    if (on) {
        for (int i = 0; i < 5; ++i) friends_.push_back(made_up(i, i < 4));
        for (int i = 0; i < 5; ++i) dress(app, friends_[size_t(i)], i);
        friends_[1].playing = some_game(app).game;
    } else if (party_) app.leave_party();
    show(app);
}

void Pretend::enter(App& app, const std::string& code) {
    party_ = true;
    if (code.rfind(kMadeUp, 0) != 0) return;
    const Friend* host = find(code);
    if (!host) return;
    app.party.join(*host);
    for (const Friend& f : friends_)
        if (f.here && f.address != code) {
            app.party.join(f);
            break;
        }
    app.party.leader = host->id, app.party.setup = some_game(app), app.party.number();
    later(app, 2.5, [&app, code] {
        if (const Friend* f = app.party.find(code)) app.heard(Friend(*f), tr("opa, chegou! bora?", "hey, you came! ready?"), false);
    });
}

void Pretend::change_game(App& app) {
    const Friend* host = app.party.find(app.party.leader);
    if (!host || app.party.leader.empty()) return app.alert(tr("só na party de um amigo", "only in the party of a friend"));
    app.chose(Friend(*host), some_game(app));
}

void Pretend::call(App& app) {
    turn(app, true);
    const Friend f = friends_[size_t(turn_++) % 3];
    app.notices.push(app, NoticeKind::Invite, f.name, tr("chamou você pra party", "calls you to the party"), f, f.address);
}

void Pretend::ask(App& app) {
    turn(app, true);
    if (find(made_up(5, true).address)) return app.alert(tr("ele já pediu", "they asked already"));
    asks_.push_back(made_up(5, true)), show(app);
    app.notices.push(app, NoticeKind::Invite, asks_.back().name, tr("quer ser seu amigo", "wants to be your friend"), asks_.back(), kAsksFriend);
}

void Pretend::talk(App& app) {
    turn(app, true);
    static const char* const pt[] = {"oi! ta por ai?", "bora jogar hoje?", "olha esse jogo que eu achei"}, *const en[] = {"hi! are you there?", "shall we play today?", "look at this game i found"};
    const Friend f = friends_[size_t(turn_) % 3];
    app.heard(f, tr(pt[turn_ % 3], en[turn_ % 3]), false, f.address), ++turn_;
}

void Pretend::come_and_go(App& app) {
    turn(app, true);
    Friend& f = friends_.back();
    f.here = !f.here, show(app);
    app.alert(f.name + (f.here ? tr(" entrou no catui", " is on catui") : tr(" saiu do catui", " left catui")));
}

void Pretend::play(App& app, int n, const std::string& game) {
    turn(app, true);
    if (n < 0 || n >= int(friends_.size())) return;
    Friend& f = friends_[size_t(n)];
    f.here = true, f.playing = game, show(app);
}

std::optional<int> Pretend::ping(const std::string& id) const {
    const auto it = pings_.find(id);
    return it == pings_.end() ? std::nullopt : std::optional<int>(it->second);
}

void Pretend::change_pings(const std::vector<Friend>& of) {
    static constexpr int kPings[] = {24, 78, 190, Netplay::kLost};
    constexpr int kinds = int(std::size(kPings));
    if (pinged_ == kinds) return pinged_ = 0, pings_.clear();
    for (size_t i = 0; i < of.size(); ++i) pings_[of[i].id] = kPings[(size_t(pinged_) + i) % size_t(kinds)];
    ++pinged_;
}

void Pretend::heard(App& app) {
    if (!party_ || app.party.friends().empty()) return;
    const std::string who = app.party.friends()[size_t(turn_) % app.party.friends().size()].id;
    static const char* const pt[] = {"bora!", "to dentro", "kkkk", "escolhe ai"}, *const en[] = {"let's go!", "i am in", "haha", "you choose"};
    const std::string text = tr(pt[turn_ % 4], en[turn_ % 4]);
    ++turn_;
    later(app, 1.4, [&app, who, text] {
        if (const Friend* f = app.party.find(who)) app.heard(Friend(*f), text, false);
    });
}

void Pretend::update(App& app) {
    for (const FriendsLink::Order& o : app.friends.take_made_up()) {
        Friend* f = find(o.to);
        if (!f) continue;
        if (o.what == "invite") later(app, 1.8, [this, &app, to = o.to] {
                if (const Friend* who = find(to); who && party_) app.came(*who);
            });
        else if (o.what == "say") later(app, 1.4, [this, &app, to = o.to] {
                static const char* const pt[] = {"opa, tudo certo?", "pode ser!", "me chama pra party"}, *const en[] = {"hey, how is it going?", "sure!", "call me to the party"};
                if (const Friend* who = find(to)) app.heard(Friend(*who), tr(pt[turn_ % 3], en[turn_ % 3]), false, to), ++turn_;
            });
        else if (o.what == "accept") {
            const Friend who = *f;
            std::erase_if(asks_, [&](const Friend& one) { return one.address == who.address; });
            // Only the person who sent the request is notified, like on the real server.
            friends_.push_back(who), show(app);
        } else if (o.what == "refuse" || o.what == "unfriend") {
            const std::string to = o.to;
            for (std::vector<Friend>* all : {&friends_, &asks_}) std::erase_if(*all, [&](const Friend& one) { return one.address == to; });
            show(app);
        }
    }
    for (size_t i = 0; i < due_.size();) {
        if (app.time < due_[i].at) {
            ++i;
            continue;
        }
        const std::function<void()> run = std::move(due_[i].run);
        due_.erase(due_.begin() + long(i)), run();
    }
}

}  // namespace catui
