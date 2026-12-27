#include "ui/party_overlay.hpp"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr int kEdge = 8, kFace = 25, kRing = kFace + 2, kGap = 6;
// Balloon with only the signal, and where the text starts when it's open.
constexpr int kChip = 19, kSignal = 6, kAfter = kSignal + 7 + 8, kName = 90;
constexpr int kBeside = 6, kPad = 9, kLine = 9, kLines = 4, kRoom = 150, kWidest = kRoom + 60, kKeyApart = 8, kKeyTall = 13, kKeyAbove = 5;
constexpr int kSheet = 356, kSheetPad = 11, kSheetField = 30, kSheetKeys = 110;
constexpr float kIn = 0.42f, kOut = 0.24f, kOpen = 0.34f, kShut = 0.18f, kTurn = 0.5f, kHover = 0.16f;
constexpr size_t kWaiting = 5;

// The arcs of the signal, from the dot to the outer one. Each level lights one more.
const char* const kArcs[3][5] = {
    {".......", ".......", ".......", ".......", "...#..."},
    {".......", ".......", "..###..", ".#...#.", "......."},
    {".#####.", "#.....#", ".......", ".......", "......."},
};
constexpr Color kGood = rgb(0x3ddc6b), kBad = rgb(0xf0506e);
Color signal_color(int level) { return level >= 3 ? kGood : level == 2 ? brand::orange : kBad; }

int level_of_ping(int ms, int now) {
    if (ms >= Netplay::kLost) return 0;
    // A better level needs some margin, so the icon doesn't flicker between two.
    auto under = [&](int most, int level) { return ms <= (now >= level ? most : most * 17 / 20); };
    return under(60, 3) ? 3 : under(130, 2) ? 2 : 1;
}

// Seconds for each letter to appear. Long texts scroll, so they go at the speed they are read.
float pace(const std::string& text) { return letters(text) > 70 ? 0.05f : 0.022f; }
const char* empty_field() { return tr("fala com a party", "talk to the party"); }

}  // namespace

PartyOverlay::PartyOverlay() : entry_(std::make_unique<TextEntry>()) {}
PartyOverlay::~PartyOverlay() = default;

int next_side(int place, int way) {
    do place = (place + way + Stats::kPlaces) % Stats::kPlaces;
    while (!stats_place(place).x);
    return place;
}

std::vector<int> chat_keys(App& app) {
    std::vector<int> out;
    const Screen* open = app.open_game();
    const Game* g = open ? open->open_game() : nullptr;
    if (!g || open->goes_alone()) return out;
    const Mapping& used = app.settings.mapping(app.library.runner(*g));
    for (const int key : {SDL_SCANCODE_T, SDL_SCANCODE_Y, SDL_SCANCODE_TAB, SDL_SCANCODE_F2, SDL_SCANCODE_F7}) {
        // External programs read the whole keyboard.
        if (open->own_program() && key < SDL_SCANCODE_F1) continue;
        if (std::find(used.key.begin(), used.key.end(), key) == used.key.end()) out.push_back(key);
    }
    return out;
}
int chat_key(App& app) {
    const std::vector<int> free = chat_keys(app);
    if (free.empty()) return -1;
    return std::find(free.begin(), free.end(), app.settings.party_look.key) != free.end() ? app.settings.party_look.key : free.front();
}

bool PartyOverlay::take(App& app, const News& news) {
    if (!open_ || !app.settings.party_look.balloons || !news.from || news.alone || news.own() || app.settings.status == Status::Busy) return false;
    auto it = std::find_if(rows_.begin(), rows_.end(), [&](const Row& r) { return !r.me && r.who.id == news.from->id; });
    if (it == rows_.end()) {
        if (!app.party.find(news.from->id)) return false;
        it = rows_.insert(rows_.end(), Row{*news.from});
    }
    // The name is only visible with the mouse, so an event says it.
    it->coming.push_back({news.said ? news.text : news.from->name + " " + news.text, news.said});
    // They are all in the chat.
    if (it->coming.size() > kWaiting) it->coming.pop_front();
    app.mixer.sfx(news.sound);
    return true;
}

