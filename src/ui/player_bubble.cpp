#include "ui/player_bubble.hpp"

#include <algorithm>
#include <cmath>

#include "ui/notices.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr float kOpen = 0.42f, kClose = 0.3f, kTurn = 0.26f;
static constexpr float kCome = 0.36f, kGo = 0.28f, kJoin = 0.45f;
static constexpr int kCat = 35, kFriend = 25, kStep = 28;
static constexpr int kSaid = 25;
static constexpr int kY = 27, kUnder = 44;
static int left_x(int w) { return (w < 440 ? 8 : 21) + kCat / 2; }
static constexpr int kLeast = 110, kMostWide = 226;
static constexpr float kUp = 0.7f;

const char* status_name(Status s) {
    switch (s) {
        case Status::Busy: return tr("ocupado", "busy");
        case Status::Hidden: return tr("invisível", "invisible");
        default: return tr("disponível", "available");
    }
}
Color status_color(App& app, Status s) {
    return s == Status::Free ? rgb(0x3ddc6b) : s == Status::Busy ? rgb(0xf0506e) : mix(app.theme().dim, app.theme().text, 0.3f);
}
static void draw_status(App& app, Canvas& c, const Rect& cat, Status s) {
    const Theme& t = app.theme();
    const int k = cat.w > 40 ? 2 : 1, cx = cat.right() - 4 * k, cy = cat.bottom() - 3 * k;
    const Color color = status_color(app, s);
    const int half = k > 1 ? 5 : 3;
    c.fill_round({cx - half - k, cy - half - k, 2 * (half + k) + 1, 2 * (half + k) + 1}, t.panel, half + k);
    c.fill_round({cx - half, cy - half, 2 * half + 1, 2 * half + 1}, color, half);
    if (s == Status::Busy) c.fill({cx - k, cy - k / 2, 2 * k + 1, k}, brand::cream);
    else if (s == Status::Hidden) c.fill_round({cx - k, cy - k, 2 * k + 1, 2 * k + 1}, t.panel, k);
}

static bool up_sign(float x, float y) { return (y > -0.62f && y < 0.02f && std::fabs(x) < y + 0.62f) || (y >= 0 && y < 0.6f && std::fabs(x) < 0.2f); }

static std::string level_text(const Level& l) { return tr("nível ", "level ") + std::to_string(l.level); }

bool PlayerBubble::quiet(const App& app, const News& n) const {
    return (app.settings.status == Status::Busy && !n.own()) || app.player_page.is_open() || (app.settings.in_game == InGame::Never && app.on("play") && !app.dock.is_seen());
}

void PlayerBubble::tell(App& app, News news) {
    if (app.party_overlay.take(app, news)) return;
    if (news.from && app.player_page.is_open()) return app.mixer.sfx(news.sound);
    // Progress of the one that is already shown, or waiting.
    auto same = [&](const News& n) { return news.what && n.what && n.what->id == news.what->id && n.what->badge == news.what->badge && (n.text == news.text || n.what->badge.empty()); };
    if (now_ && close_ <= 0 && same(*now_)) return now_->what = news.what, now_->text = news.text, since_ = std::min(since_, kOpen), void();
    for (News& n : coming_)
        if (same(n)) return void((n.what = news.what, n.text = news.text));
    coming_.push_back(std::move(news));
}

void PlayerBubble::experience(App& app, double dt) {
    const Profile* me = app.profiles.active();
    const int real = me ? me->xp : 0;
    const std::string id = me ? me->id : std::string();
    if (shown_ < 0 || id != who_) {
        shown_ = float(real), known_ = real, who_ = id;
        return;
    }
    if (const int gained = real - known_; gained > 0) {
        // Add to the event that is already visible.
        if (now_ && now_->xp && close_ <= 0) now_->xp += gained, since_ = std::min(since_, 0.3f);
        else if (!coming_.empty() && coming_.back().xp) coming_.back().xp += gained;
        else tell(app, {{}, "", "ok", gained});
    }
    known_ = real;
    const bool waits = std::any_of(coming_.begin(), coming_.end(), [&](const News& n) { return n.xp > 0 && !quiet(app, n); });
    if (waits || (now_ && now_->xp && since_ < 0.35f)) return;
    const int was = level_of(int(std::lround(shown_))).level;
    shown_ = follow(shown_, float(real), dt, 5);
    if (const int level = level_of(int(std::lround(shown_))).level; level > was) {
        up_ = 0;
        std::erase_if(coming_, [](const News& n) { return n.level > 0; });
        coming_.push_front({{}, "", "levelup", 0, level});
    }
}

