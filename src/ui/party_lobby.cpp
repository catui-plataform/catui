#include "ui/party_lobby.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "ui/app.hpp"
#include "ui/game_picker.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

// Another mode is a row here, its drawing in draw_sign and its shape in draw_tile.
struct Mode {
    PartySetup::Mode mode;
    const char *pt, *en, *about_pt, *about_en;
    bool soon = false;
};
const Mode kModes[] = {
    {PartySetup::Coop, "co-op local", "local co-op", "todos na mesma tela", "all on the same screen"},
    {PartySetup::Grid, "grid", "grid", "cada um na sua tela", "each on their own screen"},
    {PartySetup::Online, "online", "online", "o multiplayer do jogo", "the multiplayer of the game", true},
};
constexpr int kCount = int(std::size(kModes));
static_assert(kCount == PartySetup::kModes);

// The ticket is printed, so it has the same colors in every theme.
constexpr Color kPaper = rgb(0xf0e8d8), kInk = rgb(0x1e1c24), kFaint = rgb(0x85796f), kNight = rgb(0x14172a);
constexpr int kInside = 12, kStub = 66, kTile = 16, kAcross = 9, kDown = 6, kNotch = 8, kButton = 38, kBelow = 46;
constexpr float kWear = 0.35f;  // Seconds on a mode until it's used, so passing by doesn't change it for everyone.
constexpr float kSwipe = 26;  // Pixels a finger moves to change the mode.
constexpr float kFlip = 0.24f, kSpread = 0.022f;  // Each tile of the mosaic, and how much later the next one is.

int card_of(PartySetup::Mode mode) {
    for (int i = 0; i < kCount; ++i)
        if (kModes[i].mode == mode) return i;
    return 0;
}
// Only a shared game needs a core.
bool fits(const Game& g, PartySetup::Mode mode) { return mode == PartySetup::Coop ? !g.emulated() && !g.core.empty() : g.missing().empty(); }
const Game* find(const App& app, const PartySetup& set) {
    const std::string key = search_key(set.game);
    const auto& all = app.library.games();
    const auto it = std::find_if(all.begin(), all.end(), [&](const Game& g) { return g.system && g.system->id == set.system && search_key(g.name) == key; });
    return set.game.empty() || it == all.end() ? nullptr : &*it;
}
// The art that fits a wide place best, or the one the game wears.
fs::path wide_art(App& app, const Game& g) {
    const std::vector<fs::path> all = art_of(g);
    for (const char* name : {"banner", "launchbox_hero", "hero"})
        for (const fs::path& one : all)
            if (one.stem().string().rfind(name, 0) == 0) return one;
    return g.wears(app.art.worn(ArtPlace::Library, g.path));
}

// Text with pixels of `times` x `times`, larger than the fonts are.
void large_text(Canvas& c, int x, int y, std::string_view text, int times, Color ink, Font font = Font::Big) {
    Canvas small;
    small.resize(Canvas::text_width(text, font) + 1, 13), small.fill(small.bounds(), 0), small.text(0, 2, text, ink, font);
    for (int py = 0; py < small.h(); ++py)
        for (int px = 0; px < small.w(); ++px)
            if (small.image().at(px, py) >> 24) c.fill({x + px * times, y + (py - 2) * times, times, times}, ink);
}

void draw_tile(Canvas& c, const Rect& r, PartySetup::Mode mode, int a, int b) {
    // The same tiles every time.
    const uint32_t n = (uint32_t(a * 73 + b * 151 + int(mode) * 977) * 2654435761u) >> 8;
    const std::array<Color, 5> inks{player_color(0), player_color(1), player_color(2), player_color(3), kInk};
    const Color back = inks[n % 5], front = inks[(n % 5 + 1 + n / 5 % 4) % 5];
    c.fill(r, back);
    const int turn = int(n / 23 % 4), half = r.w / 2;
    if (mode == PartySetup::Coop)  // Quarters of a circle, which join with those beside them.
        for (int y = 0; y < r.h; ++y) {
            const int fy = turn & 1 ? y : r.h - 1 - y, reach = int(std::sqrt(std::max(0.f, float(r.h * r.h) - (float(fy) + 0.5f) * (float(fy) + 0.5f))) * float(r.w) / float(r.h) + 0.5f);
            c.fill({turn & 2 ? r.x : r.right() - reach, r.y + y, reach, 1}, front);
        }
    else if (mode == PartySetup::Grid && n / 101 % 5 < 3)  // Squares of a board, and triangles.
        c.fill({r.x, r.y, half, r.h / 2}, front), c.fill({r.x + half, r.y + r.h / 2, r.w - half, r.h - r.h / 2}, front);
    else if (mode == PartySetup::Grid)
        for (int y = 0; y < r.h; ++y) {
            const int w = (turn & 1 ? y + 1 : r.h - y) * r.w / r.h;
            c.fill({turn & 2 ? r.x : r.right() - w, r.y + y, w, 1}, front);
        }
    else c.fill_round({r.x + r.w / 8, r.y + 2, r.w - r.w / 4, r.h - 4}, front, 6);
}