bool PartyOverlay::shows() const {
    return open_ && std::any_of(rows_.begin(), rows_.end(), [](const Row& r) { return r.in > 0; });
}

bool PartyOverlay::can_write(App& app) const {
    return open_ && !app.dock.is_open() && !app.party.friends().empty() && !app.screen().goes_alone();
}

PartyOverlay::Row* PartyOverlay::mine() {
    const auto it = std::find_if(rows_.begin(), rows_.end(), [](const Row& r) { return r.me; });
    return it == rows_.end() ? nullptr : &*it;
}

bool PartyOverlay::offers(const App& app) const {
    return app.on("play") && app.dock.is_open() && !app.dock.in_settings() && !app.player_page.is_open() && !typing() && !app.party.friends().empty();
}

void PartyOverlay::start_text(App& app) {
    entry_->start("", kPartySaid, true, true), entry_->both_cases();
    app.input.typed.clear();
    app.mixer.sfx("open");
}

void PartyOverlay::write(App& app) {
    if (offers(app)) {
        // The balloon doesn't work if it's off, or over a game that takes the whole keyboard.
        if (!app.input.using_gamepad() && app.settings.party_look.on && chat_key(app) >= 0) return app.dock.close(), void(asked_ = true);
        return sheet_ = true, sheet_t_ = 0, start_text(app);
    }
    if (!can_write(app)) return;
    Row* row = mine();
    if (!row) row = &rows_.emplace_back(), row->me = true;
    row->now.reset(), row->field = true, row->shut = false;
    writes_ = true;
    start_text(app);
}

void PartyOverlay::stop(App& app) {
    writes_ = false;
    app.input.pads_play = false;
    if (Row* row = mine()) row->shut = true;
}

void PartyOverlay::act_sheet(App& app, Act a) {
    const TextEntry::Went went = entry_->act(app, a);
    if (went == TextEntry::Went::Stay) return;
    sheet_ = false;
    const std::string text = entry_->text.substr(0, entry_->text.find_last_not_of(' ') + 1);
    if (went == TextEntry::Went::Back || text.empty()) return app.mixer.sfx("back");
    Row* row = mine();
    if (!row) row = &rows_.emplace_back(), row->me = true;
    row->coming.push_back({text, true});
    app.say(text), app.mixer.sfx("ok"), app.back_to_game();
}

void PartyOverlay::act(App& app, Act a) {
    if (sheet_) return act_sheet(app, a);
    if (a == Act::Menu) return stop(app), app.dock.open(app);
    if (a == Act::Chat && entry_->text.empty()) return stop(app), app.mixer.sfx("back");
    // Up and down have no use here, and TextEntry takes one of them as done.
    if (a != Act::Ok && a != Act::Back) return;
    const TextEntry::Went went = entry_->act(app, a);
    if (went == TextEntry::Went::Stay) return;
    const std::string text = entry_->text.substr(0, entry_->text.find_last_not_of(' ') + 1);
    if (went == TextEntry::Went::Back || text.empty()) return stop(app), app.mixer.sfx("back");
    stop(app);
    if (Row* row = mine()) row->now = Line{text, true, true}, row->field = row->shut = false, row->since = 0;
    app.say(text), app.mixer.sfx("ok");
}

