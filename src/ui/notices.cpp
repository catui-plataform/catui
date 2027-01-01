#include "ui/notices.hpp"

#include <algorithm>
#include <cmath>

#include "core/haptics.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr int kMost = 50;
static constexpr float kPopIn = 0.45f, kPopOut = 0.32f;
static constexpr int kWonW = 232;  // Of an achievement, which has more to say.
static constexpr int kPopW = 196, kPopH = 42, kPopGap = 6, kPopMost = 3, kEdge = 6;
// Pixels before a press becomes a drag, and to leave when released. Pixels per second of a flick, and when leaving.
static constexpr float kSlop = 6, kPull = 56, kFlick = 350, kThrow = 1600;
static constexpr Color kGold = rgb(0xffc61a);

NoticeKind notice_kind(std::string_view name) {
    if (name == "invite") return NoticeKind::Invite;
    if (name == "update") return NoticeKind::Update;
    if (name == "alert") return NoticeKind::Alert;
    if (name == "achievement") return NoticeKind::Achievement;
    if (name == "mastery") return NoticeKind::Mastery;
    if (name == "download") return NoticeKind::Download;
    if (name == "cloud") return NoticeKind::Cloud;
    return NoticeKind::Message;
}

const char* notice_sound(NoticeKind k) {
    switch (k) {
        case NoticeKind::Message: case NoticeKind::Invite: return "friend";
        case NoticeKind::Alert: return "alert";
        case NoticeKind::Achievement: return "achievement";
        case NoticeKind::Mastery: return "mastery";
        default: return "notice";
    }
}

Color notice_color(NoticeKind k) {
    switch (k) {
        case NoticeKind::Invite: case NoticeKind::Mastery: case NoticeKind::Cloud: return brand::green;
        case NoticeKind::Update: return brand::orange;
        case NoticeKind::Download: return rgb(0x3fa9f5);
        case NoticeKind::Alert: return rgb(0xf0506e);
        case NoticeKind::Achievement: return kGold;
        default: return rgb(0x4a9cf0);
    }
}

static const char* label_of(NoticeKind k) {
    switch (k) {
        case NoticeKind::Invite: return tr("convite", "invite");
        case NoticeKind::Update: return tr("atualização", "update");
        case NoticeKind::Download: return tr("download", "download");
        case NoticeKind::Cloud: return tr("nuvem", "cloud");
        case NoticeKind::Alert: return tr("aviso", "warning");
        case NoticeKind::Achievement: return tr("conquista", "achievement");
        case NoticeKind::Mastery: return tr("100% completo", "100% complete");
        default: return tr("mensagem", "message");
    }
}
const char* corner_name(int corner) {
    switch (Corner(corner)) {
        case Corner::BottomLeft: return tr("embaixo à esquerda", "bottom left");
        case Corner::TopRight: return tr("em cima à direita", "top right");
        case Corner::TopLeft: return tr("em cima à esquerda", "top left");
        case Corner::BottomCenter: return tr("embaixo no centro", "bottom center");
        case Corner::TopCenter: return tr("em cima no centro", "top center");
        default: return tr("embaixo à direita", "bottom right");
    }
}

// Icons are defined as shapes, so they stay sharp at any size.
namespace sign {
static bool box(float x, float y, float cx, float cy, float w, float h) { return std::fabs(x - cx) <= w && std::fabs(y - cy) <= h; }
static bool disc(float x, float y, float cx, float cy, float rx, float ry) { return (x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry) <= 1; }
static bool talk(float x, float y) { return disc(x, y, 0, -0.12f, 0.62f, 0.46f) || (y > 0.1f && y < 0.62f && x > -0.46f && x + 0.46f < 0.62f - y); }
static bool down(float x, float y) { return box(x, y, 0, -0.3f, 0.13f, 0.3f) || (y >= -0.05f && y < 0.42f && std::fabs(x) < 0.47f - y) || box(x, y, 0, 0.62f, 0.5f, 0.07f); }
static bool bang(float x, float y) { return box(x, y, 0, -0.22f, 0.14f, 0.42f) || disc(x, y, 0, 0.52f, 0.15f, 0.15f); }
static bool cloud(float x, float y) { return disc(x, y, -0.38f, 0.16f, 0.3f, 0.3f) || disc(x, y, 0.02f, -0.1f, 0.4f, 0.4f) || disc(x, y, 0.42f, 0.18f, 0.28f, 0.28f) || box(x, y, 0.02f, 0.24f, 0.4f, 0.22f); }
}  // namespace sign
static Shape shape_of(NoticeKind k) {
    switch (k) {
        case NoticeKind::Invite: return icon::person;
        case NoticeKind::Update: case NoticeKind::Download: return sign::down;
        case NoticeKind::Alert: return sign::bang;
        case NoticeKind::Cloud: return sign::cloud;
        case NoticeKind::Achievement: case NoticeKind::Mastery: return icon::cup;
        default: return sign::talk;
    }
}