void draw_screen(Canvas& c, const Rect& r, Color frame, bool stands) {
    c.fill_round(r, frame, 3), c.fill(r.grown(-2), kNight);
    if (stands) c.fill({r.cx() - 1, r.bottom(), 3, 2}, frame), c.fill({r.cx() - r.w / 6, r.bottom() + 2, r.w / 3, 2}, frame);
}
// A player in a game: a square that hops.
void draw_hero(Canvas& c, int x, int ground, int seat, float time) {
    const float phase = std::fmod(time * 0.8f + 0.37f * float(seat), 1.f);
    c.fill({x, ground - 5 - (phase < 0.4f ? int(std::lround(std::sin(phase / 0.4f * 3.14159f) * 6)) : 0), 5, 5}, player_color(seat));
}

// What a mode is, 112 x 60 around its middle.
void draw_sign(App& app, Canvas& c, int cx, int cy, PartySetup::Mode mode) {
    static const char* const kWorld[7] = {"..#####..", ".#..#..#.", "#...#...#", "#########", "#...#...#", ".#..#..#.", "..#####.."};
    const float time = still() ? 0.5f : float(app.time);
    const Color frame = kPaper, grass = player_color(2);
    auto stream = [&](int from, int to, int y, Color color) {
        for (int i = 0; i < 3; ++i) {
            const float at = std::fmod(time * 0.9f + float(i) / 3, 1.f);
            c.fill({from + int(std::lround(float(to - from) * at)) - 1, y, 2, 2}, see_through(color, still() ? 0.7f : std::sin(at * 3.14159f)));
        }
    };
    if (mode == PartySetup::Coop) {
        const int members = std::max(2, app.party.count());
        const Rect tv{cx - 22, cy - 17, 44, 32};
        draw_screen(c, tv, frame, true), c.fill({tv.x + 5, tv.bottom() - 7, tv.w - 10, 2}, grass);
        for (int i = 0; i < members; ++i) {
            draw_hero(c, tv.x + tv.w * (i + 1) / (members + 1) - 2, tv.bottom() - 7, i, time);
            // A controller for each one, on both sides.
            const int side = i % 2 ? 1 : -1;
            const bool alone = members == 2 || (side > 0 && members == 3);
            const int y = alone ? cy : cy + (i / 2 ? 14 : -14);
            draw_mask(c, mask::pad, cx + side * 46, y, 2, player_color(i)), stream(cx + side * 35, cx + side * 25, y, player_color(i));
        }
    } else if (mode == PartySetup::Grid)
        for (int i = 0; i < 4; ++i) {
            const Rect at{cx - 39 + i % 2 * 41, cy - 26 + i / 2 * 27, 37, 24};
            draw_screen(c, at, player_color(i), false), c.fill({at.x + 4, at.bottom() - 6, at.w - 8, 2}, grass);
            draw_hero(c, at.x + 6 + int((time * 9 + float(i) * 11)) % (at.w - 16), at.bottom() - 6, i, time);
        }
    else {
        for (const int side : {-1, 1}) {
            const Rect at{cx + side * 40 - 16, cy - 13, 33, 25};
            draw_screen(c, at, frame, true), c.fill({at.x + 5, at.bottom() - 6, at.w - 10, 2}, grass), draw_hero(c, at.cx() - 2, at.bottom() - 6, side < 0 ? 0 : 1, time);
            stream(cx + side * 22, cx + side * 11, cy - 1, player_color(side < 0 ? 0 : 1));
        }
        draw_mask(c, kWorld, cx, cy, 2, frame);
    }
}

}  // namespace