// Moves the balloon of a row to its next text, or closes it.
void PartyOverlay::talk(App& app, Row& r, double dt) {
    r.since += float(dt);
    if (!r.speaks()) {
        if (r.coming.empty() || r.in < 0.6f) return;
        r.now = std::move(r.coming.front()), r.coming.pop_front();
        r.out = r.since = 0, r.shut = false, r.wide = float(balloon_of(app, r).w);
    }
    if (r.now && !r.shut) {
        const float all = float(letters(r.now->text)), read = r.now->whole ? 0 : pace(r.now->text) * all;
        if (!r.coming.empty() && r.since > read + 1.4f) r.now = std::move(r.coming.front()), r.coming.pop_front(), r.since = 0;
        else if (r.since > read + std::clamp(2 + 0.04f * all, 2.6f, 5.f)) r.shut = true;
    }
    if (!open_) r.shut = true;
    r.out = still() ? (r.shut ? 0.f : 1.f) : std::clamp(r.out + float(dt) / (r.shut ? -kShut : kOpen), 0.f, 1.f);
    if (r.shut && r.out <= 0) return r.now.reset(), void(r.field = r.shut = false);
    r.wide = r.wide <= 0 ? float(balloon_of(app, r).w) : follow(r.wide, float(balloon_of(app, r).w), dt, 18);
}

void PartyOverlay::listen(App& app, Row& r, double dt) {
    r.turned += float(dt);
    const std::optional<int> ms = r.me || !app.settings.party_look.signal ? std::nullopt : app.ping_of(r.who);
    const int level = ms ? level_of_ping(*ms, r.level) : -1;
    if (ms) r.ms = *ms;
    if (level != r.level) r.was = r.level, r.level = level, r.turned = 0;
    const Mouse m = app.mouse();
    const bool under = open_ && app.input.pointer && app.screen().pointer() && m.x >= float(r.at.x) && m.y >= float(r.at.y) && m.x < float(r.at.right()) && m.y < float(r.at.bottom());
    r.hover = still() ? float(under) : std::clamp(r.hover + float(dt) / (under ? kHover : -kHover), 0.f, 1.f);
}

void PartyOverlay::update(App& app, double dt) {
    const PartyLook& look = app.settings.party_look;
    const bool was = open_, chooses = app.dock.in_settings();
    open_ = app.on("play") && !app.screen().busy() && look.on && !app.player_page.is_open() && (!app.dock.is_open() || chooses || sheet_);
    if (sheet_ && (!app.on("play") || !app.dock.is_open() || app.player_page.is_open() || app.party.friends().empty())) sheet_ = false;
    sheet_in_ = still() ? float(sheet_) : std::clamp(sheet_in_ + float(dt) / (sheet_ ? 0.26f : -0.18f), 0.f, 1.f), sheet_t_ += float(dt);
    if (std::exchange(asked_, false)) write(app);
    if (writes_ && !can_write(app)) stop(app);
    // With the dock open the keyboard is ours, even over a game that takes all of it.
    const int key = chat_key(app);
    app.input.chat_key = can_write(app) ? key : !offers(app) ? -1 : key < 0 ? int(SDL_SCANCODE_T) : key;
    app.input.pads_play = writes_;
    if (typing()) entry_->update(app, dt);

    for (Row& r : rows_) {
        if (r.me) continue;
        const Friend* f = app.party.find(r.who.id);
        if ((r.here = f)) r.who = *f;
    }
    for (const Friend& f : app.party.friends())
        if (std::none_of(rows_.begin(), rows_.end(), [&](const Row& r) { return !r.me && r.who.id == f.id; })) rows_.push_back({f});
    std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.me != b.me ? b.me : a.who.seat < b.who.seat; });

    // The player's own photo takes its place.
    const bool shows_key = can_write(app) && !mine() && (app.input.using_gamepad() || app.input.chat_key >= 0);
    key_in_ = still() ? float(shows_key) : std::clamp(key_in_ + float(dt) / (shows_key ? kIn : -kOut), 0.f, 1.f);

    for (size_t i = 0; i < rows_.size(); ++i) {
        Row& r = rows_[i];
        const bool speaks = r.speaks() || !r.coming.empty();
        // Over a game that is shown by its own window, only while there is something to read.
        const bool wanted = open_ && (r.me || !r.here || (app.screen().goes_alone() && !chooses) ? speaks : true);
        if (open_ && !was && r.in <= 0) r.in = -0.2f * float(i);
        r.in = still() ? float(wanted) : std::clamp(r.in + float(dt) / (wanted ? kIn : -kOut), wanted ? -1.f : 0.f, 1.f);
        talk(app, r, dt), listen(app, r, dt);
    }
    std::erase_if(rows_, [&](const Row& r) { return r.in <= 0 && (r.me ? !r.speaks() : !r.here && (!open_ || r.coming.empty())); });
}