void PlayerBubble::update(App& app, double dt) {
    up_ += float(dt);
    if (app.screen().outside()) return void((here_ = 0));
    if (const int fresh = app.notices.unread(); fresh != count_) counted_ = fresh > count_ ? app.time : counted_, count_ = fresh;
    if (const int fresh = app.party.unread(); fresh != messages_) wrote_ = fresh > messages_ ? app.time : wrote_, messages_ = fresh;

    // Animate members joining and leaving.
    for (Seat& s : seats_) {
        const Friend* f = app.party.find(s.who.id);
        if ((s.here = f)) s.who = *f;
        // New members appear in the bubble first and move to their seat when it closes.
        auto of = [&](const News& n) { return n.from && n.from->id == s.who.id; };
        const bool waits = s.in <= 0 && ((now_ && close_ <= 0 && of(*now_)) || std::any_of(coming_.begin(), coming_.end(), of));
        if (waits) continue;
        if (s.in <= 0 && now_ && of(*now_)) s.handed = true;
        s.in = std::clamp(s.in + float(s.here ? dt : -dt * 1.6), 0.f, kJoin);
    }
    std::erase_if(seats_, [](const Seat& s) { return !s.here && s.in <= 0; });
    for (const Friend& f : app.party.friends())
        if (std::none_of(seats_.begin(), seats_.end(), [&](const Seat& s) { return s.who.id == f.id; })) seats_.push_back({f});

    experience(app, dt);
    std::erase_if(coming_, [&](const News& n) { return quiet(app, n); });
    if (now_ && close_ <= 0 && quiet(app, *now_)) close_ = float(dt);

    // The notification of an achievement goes first.
    const bool waits = !coming_.empty() && coming_.front().earning() && app.notices.popping();
    const bool game = app.on("play"), opening = app.on("loading") || (game && app.screen().busy());
    const bool wanted = app.screen().player() || (!opening && (app.dock.is_open() || now_ || (!coming_.empty() && !waits) || (game && app.settings.in_game == InGame::Always)));
    leaves_ = !wanted;
    here_ = std::clamp(here_ + float(wanted ? dt / kCome : -dt / kGo), 0.f, 1.f);
    if (still()) here_ = wanted ? 1.f : 0.f;
    if (here_ < 0.6f && !now_) return;

    if (!now_) {
        out_ = 0;
        if (coming_.empty() || !wanted || waits) return;
        now_ = std::move(coming_.front()), coming_.pop_front(), was_.reset();
        open_ = close_ = since_ = 0, wide_ = float(needs(*now_));
        app.mixer.sfx(now_->sound);
        if (now_->level) up_ = 0;
    }
    open_ += float(dt), since_ += float(dt);
    wide_ = follow(wide_, float(needs(*now_)), dt, 16);
    // Shorter if there are more events waiting.
    const float stay = coming_.empty() ? app.look.notice_time : std::min(app.look.notice_time, 1.7f);
    if (close_ <= 0 && since_ > kOpen + stay) {
        if (coming_.empty()) close_ = float(dt);
        else was_ = std::exchange(now_, std::move(coming_.front())), coming_.pop_front(), since_ = 0, app.mixer.sfx(now_->sound), up_ = now_->level ? 0 : up_;
    } else if (close_ > 0) close_ += float(dt);
    out_ = close_ > 0 ? 1 - ease_out(close_ / kClose) : ease_back(open_ / kOpen, app.look.bounce * 0.3f);
    if (close_ > kClose) now_.reset(), was_.reset(), out_ = 0;
}

float PlayerBubble::down() const { return leaves_ ? 1 - std::pow(1 - here_, 2.f) : ease_out(here_); }
int PlayerBubble::under() const { return int(std::lround(down() * float(kUnder))); }
int PlayerBubble::above() const { return int(std::lround(down() * float(kUnder + 10))); }