const char* mode_name(PartySetup::Mode mode) { return tr(kModes[card_of(mode)].pt, kModes[card_of(mode)].en); }

PartyLobby::PartyLobby() : picker_(std::make_unique<GamePicker>()) {}
PartyLobby::~PartyLobby() = default;
bool PartyLobby::typing() const { return picking_ && picker_->typing(); }

void PartyLobby::open(App& app, bool making) {
    making_ = making, picking_ = shown_ = false, since_ = coded_ = 9, opened_ = 0;
    card_ = was_ = card_of(app.party.setup.mode), card_x_ = float(card_), drag_ = 0;
    part_ = making ? Part::Mode : !app.leads() || !app.party.setup.game.empty() ? Part::Play : Part::Game;
}
void PartyLobby::close() { picking_ = making_ = false; }
void PartyLobby::focus(App& app, Part part) {
    if (part_ != part) part_ = part, app.mixer.sfx("nav");
}

void PartyLobby::step(App& app, int way) {
    const int to = std::clamp(card_ + way, 0, kCount - 1);
    if (to == card_) return;
    was_ = card_, card_ = to, since_ = 0, part_ = Part::Mode, app.mixer.sfx("page");
}

// One mode for each swipe, however long it is.
void PartyLobby::swipe(App& app, float dx) {
    if (swiped_) return;
    drag_ += dx;
    if (std::fabs(drag_) < kSwipe) return;
    swiped_ = true;
    if (!app.leads()) return refuse(app);
    card_x_ -= std::exchange(drag_, 0.f) / float(kAcross * kTile);
    step(app, dx < 0 ? 1 : -1);
}

void PartyLobby::turn_code(App& app) {
    // With the party full the stub says so instead.
    if (app.party_code().empty() || app.party.full()) return;
    shown_ = !shown_, coded_ = 0, app.mixer.sfx(shown_ ? "ok" : "back");
}

void PartyLobby::refuse(App& app) {
    const Friend* who = app.party.find(app.party.leader);
    app.mixer.sfx("back"), app.alert(tr("quem escolhe é ", "it is chosen by ") + (who ? who->name : std::string("?")));
}

bool PartyLobby::wear(App& app) {
    const Mode& card = kModes[card_];
    PartySetup set = app.party.setup;
    if (set.mode == card.mode) return true;
    if (card.soon) return false;
    if (app.plays_run()) {
        was_ = std::exchange(card_, card_of(set.mode)), since_ = 0;
        return app.alert(tr("feche o jogo da party primeiro", "close the game of the party first")), false;
    }
    set.mode = card.mode;
    if (const Game* g = find(app, set); g && !fits(*g, set.mode)) set.game.clear(), set.system.clear();
    return app.set_party(set), true;
}

void PartyLobby::pick(App& app) {
    if (!wear(app)) return app.mixer.sfx("back"), kModes[card_].soon ? app.alert(tr("em breve", "soon")) : void();
    picking_ = true, picker_->open(app, [mode = app.party.setup.mode](const Game& g) { return fits(g, mode); }), app.mixer.sfx("open");
}

bool PartyLobby::can_play(App& app) const {
    if (!app.leads()) return app.party_run() && !app.plays_run();
    return !app.party.setup.game.empty() && !kModes[card_].soon;
}

PartyLobby::Went PartyLobby::play(App& app) {
    auto no = [&](const std::string& why) { return app.mixer.sfx("back"), app.alert(why), Went::Stay; };
    if (!app.leads()) {
        if (!can_play(app)) return refuse(app), Went::Stay;
        return app.mixer.sfx("launch"), app.join_run(), Went::Stay;
    }
    if (kModes[card_].soon) return no(tr("em breve", "soon"));
    if (!wear(app)) return Went::Stay;
    if (app.plays_run()) return Went::Game;
    if (app.party.setup.game.empty()) return pick(app), Went::Stay;
    if (app.pretend.on()) return no(tr("os de mentira não jogam", "the made up ones do not play"));
    return app.mixer.sfx("launch"), app.play_party(), Went::Stay;
}