PartyOverlay::Balloon PartyOverlay::balloon_of(App& app, const Row& r) const {
    Balloon b;
    if (r.field) {
        b.lines = wrap(entry_->text, room_, Font::Cased);
        if (b.lines.size() > 3) b.lines.erase(b.lines.begin(), b.lines.end() - 3);
        b.key = key_width(app, Act::Ok) + kKeyApart;
    } else if (r.now) {
        b.font = r.now->said ? Font::Cased : Font::Thin;
        b.lines = wrap(r.now->text, room_, b.font);
    }
    int wide = r.field ? Canvas::text_width(empty_field(), Font::Cased) + 6 : 0;
    for (const std::string& line : b.lines) wide = std::max(wide, Canvas::text_width(line, b.font) + (r.field ? 6 : 0));
    b.w = std::min(wide, room_ + 6) + kPad + (r.level < 0 ? kPad : kAfter) + b.key, b.h = std::clamp(int(b.lines.size()), 1, kLines) * kLine + 10;
    return b;
}

static void draw_signal(App& app, Canvas& c, int x, int y, int level, int was, float turned) {
    const Color back = app.theme().panel, color = signal_color(level), off = mix(back, color, level > 1 ? 0.3f : 0.42f);
    // The pulse moves in steps, or the canvas would be sent again on every frame.
    for (int i = 0; i < 3; ++i) {
        const float own = still() ? 1 : std::clamp((turned - 0.09f * float(i)) / 0.2f, 0.f, 1.f);
        const bool lit = i < level, lost = i < was && !lit;
        // The arcs light up one after another. The ones that are lost fall.
        const int hop = lit && own < 1 ? -int(std::lround(std::sin(own * 3.1416f) * 2)) : 0;
        c.mask(kArcs[i], 5, x, y + hop, lit ? (level == 1 && !still() ? mix(color, back, 0.15f + 0.15f * std::sin(std::floor(float(app.time) * 10) / 2)) : mix(off, color, own)) : off);
        if (lost && own < 1 && turned < kTurn) c.mask(kArcs[i], 5, x, y + int(std::lround(own * own * 5)), see_through(signal_color(was), 1 - own));
    }
    // Nothing arrives, so it searches.
    if (!level) c.mask(kArcs[still() ? 0 : int(app.time * 4) % 3], 5, x, y, kBad);
}