void draw_notice_sign(App& app, Canvas& c, const Rect& r, NoticeKind kind) { draw_place_icon(app, c, r, notice_color(kind), shape_of(kind)); }

void draw_envelope(Canvas& c, int x, int y, Color seal, bool open) {
    const Color paper = brand::cream, fold = mix(brand::cream, brand::ink, 0.32f), inside = mix(brand::cream, brand::ink, 0.14f);
    if (open) {
        for (int row = 0; row < 5; ++row) {
            const int half = (row + 1) * 7 / 5;
            c.fill({x + 7 - half, y - 5 + row, 2 * half + 1, 1}, row == 0 ? fold : inside);
        }
        c.fill({x + 3, y - 3, 9, 5}, rgb(0xffffff));
        c.fill({x + 5, y - 1, 5, 1}, fold);
    }
    c.fill_round({x, y, 15, 11}, fold, 1);
    c.fill({x + 1, y + 1, 13, 9}, paper);
    for (int i = 0; i < 7; ++i) {
        const int down = open ? 9 - i * 4 / 6 : 1 + i * 5 / 6;
        c.fill({x + 1 + i, y + down, 1, 1}, fold), c.fill({x + 13 - i, y + down, 1, 1}, fold);
    }
    if (!open) {
        c.fill_round({x + 5, y + 4, 5, 4}, seal, 1);
        c.fill({x + 6, y + 5, 1, 1}, mix(seal, rgb(0xffffff), 0.5f));
    }
}

void draw_sparks(Canvas& c, int cx, int cy, float time, int count, float reach, const Color* colors, int ncolors) {
    for (int i = 0; i < count; ++i) {
        const float seed = std::fabs(std::fmod(std::sin(float(i) * 12.9898f) * 43758.5453f, 1.f));
        const float lasts = 0.55f + 0.45f * seed, t = time / lasts;
        if (t <= 0 || t >= 1) continue;
        const float angle = float(i) * 2.39996f + seed, far = reach * (0.45f + 0.55f * seed) * ease_out(t);
        const int x = cx + int(std::lround(std::cos(angle) * far)), y = cy + int(std::lround(std::sin(angle) * far * 0.8f + 14 * t * t));
        const int size = t < 0.55f ? 2 : 1;
        c.fill({x, y, size, size}, colors[i % ncolors]);
    }
}

void Notices::push(App& app, NoticeKind kind, std::string title, std::string text, std::optional<Friend> from, std::string code) {
    // Only keep the latest invite of each person.
    if (kind == NoticeKind::Invite && from) std::erase_if(all_, [&](const Notice& n) { return n.kind == kind && n.from && n.from->id == from->id && (n.code == kAsksFriend) == (code == kAsksFriend); });
    // Replaces the previous one, once the update has been downloaded.
    if (code == kNewVersion) std::erase_if(all_, [](const Notice& n) { return n.code == kNewVersion; });
    all_.insert(all_.begin(), Notice{kind, std::move(title), std::move(text), std::move(from), app.time, next_id_, false, std::move(code)});
    coming_.push_back(next_id_++);
    if (int(all_.size()) > kMost) all_.pop_back();
}

void Notices::push_won(App& app, const Achievement& what) {
    push(app, NoticeKind::Achievement, what.title, what.text);
    all_.front().won = what;
}

int Notices::unread() const { return int(std::count_if(all_.begin(), all_.end(), [](const Notice& n) { return !n.read; })); }
void Notices::read(int id) {
    for (Notice& n : all_) n.read |= n.id == id;
}
void Notices::read_all() {
    for (Notice& n : all_) n.read = true;
}
void Notices::unread_all() {
    for (Notice& n : all_) n.read = false;
}
void Notices::take(int id) {
    std::erase_if(all_, [&](const Notice& n) { return n.id == id; });
}

const Notice* Notices::find(int id) const {
    for (const Notice& n : all_)
        if (n.id == id) return &n;
    return nullptr;
}
float Notices::stay(const Notice& n, const App& app) const { return app.look.notice_time + (n.kind == NoticeKind::Mastery ? 2 : 0); }