void draw_friend(App& app, Canvas& c, int cx, int cy, int size, const Friend& f, bool status) {
    // Avatars this small have no border, it would take up a third of the image.
    const Rect r{cx - size / 2, cy - size / 2, size, size};
    // messages keep an old card
    const Friend* latest = f.address.empty() ? nullptr : app.friends.find(f.address);
    const Friend& now = latest ? *latest : f;
    const Image* own = app.picture_of(now);
    Avatar a = now.avatar;
    a.picture = own;
    draw_avatar(c, r, a, app.look.round(float(size) / 2), own, false);
    if (status) draw_status(app, c, r, f.status);
}

void draw_own(App& app, Canvas& c, int cx, int cy, int size) {
    const Profile* me = app.profiles.active();
    draw_avatar(c, {cx - size / 2, cy - size / 2, size, size}, me ? me->avatar : Avatar{}, app.look.round(float(size) / 2), me ? &profile_picture(*me) : nullptr, false);
}

void PlayerBubble::draw_me(App& app, Canvas& c, int x, int y, int size) {
    const Theme& t = app.theme();
    const Level l = level_of(int(std::lround(shown_xp())));
    const float filled = float(l.into) / float(std::max(1, l.need)), half = float(size / 2);
    const float flash = up_ < kUp ? 1 - up_ / kUp : 0;
    // The ring is a rounded square, 3 pixels thick, filled clockwise from the top.
    const int thick = 3, gap = size > 40 ? 1 : 2, radius = app.look.round(half);
    const Rect ring{x - size / 2, y - size / 2, size, size};
    Ring& kept = rings_[size > kCat];  // Cached, since it's drawn on every frame.
    const std::vector<int> key{size, radius, int(std::lround(filled * 4096)), int(std::lround(flash * 64)), int(t.panel_light), int(app.look.accent), int(app.look.accent_to)};
    if (kept.key != key) {
        kept.key = key, kept.image = Image(size, size, 0);
        for (int py = 0; py < size; ++py)
            for (int px = 0; px < size; ++px) {
                if (!in_round(px, py, size, size, radius) || in_round(px - thick, py - thick, size - 2 * thick, size - 2 * thick, std::max(0, radius - thick))) continue;
                float turn = std::atan2(float(px) - half, half - float(py)) / 6.2831853f;
                if (turn < 0) turn += 1;
                const Color base = turn < filled ? mix(app.look.accent, app.look.accent_to, turn / std::max(0.01f, filled)) : t.panel_light;
                kept.image.at(px, py) = (flash > 0 ? mix(base, mix(app.look.accent, brand::cream, 0.45f), flash * flash) : base) | 0xff000000u;
            }
    }
    c.blend(kept.image, ring.x, ring.y);
    c.fill_round(ring.grown(-thick), t.panel, std::max(0, radius - thick));
    const Rect face = ring.grown(-thick - gap);
    const Profile* me = app.profiles.active();
    if (me) draw_avatar(c, face, *me, std::max(0, radius - thick - gap));
    else draw_avatar(c, face, Avatar{}, std::max(0, radius - thick - gap));
    if (flash > 0) {
        const float went = ease_out(1 - flash);
        for (int i = 0; i < 8; ++i) {
            const float angle = float(i) * 0.785398f + 0.39f, far = half + 2 + went * 8;
            const int dot = flash > 0.5f ? 2 : 1;
            c.fill({x + int(std::lround(std::sin(angle) * far)) - dot / 2, y - int(std::lround(std::cos(angle) * far)) - dot / 2, dot, dot},
                   i % 2 ? app.look.accent : app.look.accent_to);
        }
    }
    draw_status(app, c, ring, app.settings.status);
}

static std::string part_text(const Achievement& a) { return a.of == 100 ? std::to_string(a.now) + "%" : std::to_string(a.now) + "/" + std::to_string(a.of); }
static std::string count_text(const AchievementCount& n) { return std::to_string(n.won) + tr(" de ", " of ") + std::to_string(n.of) + tr(" conquistas", " achievements"); }