// What is beside a photo. At rest it's only the signal, which stays in its place while the balloon
// grows from it with what they say, or with their name and ping under the mouse.
void PartyOverlay::draw_beside(App& app, Canvas& c, const Row& r, const Rect& photo, const Balloon& b, bool left) {
    const Theme& t = app.theme();
    const bool speaks = r.speaks() && r.out > 0, chip = r.level >= 0;
    if (!speaks && !chip && r.hover <= 0) return;
    const std::string name = speaks ? "" : ellipsis(r.me ? app.settings.player : r.who.name, kName);
    const std::string ms = r.level < 0 ? "" : r.level ? std::to_string(std::min(r.ms, 999)) + " MS" : tr("caiu", "lost");
    const int named = Canvas::text_width(name), lead = chip ? kAfter : kPad;
    const int room = left ? c.w() - photo.right() - kBeside - 2 : photo.x - kBeside - 2;
    const int full = std::min(room, speaks ? int(std::lround(r.wide)) : lead + named + (chip ? 7 + Canvas::text_width(ms, Font::Thin) : 0) + kPad);
    const float k = !speaks ? ease_out(r.hover) : r.shut ? ease_out(r.out) : ease_back(r.out, app.look.bounce);
    const float rest = !chip ? 0 : float(kChip) * (r.was < 0 && !still() ? ease_back(std::min(1.f, r.turned / 0.3f), app.look.bounce) : 1.f);
    const int w = std::clamp(int(std::lround(rest + (float(full) - rest) * k)), 12, std::max(12, room));
    const int h = kChip + (speaks ? 2 * int(std::lround(float(b.h - kChip) / 2 * ease_out(r.out))) : 0), cy = photo.cy();
    const Rect box{left ? photo.right() + kBeside : photo.x - kBeside - w, cy - h / 2, w, h};
    // Almost opaque to be readable over any game, so blurring what is behind would be a waste.
    c.fill_round(box, see_through(t.panel, 0.8f), std::min(app.look.panel(), std::min(w, h) / 2));
    w < 30 ? draw_panel(app, c, box) : draw_growing_panel(app, c, box, kWidest);
    if (speaks && r.out > 0.3f)
        for (int dy = -2; dy <= 2; ++dy) {
            const int wide = 3 - std::abs(dy);
            c.fill({left ? box.x - wide : box.right(), cy + dy, wide, 1}, mix(t.panel, t.text, 0.22f));
        }
    if (chip) draw_signal(app, c, left ? box.x + kSignal : box.right() - kSignal - 7, cy - 2, r.level, r.was, r.turned);
    if (k <= 0) return;
    const Rect was = c.clip();
    c.set_clip(intersect(was, left ? Rect{box.x + (chip ? kAfter - 3 : 2), box.y + 2, w - (chip ? kAfter - 3 : 2) - 2, h - 4} : Rect{box.x + 2, box.y + 2, w - (chip ? kAfter - 3 : 2) - 2, h - 4}));
    // Fixed at the side of the photo, so the text doesn't move while the balloon grows.
    const int x = left ? box.x + lead : box.right() - full + kPad;
    if (!speaks) {
        c.text(x, cy - 2, name, t.text);
        c.text(x + named + 7, cy - 2, ms, mix(t.dim, signal_color(r.level), r.level ? 0.6f : 1.f), Font::Thin);
    } else draw_words(app, c, r, b, x, cy - (std::clamp(int(b.lines.size()), 1, kLines) * kLine - 2) / 2, x + full - lead - kPad, cy + b.h / 2);
    c.set_clip(was);
}

// right, bottom: end of the text and of the open balloon.
void PartyOverlay::draw_words(App& app, Canvas& c, const Row& r, const Balloon& b, int x, int top, int right, int bottom) {
    const Theme& t = app.theme();
    if (r.field) {
        if (entry_->text.empty()) c.text(x + 4, top, empty_field(), mix(t.dim, t.text, 0.15f), Font::Cased);
        draw_written(app, c, x, top, kLine, b.lines, *entry_, t.text, t.panel);
        if (const int rest = kPartySaid - letters(entry_->text); rest <= 40) c.text(right + 4 - Canvas::text_width(std::to_string(rest), Font::Thin), top - 1, std::to_string(rest), rest <= 10 ? kBad : t.dim, Font::Thin);
    } else if (r.now) {
        const bool whole = r.now->whole || still();
        int shown = whole ? INT32_MAX : int(r.since / pace(r.now->text));
        // Text that doesn't fit scrolls up as it appears.
        int last = int(b.lines.size()) - 1;
        if (!whole)
            for (int i = 0, left = shown; i < last; ++i)
                if ((left -= letters(b.lines[size_t(i)])) <= 0) last = i;
        const int first = std::max(0, last - kLines + 1);
        const Color ink = r.now->said ? t.text : t.dim;
        const int down = b.font == Font::Thin ? 1 : 0;
        for (size_t i = 0; i < b.lines.size() && shown > 0; ++i) {
            const std::string& line = b.lines[i];
            const int n = letters(line), y = top + down + (int(i) - first) * kLine;
            if (int(i) < first) {}
            else if (shown >= n) c.text(x, y, line, ink, b.font);
            else {
                // The newest letter lands from above.
                const std::string most = first_letters(line, shown - 1), upto = first_letters(line, shown);
                c.text(x, y, most, ink, b.font);
                c.text(x + Canvas::text_width(most, b.font), y - 2, upto.substr(most.size()), app.look.accent, b.font);
            }
            shown -= n;
        }
    }
    if (b.key && entry_->text.find_first_not_of(' ') != std::string::npos) draw_key(app, c, Act::Ok, right - b.key + kKeyApart + 3, bottom - 3 - 13);
}