PartyLobby::Went PartyLobby::act(App& app, Act a) {
    if (picking_) {
        const GamePicker::Went went = picker_->act(app, a);
        if (went == GamePicker::Went::Back) picking_ = false;
        if (went != GamePicker::Went::Chosen) return Went::Stay;
        const Game& g = app.library.games()[size_t(picker_->chosen())];
        PartySetup set = app.party.setup;
        set.game = g.name, set.system = g.system ? g.system->id : "", picking_ = false, part_ = Part::Play;
        const bool another = !(set == app.party.setup), made = std::exchange(making_, false);
        app.set_party(set), app.mixer.sfx("ok");
        if (another && app.plays_run()) app.play_party();
        return made ? Went::Made : Went::Stay;
    }
    const bool leads = app.leads(), ok = a == Act::Ok;
    if (a == Act::Start || (ok && part_ == Part::Play)) return play(app);
    if (a == Act::Notices) return turn_code(app), Went::Stay;
    if (leads && (a == Act::Edit || (ok && part_ == Part::Game))) return pick(app), Went::Stay;
    auto to = [&](Part part) { return focus(app, part), Went::Stay; };
    switch (part_) {
        case Part::Game:
            if (a == Act::Down) return to(Part::Mode);
            break;
        case Part::Mode:
            if (a == Act::Up) return to(Part::Game);
            if (a == Act::Left || a == Act::Right) return step(app, a == Act::Right ? 1 : -1), Went::Stay;
            if (ok && (kModes[card_].soon || app.party.setup.game.empty())) return pick(app), Went::Stay;
            if (ok || a == Act::Down) return to(Part::Play);
            break;
        case Part::Play:
            if (a == Act::Up && leads) return to(Part::Mode);
            break;
    }
    return Went::Stay;
}

void PartyLobby::update(App& app, double dt, bool here) {
    since_ += float(dt), opened_ += float(dt), coded_ += float(dt);
    if (picking_) picker_->update(app, dt);
    if (const bool held = app.input.mouse.down; held != std::exchange(held_, held) && held) swiped_ = false, drag_ = 0;
    if (!held_ || swiped_) drag_ = still() ? 0 : follow(drag_, 0.f, dt, 14);
    card_x_ = still() ? float(card_) : follow(card_x_, float(card_), dt, 14);
    if (!app.leads()) close(), part_ = Part::Play;
    const int used = card_of(app.party.setup.mode);
    if (card_ == used) return;
    if (app.leads() && here && part_ == Part::Mode) return since_ > kWear ? void(wear(app)) : void();
    // Somebody else changed it, or the one on the ticket can't be used yet.
    was_ = std::exchange(card_, used), since_ = 0;
}

std::vector<Hint> PartyLobby::hints(App& app) const {
    if (picking_) return picker_->hints(app, tr("escolher", "choose"));
    std::vector<Hint> out;
    const bool leads = app.leads(), can = can_play(app);
    if (leads && part_ == Part::Mode) out.push_back({Act::Left, tr("modo", "mode")});
    if (leads && part_ != Part::Game) out.push_back({Act::Edit, tr("jogo", "game")});
    // The keyboard has no start.
    if (can && part_ != Part::Play && app.input.using_gamepad()) out.push_back({Act::Start, tr("jogar", "play")});
    if (leads && part_ == Part::Game) out.push_back({Act::Ok, tr("escolher", "choose")});
    if (!app.party_code().empty() && !app.party.full()) out.push_back({Act::Notices, tr("código", "code")});
    if (can && part_ == Part::Play) out.push_back({Act::Ok, leads ? tr("jogar", "play") : tr("entrar", "join")});
    return out;
}