int PlayerBubble::needs(const News& n) const {
    if (n.earning()) {
        const int title = n.what ? Canvas::text_width(n.what->title) + (n.text.empty() ? 6 + Canvas::text_width(part_text(*n.what)) : 0) : Canvas::text_width(count_text(n.count));
        return std::clamp(29 + 22 + std::max(title, Canvas::text_width(n.text, Font::Thin)), 150, kMostWide);
    }
    if (n.own()) return 150;
    return std::max(kLeast, 9 + 21 + 8 + std::max(n.from ? Canvas::text_width(n.from->name) : 0, Canvas::text_width(n.text, n.said ? Font::Cased : Font::Thin)) + 14);
}

void PlayerBubble::draw_news(App& app, Canvas& c, const News& n, int x, int y, int room, float since, int behind) {
    const Theme& t = app.theme();
    const int cx = x + 10 - behind, words = x + 29, width = room - 29;
    if (n.from) {
        const float left = handing() ? std::max(0.f, 1 - close_ / (kClose * 0.35f)) : 1;
        if (!handing()) draw_friend(app, c, cx, y, 21, *n.from, false);
        c.text(words, y - 7, ellipsis(n.from->name, width), see_through(t.text, left));
        const Font font = n.said ? Font::Cased : Font::Thin;
        c.text(words, y + (n.said ? 2 : 3), ellipsis(n.text, width, font), see_through(n.said ? mix(t.dim, t.text, 0.4f) : t.dim, left), font);
        return;
    }
    if (n.what) {
        if (n.what->badge.empty()) draw_place_icon(app, c, {cx - 9, y - 9, 19, 19}, rgb(0xffc61a), icon::cup);
        else draw_badge(app, c, {cx - 10, y - 10, 21, 21}, *n.what);
        const std::string now = n.text.empty() ? part_text(*n.what) : "";
        const int taken = now.empty() ? 0 : Canvas::text_width(now) + 6;
        c.text(words, y - 8, ellipsis(n.what->title, width - taken), t.text);
        if (now.empty()) return c.text(words, y + 3, ellipsis(n.text, width, Font::Thin), t.dim, Font::Thin);
        c.text(words + width - taken + 6, y - 8, now, t.text);
        return draw_bar(app, c, {words, y + 2, width, 5}, float(n.what->now) / float(std::max(1, n.what->of)), app.look.accent);
    }
    if (n.count.of) {
        draw_place_icon(app, c, {cx - 9, y - 9, 19, 19}, rgb(0xffc61a), icon::cup);
        c.text(words, y - 8, ellipsis(count_text(n.count), width), t.text);
        if (n.hardcore) return c.text(words, y + 3, tr("modo hardcore", "hardcore mode"), t.dim, Font::Thin);
        return draw_bar(app, c, {words, y + 2, width, 5}, float(n.count.won) / float(n.count.of), trophy_color(app));
    }
    draw_place_icon(app, c, {cx - 9, y - 9, 19, 19}, n.level ? brand::orange : app.look.accent, up_sign);
    if (n.level) {
        const std::string text = tr("nível ", "level ") + std::to_string(n.level);
        const bool big = Canvas::text_width(text, Font::Big) <= width;
        const int fall = int(std::lround((1 - ease_back(std::clamp((since - 0.1f) / 0.3f, 0.f, 1.f), app.look.bounce)) * -12));
        return c.text(words, y - (big ? 5 : 2) + fall, text, t.text, big ? Font::Big : Font::Small);
    }
    const Level l = level_of(int(std::lround(shown_xp())));
    const std::string where = std::to_string(l.into) + "/" + std::to_string(l.need);
    c.text(words, y - 8, "+" + std::to_string(n.xp) + " XP", t.text);
    c.text(words + width - Canvas::text_width(where, Font::Thin), y - 8, where, t.dim, Font::Thin);
    const Rect bar{words, y + 2, width, 5};
    const float flash = up_ < kUp ? 1 - up_ / kUp : 0;
    c.fill_round(bar, mix(t.panel_light, app.look.accent_to, flash), 2);
    if (const int full = int(std::lround(float(l.into) / float(std::max(1, l.need)) * float(bar.w))); full > 1)
        c.fill_round({bar.x, bar.y, std::max(3, full), bar.h}, app.look.accent, 2), c.fill({bar.x + 1, bar.y + 1, std::max(1, full - 2), 1}, mix(app.look.accent, brand::cream, 0.45f));
}