void PartyOverlay::draw_row(App& app, Canvas& c, const Row& r, const Rect& photo, const Balloon& b, bool left) {
    const Theme& t = app.theme();
    draw_beside(app, c, r, photo, b, left);
    const bool talks = r.now && !r.now->whole && !r.shut && r.since < pace(r.now->text) * float(letters(r.now->text));
    int hop = 0;
    if (!still() && r.now && !r.shut) {
        if (r.since < 0.3f) hop = int(std::lround(std::sin(r.since / 0.3f * 3.1416f) * 4));
        else if (talks) hop = int(std::lround(std::fabs(std::sin(r.since * 13)) * 2));
    }
    const Rect ring = photo.moved(0, -hop);
    // A dark line around the color, so it stands out over any game.
    c.fill_round(ring.grown(1), see_through(brand::black, 0.45f), app.look.round(float(kRing) / 2 + 1));
    c.fill_round(ring, player_color(r.me ? app.party.mine : r.who.seat), app.look.round(float(kRing) / 2));
    if (!r.me) draw_friend(app, c, ring.cx(), ring.cy(), kFace, r.who, false);
    else {
        const Profile* me = app.profiles.active();
        draw_avatar(c, ring.grown(-1), me ? me->avatar : Avatar{}, app.look.round(float(kFace) / 2), me ? &profile_picture(*me) : nullptr, false);
    }
    if (!r.level) c.fill_round(ring, see_through(t.panel, 0.55f), app.look.round(float(kRing) / 2));
}

void PartyOverlay::draw(App& app, Canvas& c, const Rect& avoid) {
    if (rows_.empty()) return;
    const StatsPlace& place = stats_place(app.settings.party_look.place);
    const bool left = place.x < 0;
    room_ = std::clamp(c.w() - 2 * kEdge - kRing - kBeside - kPad - kAfter - 22, 40, kRoom);

    // A row makes room for its balloon.
    std::vector<Balloon> balloons;
    std::vector<int> tall;
    int total = -kGap;
    for (const Row& r : rows_) {
        balloons.push_back(r.speaks() ? balloon_of(app, r) : Balloon{});
        const float high = float(kRing) + float(std::max(0, balloons.back().h - kRing)) * ease_out(r.out);
        tall.push_back(int(std::lround((high + float(kGap)) * ease_out(std::max(0.f, r.in))))), total += tall.back();
    }
    const int chip = int(std::lround(float(kKeyAbove + kKeyTall + kGap) * ease_out(key_in_)));
    total += chip;
    if (total <= 0) return;
    const int top = kEdge + (left ? app.player_bubble.under() : 0);
    int y = place.y < 0 ? top : place.y > 0 ? c.h() - kEdge - total : (c.h() - total) / 2;
    const Rect clear = avoid.grown(kGap), all{left ? kEdge : c.w() - kEdge - kRing, y, kRing, total};
    if (const Rect over = intersect(all, clear); avoid.w > 0 && over.w > 0 && over.h > 0)
        y = place.y > 0 || (!place.y && clear.bottom() + total > c.h() - kEdge) ? clear.y - total : clear.bottom();
    // The answers have to be readable while typing from the dock.
    if (const int under = y + total + kGap - sheet_place(app, c).y; sheet_in_ > 0 && under > 0) y -= int(std::lround(float(std::min(under, std::max(0, y - top))) * ease_out(sheet_in_)));
    for (size_t i = 0; i < rows_.size(); y += tall[i++]) {
        Row& r = rows_[i];
        r.at = {};
        if (r.in <= 0) continue;
        const float k = open_ ? ease_back(r.in, app.look.bounce * 0.6f) : ease_out(r.in);
        const int away = int(std::lround((1 - k) * float(kRing + kEdge)));
        const Rect photo{left ? kEdge - away : c.w() - kEdge - kRing + away, y + (tall[i] - kGap - kRing) / 2, kRing, kRing};
        const int signal = r.level < 0 ? 0 : kBeside + kChip;
        r.at = {left ? photo.x : photo.x - signal, photo.y, photo.w + signal, photo.h};
        draw_row(app, c, r, photo, balloons[i], left);
    }
    if (key_in_ > 0) draw_key_chip(app, c, y + kKeyAbove, left);
}