PartyLobby::Ticket PartyLobby::ticket_in(const Rect& r) const {
    Ticket t;
    t.all = r, t.upright = r.w >= 300;
    // the drawing of the mode doesn't fit in fewer rows
    constexpr int kLeastRows = 5, kLeastArt = 30;
    const int mosaic_w = kAcross * kTile, room = r.h - kLeastArt - (t.upright ? 2 * kInside + 8 : 8 + kBelow + 10 + 30 + 6);
    const int mosaic_h = std::clamp(room / kTile, t.upright ? kLeastRows : 0, kDown) * kTile;
    if (t.upright) {
        const int inner = r.w - kStub - 2 * kInside;
        t.stub = {r.right() - kStub, r.y, kStub, r.h};
        t.mosaic = {r.x + kInside + inner - mosaic_w, r.bottom() - kInside - mosaic_h, mosaic_w, mosaic_h};
        t.art = {r.x + kInside, r.y + kInside, inner, std::max(1, t.mosaic.y - 8 - r.y - kInside)};
        t.words = {r.x + kInside + 2, t.mosaic.y, inner - mosaic_w - 8, mosaic_h};
        return t;
    }
    const int inside = 8, inner = r.w - 2 * inside, wide = std::min(mosaic_w, inner / kTile * kTile), high = mosaic_h < kLeastRows * kTile ? 0 : mosaic_h;
    t.stub = {r.x, r.bottom() - kBelow, r.w, kBelow};
    t.mosaic = {r.cx() - wide / 2, t.stub.y - (high ? 10 : 4) - high, wide, high};
    t.words = {r.x + inside, t.mosaic.y - 30, inner, 26};
    t.art = {r.x + inside, r.y + inside, inner, std::max(1, t.words.y - 6 - r.y - inside)};
    return t;
}

void PartyLobby::draw(App& app, Canvas& c, const Rect& r, float lit) {
    const Rect in{r.x + 12, r.y, r.w - 24, r.h};
    if (picking_) return picker_->draw(app, c, {in.x, r.y + 8, in.w, r.h - 14});
    const Rect button{in.x, r.bottom() - 10 - kButton, in.w, kButton};
    const int rise = still() ? 0 : int(std::lround((1 - ease_back(std::min(1.f, opened_ / 0.3f), app.look.bounce)) * 14));
    const Ticket t = ticket_in(Rect{in.x, r.y + 9, in.w, button.y - 8 - r.y - 9}.moved(0, rise));
    draw_paper(c, t);
    draw_game(app, c, t.art);
    draw_words(app, c, t.words, !t.upright);
    draw_mosaic(app, c, t.mosaic);
    draw_stub(app, c, t);
    const bool leads = app.leads();
    auto spot = [&](const Rect& at, Part part, bool presses = true) {
        app.spots.add(c, at, [this, part](App& app) { focus(app, part); }, presses ? Spots::Do(nullptr) : [](App&) {});
    };
    const Rect mode{std::min(t.words.x, t.mosaic.x) - 2, std::min(t.words.y, t.mosaic.y), 0, 0};
    const Rect whole{mode.x, mode.y, std::max(t.words.right(), t.mosaic.right()) - mode.x, std::max(t.words.bottom(), t.mosaic.bottom()) - mode.y};
    if (leads) {
        spot(t.art, Part::Game), spot(whole, Part::Mode, false);
        // Each half goes to the mode of that side.
        for (const int way : {-1, 1}) app.spots.add(c, {way < 0 ? whole.x : whole.cx(), whole.y, whole.w / 2, whole.h}, [this](App& app) { focus(app, Part::Mode); }, [this, way](App& app) { step(app, way); });
    }
    else app.spots.add(c, t.art, nullptr, [this](App& app) { refuse(app); }), app.spots.add(c, whole, nullptr, [this](App& app) { refuse(app); });
    // All of it, since the thumb is on the stub.
    app.spots.pan(c, t.all, [this](App& app, float dx, float) { swipe(app, dx); });
    app.spots.add(c, t.stub, nullptr, [this](App& app) { turn_code(app); });
    const Rect lights[] = {t.art.grown(2), whole.grown(3), button};
    // The usual light is lost on the paper.
    if (lit > 0.02f && part_ != Part::Play) draw_light(app, c, lights[int(part_)], 5, mix(app.look.accent, kInk, 0.25f), brand::orange, lit);
    draw_play(app, c, button, part_ == Part::Play ? lit : 0);
}