void PlayerBubble::draw_said(App& app, Canvas& c, int cx, int y) {
    if (!now_ || out_ <= 0) return;
    const int half = kCat / 2, most = std::min(c.w() - 8 - cx - half, kMostWide), wide = std::min(most, int(std::lround(wide_)));
    const int open = std::min(most, int(std::lround(out_ * float(wide))));
    const Rect r{cx, y - kSaid / 2, half + 1 + open, kSaid};
    draw_growing_panel(app, c, r, kCat + kMostWide + 24, true);
    if (now_->level && out_ > 0.9f && close_ <= 0) draw_light(app, c, r, app.look.panel(), rgb(0xffc61a), app.look.accent, 0.85f);
    const Rect before = c.clip();
    c.set_clip(intersect(before, {cx + half + 2, r.y + 1, r.right() - 2 - cx - half - 2, r.h - 2}));
    const int x = cx + half + 8, room = wide - 9 - 13;
    const float turn = was_ ? ease_out(std::min(1.f, since_ / kTurn)) : 1;
    if (was_ && turn < 1) draw_news(app, c, *was_, x, y - int(std::lround(turn * float(kSaid))), room, 9, 0);
    draw_news(app, c, *now_, x, y + int(std::lround((1 - turn) * float(kSaid))), room, since_, was_ ? 0 : int(std::lround((1 - ease_out(std::min(1.f, open_ / (kOpen * 0.8f)))) * float(half + 18))));
    c.set_clip(before);
    if (!now_->level) return;
    const Color colors[] = {rgb(0xffc61a), brand::cream, app.look.accent, app.look.accent_to};
    draw_sparks(c, x + 10, y, since_ - 0.3f, 26, 52, colors, 4), draw_sparks(c, cx, y, since_ - 0.55f, 16, 40, colors, 4);
}

int PlayerBubble::friends_end(const App& app, int room, std::vector<std::pair<int, const Seat*>>* sit) const {
    float end = float(kCat / 2);
    const bool all = int(seats_.size()) * kStep <= room;
    for (const Seat& s : seats_) {
        const float in = s.here ? ease_back(s.in / kJoin, app.look.bounce) : ease_out(s.in / kJoin);
        if (int(end) - kCat / 2 + kStep > room - (all ? 0 : 16)) break;
        if (sit) sit->push_back({int(std::lround((end + 4 + float(kFriend / 2)) * (s.handed && s.here ? 1 : in))), &s});
        end += float(kStep) * std::min(1.f, in);
    }
    return int(std::lround(end));
}

// Button to write to the party over a game (PartyOverlay), after the one of the player page. Below
// everything if there is no room.
void PlayerBubble::draw_talk(App& app, Canvas& c, int x, int y) {
    const Theme& t = app.theme();
    const Act act = app.input.using_gamepad() ? Act::View : Act::Chat;
    const int key = key_width(app, act);
    const std::string text = tr("falar com a party", "talk to the party");
    if (x + 13 + key + 19 + Canvas::text_width(text) > c.w() - 8) x = left_x(c.w()) - kCat / 2, y += kCat / 2 + 13;
    else c.fill({x + 2, y - 8, 1, 17}, t.panel_light), x += 11;
    const Rect all{x - 3, y - 10, key + 23 + Canvas::text_width(text), 20};
    const bool under = app.spots.button(c, all, act);
    draw_key(app, c, act, x, y - 6);
    c.mask(mask::chat, 7, x + key + 6, y - 3, under ? app.look.accent : mix(t.dim, t.text, 0.35f));
    c.text(x + key + 19, y - 2, text, under ? app.look.accent : t.text);
}