// How to write to the party. A gamepad has no free button, so it shows the one of the dock, where
// it can.
void PartyOverlay::draw_key_chip(App& app, Canvas& c, int y, bool left) {
    const Act act = app.input.using_gamepad() ? Act::Menu : Act::Chat;
    const int away = int(std::lround((1 - ease_back(key_in_, app.look.bounce * 0.6f)) * float(2 * kRing + kEdge)));
    // The icon is below the middle of the photos, with the key beside it.
    constexpr int icon = 9, apart = 6;
    const int x = (left ? kEdge - away : c.w() - kEdge - kRing + away) + (kRing - icon) / 2, icon_y = y + 4;
    // The key has its own border. The icon needs one to be visible over any game.
    for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) c.mask(mask::chat, 7, x + dx, icon_y + dy, see_through(brand::black, 0.45f));
    c.mask(mask::chat, 7, x, icon_y, rgb(0xffffff));
    draw_key(app, c, act, left ? x + icon + apart : x - apart - key_width(app, act), y);
}

Rect PartyOverlay::sheet_place(App& app, const Canvas& c) const {
    const int w = std::min(kSheet, c.w() - 2 * kEdge), h = 2 * kSheetPad + kSheetField + (entry_->on_screen(app) ? kSheetKeys : 0) + hints_height(app);
    return {(c.w() - w) / 2, c.h() - 12 - h, w, h};
}

void PartyOverlay::draw_sheet(App& app, Canvas& c) {
    if (sheet_in_ <= 0) return;
    const Theme& t = app.theme();
    const float k = sheet_ ? ease_back(sheet_in_, app.look.bounce * 0.4f) : ease_out(sheet_in_);
    const Rect at = sheet_place(app, c), r = at.moved(0, int(std::lround((1 - k) * float(at.h + 24))));
    const int foot = hints_height(app);
    if (sheet_) app.spots.over(c, r);
    const size_t spots = app.spots.count();
    draw_panel(app, c, r, true);
    // Without a title, which is above the field.
    entry_->draw(app, c, {r.x + 12, r.y + kSheetPad - 18, r.w - 24, r.h - foot - kSheetPad + 18}, "", empty_field(), sheet_t_);
    c.fill({r.x + 12, r.bottom() - foot - 1, r.w - 24, 1}, see_through(t.text, 0.1f));
    const std::vector<Hint> hints = entry_->hints(app, tr("voltar", "back"));
    draw_hint_row(app, c, hints, r.cx() - (hints_width(app, hints) - 16) / 2 - 8, r.bottom() - foot, foot);
    if (!sheet_) app.spots.drop(spots);
}

}  // namespace catui