void Notices::update(App& app, double dt) {
    if (app.screen().outside()) return;  // Wait until a profile is active.
    if (app.player_page.is_open() || app.settings.status == Status::Busy) {
        coming_.clear();
        for (Popup& p : popups_)
            if (const Notice* n = find(p.id)) p.t = std::max(p.t, double(kPopIn + stay(*n, app)));
    }
    for (size_t i = 0; i < popups_.size(); ++i) {
        Popup& p = popups_[i];
        const bool held = p.id == held_;
        if (!held || p.t < kPopIn) p.t += dt;
        if (p.thrown) p.drag += float(p.thrown) * kThrow * float(dt);
        else {
            if (!held) p.drag = follow(p.drag, 0, dt, 14);
            p.slot = follow(p.slot, float(std::count_if(popups_.begin() + long(i) + 1, popups_.end(), [](const Popup& o) { return !o.thrown; })), dt, 14);
        }
    }
    std::erase_if(popups_, [&](const Popup& p) {
        const Notice* n = find(p.id);
        return !n || p.t >= kPopIn + stay(*n, app) + kPopOut || (p.thrown && (still() || p.at.right() < 0 || p.at.x > app.canvas.w()));
    });
    if (coming_.empty() || int(popups_.size()) >= kPopMost || app.time - popped_ < 0.25) return;
    if (const Notice* n = find(coming_.front())) (n->won && !app.settings.achievement_news.sound ? void() : void(app.mixer.sfx(notice_sound(n->kind)))), popups_.push_back({n->id}), popped_ = app.time;
    coming_.pop_front();
}

bool Notices::opens_updates(App& app, const Notice& n) {
    return n.code == kNewVersion && app.leads_mouse() && !app.on("loading") && !app.screen().busy() && !app.screen().typing();
}

void Notices::choose(App& app, int id) {
    const Notice* n = find(id);
    if (!n) return;
    app.input.by_mouse();
    if (opens_updates(app, *n)) read(id), app.mixer.sfx("ok"), app.open_settings("system", "updates");
    else if (app.screen().player() || app.dock.is_open()) app.input.click(Act::Notices);
}

bool Notices::hold(App& app, double dt) {
    Input& in = app.input;
    const Mouse m = app.mouse();
    auto card = [&](auto fits) {
        const auto it = std::find_if(popups_.begin(), popups_.end(), fits);
        return it == popups_.end() ? nullptr : &*it;
    };
    if (in.clicked & 1) {
        held_ = -1;
        const int x = int(std::floor(m.from_x)), y = int(std::floor(m.from_y));
        const Popup* p = m.touch || (in.pointer && app.screen().pointer())
                             ? card([&](const Popup& o) { return !o.thrown && x >= o.at.x && y >= o.at.y && x < o.at.right() && y < o.at.bottom(); }) : nullptr;
        if (p) held_ = p->id, pulled_ = false, held_from_ = p->drag, last_x_ = m.from_x, speed_ = 0;
    }
    if (held_ < 0 && !in.taken) return false;
    in.take();
    Popup* const p = card([&](const Popup& o) { return o.id == held_; });
    if (!p) return held_ = -1, true;
    pulled_ |= std::hypot(m.x - m.from_x, m.y - m.from_y) > kSlop;
    if (pulled_) p->drag = held_from_ + m.x - m.from_x;
    if (dt > 0) speed_ += ((m.x - std::exchange(last_x_, m.x)) / float(dt) - speed_) * 0.4f;
    if (in.taken) return true;
    const int id = std::exchange(held_, -1);
    if (!pulled_) return choose(app, id), true;
    if (std::fabs(p->drag) < kPull && (std::fabs(speed_) < kFlick || speed_ * p->drag < 0)) return true;
    p->thrown = p->drag < 0 ? -1 : 1, app.mixer.sfx("back");
    if (m.touch) haptics::play(haptics::Feel::Press, app.settings.vibration);
    return true;
}

void Notices::draw(App& app, Canvas& c) {
    app.input.top_areas.clear();
    const Corner corner = Corner(app.settings.notice_corner);
    const bool center = corner == Corner::BottomCenter || corner == Corner::TopCenter, right = corner == Corner::BottomRight || corner == Corner::TopRight;
    const bool bottom = corner == Corner::BottomRight || corner == Corner::BottomLeft || corner == Corner::BottomCenter;
    const int foot = c.h() - kEdge - kPopH, head = kEdge + (corner == Corner::TopLeft ? app.player_bubble.under() : 0);
    const float scale = float(app.window_h) / float(c.h());
    for (Popup& p : popups_) {
        const Notice* n = find(p.id);
        if (!n) continue;
        const int w = std::min(n->won ? kWonW : kPopW, c.w() - 16);
        const float t = float(p.t), stay = this->stay(*n, app);
        const float in = ease_back(std::clamp(t / kPopIn, 0.f, 1.f), app.look.bounce);
        const float out = 1 - std::pow(1 - std::clamp((t - kPopIn - stay) / kPopOut, 0.f, 1.f), 2.f);
        const float away = (1 - in) + out * out;
        const int dx = center ? 0 : int(std::lround(away * float(w + kEdge + 12))), dy = center ? int(std::lround(away * float(kPopH + kEdge + 12))) : 0;
        const int lift = int(std::lround(p.slot * float(kPopH + kPopGap)));
        const int x = center ? (c.w() - w) / 2 : right ? c.w() - kEdge - w + dx : kEdge - dx;
        const Rect at{x + int(std::lround(p.drag)), bottom ? foot - lift + dy : head + lift - dy, w, kPopH};
        p.at = at;
        if (!p.thrown) app.input.top_areas.push_back({int(float(at.x) * scale), int(float(at.y) * scale), int(float(at.w) * scale), int(float(at.h) * scale)});
        // The presses are handled by hold(), this only covers what is behind.
        if (opens_updates(app, *n) || app.screen().player() || app.dock.is_open()) app.spots.add(c, at, nullptr, [id = n->id](App& app) { app.notices.choose(app, id); });
        else app.spots.cover(c, at);
        app.spots.roll(c, at, nullptr);
        draw_card(app, c, *n, at, t, 1 - std::clamp((t - kPopIn) / stay, 0.f, 1.f));
    }
}