// Cut once for each size: the corners, and the notches where the stub comes off.
void PartyLobby::draw_paper(Canvas& c, const Ticket& t) {
    if (paper_.w != t.all.w || paper_.h != t.all.h) {
        paper_ = Image(t.all.w, t.all.h, kPaper);
        const float w = float(t.all.w), h = float(t.all.h), sx = float(t.stub.x - t.all.x), sy = float(t.stub.y - t.all.y);
        const std::array<std::pair<float, float>, 6> cuts{{{0, 0}, {w, 0}, {0, h}, {w, h}, t.upright ? std::pair{sx, 0.f} : std::pair{0.f, sy}, t.upright ? std::pair{sx, h} : std::pair{w, sy}}};
        for (int y = 0; y < paper_.h; ++y)
            for (int x = 0; x < paper_.w; ++x)
                for (const auto& [cx, cy] : cuts)
                    if (std::hypot(float(x) + 0.5f - cx, float(y) + 0.5f - cy) < float(kNotch)) paper_.at(x, y) = 0;
    }
    c.blend(paper_, t.all.x, t.all.y);
    for (int at = kNotch + 5; at < (t.upright ? t.all.h : t.all.w) - kNotch - 5; at += 8) c.fill(t.upright ? Rect{t.stub.x, t.all.y + at, 1, 4} : Rect{t.all.x + at, t.stub.y, 4, 1}, kInk);
}

void PartyLobby::draw_game(App& app, Canvas& c, const Rect& r) {
    const PartySetup& set = app.party.setup;
    const bool leads = app.leads();
    const Game* const game = find(app, set);
    const fs::path file = game ? wide_art(app, *game) : fs::path();
    const std::shared_ptr<const Image> art = file.empty() ? nullptr : app.art.image(file, kScreenPicture / 2);
    c.fill(r, kInk);
    if (art) {
        // Faces are usually above the middle.
        const Crop crop{1, 0, -0.35f};
        if (small_of_ != art || small_.w != r.w || small_.h != r.h) small_of_ = art, small_ = cover_fit(*art, r.w, r.h, crop);
        c.fine(art, small_, r, 0, 1, 0, 0, 1, crop);
        for (int y = r.h / 3 + 1; y < r.h; ++y) c.fill({r.x, r.y + y, r.w, 1}, see_through(kInk, 0.78f * float(y - r.h / 3) / float(r.h - r.h / 3)));
    }
    const int left = r.x + 9, low = r.bottom() - 8;
    if (set.game.empty()) {
        if (leads) c.fill({r.cx() - 7, r.cy() - 9, 15, 3}, kPaper), c.fill({r.cx() - 1, r.cy() - 15, 3, 15}, kPaper);
        const std::string word = leads ? tr("escolher o jogo", "choose the game") : tr("o host escolhe o jogo", "the host chooses the game");
        return c.text_center(r.cx(), r.cy() + (leads ? 9 : -2), ellipsis(word, r.w - 12), kPaper);
    }
    const fs::path logo = game ? app.art.logo(*game) : fs::path();
    if (const auto mark = logo.empty() ? nullptr : app.art.image(logo)) {
        const Rect room{left, r.y + 8, std::min(126, r.w * 3 / 5), r.h - 15};
        if (logo_of_ != mark || logo_.w > room.w || logo_.h > room.h) logo_of_ = mark, logo_ = fit_inside(*mark, room.w, std::min(room.h, 54));
        c.fine_clear(mark, logo_, {left, low - logo_.h, logo_.w, logo_.h});
    } else {
        std::vector<std::string> name = wrap(upper(set.game), r.w - 18, Font::Big);
        if (name.size() > 2) name = {ellipsis(upper(set.game), r.w - 18, Font::Big)};
        for (size_t i = 0; i < name.size(); ++i) c.text(left, low - 10 - int(name.size() - 1 - i) * 14, name[i], kPaper, Font::Big);
    }
    if (!game) c.text(left, r.y + 9, ellipsis(tr("você não tem esse jogo", "you do not have this game"), r.w - 18), brand::orange);
    if (!leads) return;
    // How to change it.
    const bool pad = app.input.using_gamepad();
    const int w = pad ? key_width(app, Act::Edit) : 19;
    if (pad) draw_key(app, c, Act::Edit, r.right() - 6 - w, r.y + 6);
    else c.fill_round({r.right() - 6 - w, r.y + 6, w, 17}, see_through(kInk, 0.75f), 4), c.mask(mask::pencil, 7, r.right() - 6 - w + 5, r.y + 11, kPaper);
}