void PlayerBubble::draw(App& app, Canvas& c) {
    drawn_ = true;
    if (here_ <= 0 || app.player_page.is_seen()) return;
    const Theme& t = app.theme();
    const int y = kY - int(std::lround((1 - down()) * float(kY + kCat / 2 + 6)));
    int cx = left_x(c.w());
    if (up_ < 0.35f) cx += int(std::lround(std::sin(up_ * 55) * 2 * (1 - up_ / 0.35f)));
    const bool home = app.screen().player(), named = home || app.dock.is_seen(), button = home || app.dock.is_open();
    const int half = kCat / 2, key = key_width(app, Act::Notices), limit = home ? clock_rect(app, c.w() - left_x(c.w()) + half).x - 10 : c.w() - 8;
    const int room = limit - cx - half - key - 8;
    const bool seated = (named || (app.on("play") && app.settings.in_game == InGame::Always)) && !app.party_overlay.shows();
    const float shut = 1 - std::clamp(out_ * 2, 0.f, 1.f);
    std::vector<std::pair<int, const Seat*>> sit;
    // Draw it first, or its glass would blur the friends coming back.
    if (close_ > 0) draw_said(app, c, cx, y);
    const int end = friends_end(app, seated ? room : 0, seated ? &sit : nullptr);
    if (shut > 0)
        for (size_t i = sit.size(); i-- > 0;) {
            if (handing() && sit[i].second->who.id == now_->from->id) continue;
            const float hop = sit[i].second->handed ? 0 : std::sin(std::clamp(sit[i].second->in / kJoin, 0.f, 1.f) * 3.14159f) * 5;
            draw_friend(app, c, cx + int(std::lround(float(sit[i].first) * shut)), y - int(std::lround(hop)), kFriend, sit[i].second->who);
        }
    int x = cx + end + 7;
    if (const size_t more = seats_.size() - sit.size(); more && seated && room >= 16 && shut > 0) {
        const std::string text = "+" + std::to_string(more);
        c.text(x - 2, y - 2, text, see_through(t.text, shut)), x += Canvas::text_width(text) + 4;
    }
    if (named && shut > 0) {
        const std::string level = level_text(level_of(int(std::lround(shown_xp()))));
        const int width = std::min(limit - x - key - 18, std::max(Canvas::text_width(app.settings.player), Canvas::text_width(level, Font::Thin)));
        if (width > 24) {
            c.fill({x + 1, y - 8, 1, 17}, see_through(t.panel_light, shut));
            c.text(x + 10, y - 6, ellipsis(app.settings.player, width), see_through(t.text, shut));
            c.text(x + 10, y + 3, ellipsis(level, width, Font::Thin), see_through(t.dim, shut), Font::Thin);
            x += 10 + width + 8;
        }
    }
    if (button && shut > 0.5f && x + key <= limit) {
        draw_key(app, c, Act::Notices, x, y - 6);
        x += key + 6;
        for (const bool letters : {false, true}) {
            const int many = letters ? count_ : messages_;
            const std::string count = many > 9 ? "9+" : std::to_string(many);
            const int w = 12 + Canvas::text_width(count);
            if (!named || !many || x + w > limit) continue;
            const float since = float(app.time - (letters ? counted_ : wrote_));
            const int swing = since < 0.9f ? int(std::lround(std::sin(since * 24) * 2 * (1 - since / 0.9f))) : 0;
            c.mask(letters ? mask::bell : mask::chat, 7, x + swing, y - 4, brand::orange);
            c.text(x + 12, y - 2, count, brand::orange), x += w + 7;
        }
    }
    const int page = x;
    if (shut > 0.5f && app.party_overlay.offers(app)) draw_talk(app, c, x, y);
    if (close_ <= 0) draw_said(app, c, cx, y);
    if (handing()) {
        const auto to = std::find_if(sit.begin(), sit.end(), [&](const auto& one) { return one.second->who.id == now_->from->id; });
        const float k = ease_out(std::min(1.f, close_ / kClose)), from = float(half + 18), there = to == sit.end() ? 0.f : float(to->first);
        draw_friend(app, c, cx + int(std::lround(from + (there - from) * k)), y, to == sit.end() ? 21 : 21 + 2 * int(std::lround(k * float((kFriend - 21) / 2))), *now_->from, to != sit.end() && k > 0.8f);
    }
    draw_me(app, c, cx, y, kCat);
    if (button) app.spots.button(c, {cx - half - 2, y - half - 2, std::max(kCat, page - cx + half) + 4, kCat + 4}, Act::Notices);
}

}  // namespace catui