void Notices::draw_card(App& app, Canvas& c, const Notice& n, const Rect& r, float t, float life) {
    const Theme& th = app.theme();
    const Color color = notice_color(n.kind);
    const bool won = n.kind == NoticeKind::Achievement || n.kind == NoticeKind::Mastery, all = n.kind == NoticeKind::Mastery;
    draw_panel(app, c, r, true);
    if (all) draw_light(app, c, r, app.look.panel(), kGold, brand::green, 0.85f);

    const int icon = 26, cx = r.x + 8 + icon / 2, cy = r.cy();
    const float pop = ease_back(std::clamp((t - (won ? 0.26f : 0.12f)) / 0.3f, 0.f, 1.f), app.look.bounce);
    if (const int size = int(std::lround(float(icon) * pop)); size >= 6) {
        if (n.from && size >= 19) draw_friend(app, c, cx, cy, size | 1, *n.from, false);
        else if (n.won) draw_badge(app, c, {cx - size / 2 - 1, cy - size / 2 - 1, size + 2, size + 2}, *n.won);
        else if (!n.from) draw_notice_sign(app, c, {cx - size / 2, cy - size / 2, size, size}, n.kind);
    }

    const int x = r.x + 42, room = r.right() - 10 - x;
    c.text(x, r.y + 8, ellipsis(label_of(n.kind), room, Font::Thin), all ? brand::green : color, Font::Thin);
    if (n.won) {
        const std::string points = "+" + std::to_string(n.won->points);
        c.text(r.right() - 10 - Canvas::text_width(points), r.y + 8, points, color);
    }
    c.text(x, r.y + 17, ellipsis(n.title, room), th.text);
    c.text(x, r.y + 27, ellipsis(n.text, room, Font::Thin), th.dim, Font::Thin);
    if (life > 0 && !all) c.fill({r.x + 10, r.bottom() - 3, int(float(r.w - 20) * life), 1}, mix(color, th.panel, 0.35f));

    if (!won) return;
    const float burst = t - 0.4f;
    if (burst > 0 && burst < 0.6f) {
        static const Image flash = [] {
            Image out(72, 72);
            for (int y = 0; y < 72; ++y)
                for (int x = 0; x < 72; ++x) {
                    const float d = std::hypot(float(x) - 35.5f, float(y) - 35.5f) / 36, a = std::clamp(1 - d, 0.f, 1.f);
                    out.at(x, y) = see_through(mix(kGold, brand::cream, a * a), a * a * a);
                }
            return out;
        }();
        c.blend(flash, cx - 36, cy - 36, (all ? 0.9f : 0.5f) * (1 - ease_out(burst / 0.6f)));
    }
    if (all && burst > 0 && burst < 0.5f) {
        const float k = ease_out(burst / 0.5f), radius = 8 + 38 * k;
        const int dots = 44, every = burst < 0.25f ? 1 : 2;
        for (int i = 0; i < dots; i += every) {
            const float a = float(i) / float(dots) * 6.2832f;
            c.fill({cx + int(std::lround(std::cos(a) * radius)), cy + int(std::lround(std::sin(a) * radius * 0.8f)), 1, 1}, i % 4 ? kGold : brand::cream);
        }
    }
    static const Color gold[] = {kGold, brand::cream, brand::orange}, complete[] = {kGold, brand::green, brand::cream, rgb(0xb8f06a)};
    if (all) draw_sparks(c, cx, cy, burst, 34, 58, complete, 4), draw_sparks(c, cx, cy, burst - 0.35f, 14, 34, complete, 4);
    else draw_sparks(c, cx, cy, burst, 12, 30, gold, 3);
}

}  // namespace catui