void PartyLobby::draw_words(App& app, Canvas& c, const Rect& r, bool narrow) {
    const Mode& mode = kModes[card_];
    int y = r.y + 3;
    if (!narrow) c.text(r.x, y, tr("modo", "mode"), kFaint, Font::Thin), y += 13;
    // As large as it fits.
    const std::string name = upper(tr(mode.pt, mode.en));
    const float in = still() ? 1.f : ease_out(std::min(1.f, since_ / 0.22f));
    const Color ink = mix(kPaper, kInk, in);
    if (!narrow && Canvas::text_width(name, Font::Big) * 2 <= r.w) large_text(c, r.x, y, name, 2, ink), y += 28;
    else
        for (const std::string& line : wrap(name, r.w, Font::Big)) c.text(r.x, y, line, ink, Font::Big), y += 14;
    y += 2;
    for (const std::string& line : wrap(upper(tr(mode.about_pt, mode.about_en)), r.w, Font::Thin)) c.text(r.x, y, line, mix(kPaper, kFaint, in), Font::Thin), y += 9;
    if (!app.leads() || narrow) return;
    // Which one it is of all of them. The arrows are larger for a finger.
    const int times = app.input.touching() ? 2 : 1, low = std::max(y + 4, r.bottom() - 9), arrow = low - 3 * (times - 1);
    auto draw_arrow = [&](int x, const char* const* rows, bool more) { draw_mask(c, rows, x, arrow + 2 * times, times, more ? kInk : mix(kPaper, kFaint, 0.4f)); };
    static const char* const kLeft[7] = {"...#", "..##", ".##.", "##..", ".##.", "..##", "...#"};
    static const char* const kRight[7] = {"#...", "##..", ".##.", "..##", ".##.", "##..", "#..."};
    draw_arrow(r.x + 2 * times, kLeft, card_ > 0);
    int x = r.x + 4 * times + 7;
    for (int i = 0; i < kCount; ++i) {
        const int w = i == card_ ? 11 : 4;
        c.fill({x, low + 1, w, 4}, i == card_ ? kInk : mix(kPaper, kFaint, 0.55f)), x += w + 4;
    }
    draw_arrow(x + 3 + 2 * times, kRight, card_ < kCount - 1);
}

void PartyLobby::draw_mosaic(App& app, Canvas& c, const Rect& r) const {
    const int across = r.w / kTile, down = r.h / kTile;
    if (!down) return;
    auto turned = [&](float late) { return still() ? 1.f : std::clamp((since_ - late) / kFlip, 0.f, 1.f); };
    for (int b = 0; b < down; ++b)
        for (int a = 0; a < across; ++a) {
            // Each one turns around, a little after the one before.
            const float t = turned(kSpread * float(a + b)), open = std::fabs(2 * t - 1);
            const int w = std::max(1, int(std::lround(float(kTile) * open)));
            const Rect at{r.x + a * kTile, r.y + b * kTile, kTile, kTile};
            if (w < kTile) c.fill(at, kInk);
            draw_tile(c, {at.x + (kTile - w) / 2, at.y, w, kTile}, kModes[t < 0.5f ? was_ : card_].mode, a, b);
        }
    const Rect window{r.x + 10, r.y + kTile - 1, r.w - 20, r.h - 2 * kTile + 2}, clip = c.clip();
    c.fill(window, kInk);
    c.set_clip(intersect(clip, window));
    for (int i = 0; i < kCount; ++i) {
        const Rect at = window.moved(int(std::lround((float(i) - card_x_) * float(r.w) + drag_)), 0);
        if (intersect(at, window).w <= 0) continue;
        draw_sign(app, c, at.cx(), at.cy(), kModes[i].mode);
        if (!kModes[i].soon) continue;
        const std::string soon = tr("em breve", "soon");
        c.dim(kInk, 0.5f, intersect(at, window), 0), draw_tag(c, at.right() - tag_width(soon) - 4, at.y + 4, soon, brand::orange);
    }
    c.set_clip(clip);
}

// The code, one letter under the other, and the seats of the party.
void PartyLobby::draw_stub(App& app, Canvas& c, const Ticket& t) {
    const Rect& r = t.stub;
    const Color empty = mix(kPaper, kInk, 0.22f);
    // Nobody else can come in, so the code has no use.
    const bool full = app.party.full();
    const std::string code = full ? upper(tr("lotada", "full")) : app.party_code();
    const int n = code.empty() ? kPartyCode : letters(code), seat = 11, apart = seat + 2;
    const int sx = t.upright ? r.cx() - (4 * apart - 2) / 2 : r.x + 11, sy = t.upright ? r.y + 14 : r.y + 9;
    for (int i = 0; i < Party::kMost; ++i) {
        const auto& all = app.party.friends();
        const bool taken = i == app.party.mine || std::any_of(all.begin(), all.end(), [&](const Friend& f) { return f.seat == i; });
        draw_seat(c, sx + i * apart, sy, seat, i, taken, mix(kPaper, kInk, 0.12f), mix(kPaper, kInk, 0.4f));
    }
    const Rect room = t.upright ? Rect{r.x, sy + seat + 6, r.w, r.bottom() - 25 - sy - seat - 6} : Rect{r.x + 68, r.y + 5, r.w - 76, r.h - 10};
    const int pitch = std::min(t.upright ? room.h / n : room.w / n, 30);
    // the font of what is typed, as large as it fits
    const int times = std::clamp(std::min(pitch - 2, t.upright ? r.w - 12 : room.h) / 7, 1, 3), tall = 7 * times;
    const int from = t.upright ? room.cy() - pitch * n / 2 : room.cx() - pitch * n / 2;
    for (int i = 0; i < n; ++i) {
        const float in = still() ? 1.f : std::clamp((coded_ - 0.045f * float(i)) / 0.16f, 0.f, 1.f);
        const int cx = t.upright ? r.cx() : from + pitch * i + pitch / 2, cy = t.upright ? from + pitch * i + pitch / 2 : room.cy();
        const bool letter = (shown_ == (in >= 0.5f) || full) && !code.empty();
        const float open = full ? 1.f : std::fabs(2 * in - 1);
        const int w = tall, h = std::max(1, int(std::lround(float(tall) * open)));
        if (!letter || open < 1) c.fill_round({cx - w / 2, cy - h / 2, w, h}, code.empty() ? empty : kInk, 2);
        else {
            const std::string one = code.substr(size_t(i), 1);
            large_text(c, cx - tall / 2, cy - tall / 2, one, times, kInk, Font::Cased);
        }
    }
    // How to see it. It isn't part of what can be focused, only a shortcut or a press.
    const bool turns = !full && !code.empty(), keyed = turns && !app.input.touching();
    const std::string word = !turns ? tr("código", "code") : shown_ ? tr("ocultar", "hide") : keyed ? tr("ver", "show") : tr("ver código", "show code");
    const int key = keyed ? key_width(app, Act::Notices) + 4 : 0, w = key + Canvas::text_width(word, Font::Thin);
    const int x = t.upright ? r.cx() - w / 2 : sx, y = r.bottom() - (t.upright ? 19 : 18);
    if (keyed) draw_key(app, c, Act::Notices, x, y - 4);
    c.text(x + key, y, word, kFaint, Font::Thin);
}

void PartyLobby::draw_play(App& app, Canvas& c, const Rect& r, float lit) {
    const Theme& t = app.theme();
    const bool leads = app.leads(), plays = app.plays_run(), can = can_play(app);
    const char* word = leads && kModes[card_].soon ? tr("em breve", "soon") : leads ? (plays ? tr("voltar pro jogo", "back to the game") : tr("jogar", "play")) :
                       plays ? tr("jogando", "playing") : can ? tr("entrar no jogo", "join the game") : tr("esperando o host", "waiting for the host");
    c.fill_round(r, can ? app.look.accent : mix(t.panel, t.text, 0.08f), app.look.tile());
    if (can) app.spots.add(c, r, [this](App& app) { focus(app, Part::Play); });
    const Color ink = can ? brand::ink : mix(t.dim, t.text, 0.3f);
    const Font font = Canvas::text_width(word, Font::Big) + 60 <= r.w ? Font::Big : Font::Small;
    const bool shows_key = can && app.input.using_gamepad();
    const int key = shows_key ? key_width(app, Act::Start) + 9 : 0, w = 16 + Canvas::text_width(word, font) + key, x = r.cx() - w / 2;
    c.mask(mask::play, 7, x, r.cy() - 3, ink), c.text(x + 16, r.cy() - (font == Font::Big ? 5 : 2), word, ink, font);
    if (shows_key) draw_key(app, c, Act::Start, x + w - key + 9, r.cy() - 6);
    if (lit > 0.02f) can ? draw_light(app, c, r.grown(2), app.look.tile() + 2, brand::cream, app.look.accent_to, lit) : draw_focus(app, c, r, app.look.tile(), lit);
}

}  // namespace catui
