#include "ui/player_order.hpp"

#include <algorithm>
#include <cmath>

#include "ui/app.hpp"
#include "ui/pad_preview.hpp"

namespace catui {
namespace {

// Id and index of each controller, since identical ones share the same id.
std::vector<std::string> keys_of(const std::vector<Controller>& pads) {
    std::vector<std::string> out;
    std::map<std::string, int> seen;
    for (const Controller& p : pads) out.push_back(p.id + "#" + std::to_string(seen[p.id]++));
    return out;
}

float glide(float from, float to, double dt, float speed) {
    const float next = to + (from - to) * std::exp(-speed * float(dt));
    return std::fabs(next - to) < 0.01f ? to : next;
}

}  // namespace

void PlayerOrder::start(App&) { focus_ = 0, held_ = -1, at_.clear(), hop_.clear(), light_ = {}, lift_ = 0, moved_ = 1; }

void PlayerOrder::keep(App& app, const std::vector<std::string>& ids) {
    app.settings.pad_order = ids, app.settings.controls(app.input), app.settings.save();
}

void PlayerOrder::carry(App& app, int to) {
    std::vector<std::string> ids;
    for (const Controller& p : app.input.controllers()) ids.push_back(p.id);
    std::swap(ids[size_t(held_)], ids[size_t(to)]);
    keep(app, ids);
    held_ = focus_ = to, moved_ = 0;
}

OwnPage::Went PlayerOrder::act(App& app, Act a) {
    const std::vector<Controller> pads = app.input.controllers();
    const int n = std::min(int(pads.size()), kPlayers);
    std::vector<std::string> ids;
    for (const Controller& p : pads) ids.push_back(p.id);
    if (a == Act::Back) {
        app.mixer.sfx("back");
        if (held_ < 0) return Went::Back;
        keep(app, before_);
        held_ = -1;
        return Went::Stay;
    }
    if (a == Act::Left || a == Act::Right || a == Act::Up || a == Act::Down) {
        const int way = a == Act::Right ? 1 : a == Act::Left ? -1 : a == Act::Down ? 2 : -2;
        const int from = held_ >= 0 ? held_ : focus_;
        if (std::abs(way) == 2 && (from + way < 0 || from + way >= (held_ >= 0 ? n : kPlayers))) return app.mixer.sfx("back"), Went::Stay;
        if (held_ >= 0) {
            const int to = std::clamp(held_ + way, 0, n - 1);
            if (to == held_) return app.mixer.sfx("back"), Went::Stay;
            carry(app, to);
        } else {
            const int to = std::clamp(focus_ + way, 0, kPlayers - 1);
            if (to == focus_) return Went::Stay;
            focus_ = to;
        }
        app.mixer.sfx("nav");
        return Went::Stay;
    }
    if (a == Act::Notices) {
        const std::vector<std::string> keys = keys_of(pads);
        for (size_t i = 0; i < pads.size(); ++i)
            if (pads[i].pressing) hop_[keys[i]] = time_;
        app.mixer.sfx("nav");
        return Went::Stay;
    }
    if (a != Act::Ok) return Went::Stay;
    if (held_ >= 0) {
        held_ = -1;
        app.mixer.sfx("ok");
    } else if (focus_ < n) {
        held_ = focus_, before_ = ids;
        app.mixer.sfx("open");
    } else {
        app.mixer.sfx("back");
        app.alert(tr("ligue um controle e ele chega aqui", "connect a controller and it comes here"));
    }
    return Went::Stay;
}

void PlayerOrder::update(App& app, double dt) {
    time_ += float(dt), moved_ += float(dt);
    const std::vector<std::string> keys = keys_of(app.input.controllers());
    if (held_ >= int(keys.size())) held_ = -1;  // It was disconnected while being moved.
    std::map<std::string, Spot> now;
    for (int i = 0; i < int(keys.size()); ++i) {
        const auto it = at_.find(keys[size_t(i)]);
        const Spot to = spot(i);
        now[keys[size_t(i)]] = it == at_.end() ? to : Spot{glide(it->second.x, to.x, dt, 16), glide(it->second.y, to.y, dt, 16)};
    }
    at_ = std::move(now);
    light_ = {glide(light_.x, spot(focus_).x, dt, 18), glide(light_.y, spot(focus_).y, dt, 18)};
    lift_ = glide(lift_, held_ >= 0 ? 1.f : 0.f, dt, 18);
}

void PlayerOrder::draw(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const std::vector<Controller> pads = app.input.controllers();
    const std::vector<std::string> keys = keys_of(pads);
    const int n = std::min(int(pads.size()), kPlayers);
    c.text_center(r.cx(), r.y + 1, ellipsis(tr("pegue um controle e leve-o ao lugar de quem vai jogar", "pick a controller up and take it to who will play"), r.w), t.dim);
    const int gap = 8, top = r.y + 14, w = (r.w - gap) / 2, h = (r.bottom() - top - gap) / 2;
    const bool wide = w >= 150;
    auto slot = [&](const Spot& at) { return Rect{r.x + int(std::lround(at.x * float(w + gap))), top + int(std::lround(at.y * float(h + gap))), w, h}; };

    for (int i = 0; i < kPlayers; ++i) {
        const Rect s = slot(spot(i));
        draw_panel(app, c, s);
        const bool taken = i < n;
        app.spots.add(c, s, [this, i, n](App& app) {
            if (held_ >= 0 ? i >= n || i == held_ : i == focus_) return;
            if (held_ >= 0) carry(app, i);
            else focus_ = i;
            app.mixer.sfx("nav");
        });
        if (taken) c.fill_round(s.grown(-1), see_through(player_color(i), 0.07f), std::max(0, app.look.panel() - 1));
        const std::string name = "P" + std::to_string(i + 1);
        const Rect badge{s.x + 8, s.y + 8, 34, 17};
        c.fill_round(badge, taken ? player_color(i) : mix(t.panel, t.dim, 0.35f), std::max(2, app.look.key()));
        c.text_center(badge.cx(), badge.y + 4, name, taken ? brand::ink : t.panel, Font::Big);
        if (!taken) {
            c.text_center(s.cx(), s.cy() - 3, tr("vazio", "empty"), t.dim);
            c.text_center(s.cx(), s.cy() + 8, ellipsis(tr("ligue um controle", "connect a controller"), s.w - 8), t.dim, Font::Thin);
        }
    }
    std::vector<int> order;
    for (int i = 0; i < n; ++i)
        if (i != held_) order.push_back(i);
    if (held_ >= 0) order.push_back(held_);
    for (const int i : order) {
        const Controller& pad = pads[size_t(i)];
        const auto at = at_.find(keys[size_t(i)]);
        const Rect s = slot(at == at_.end() ? spot(i) : at->second);
        const int up = i == held_ ? int(std::lround(lift_ * 6)) : 0;
        int hop = 0;
        if (const auto since = hop_.find(keys[size_t(i)]); since != hop_.end() && time_ - since->second < 0.5f)
            hop = int(std::lround(std::fabs(std::sin((time_ - since->second) / 0.5f * 2 * 3.14159f)) * 7));
        const int size = wide && pad_still(app, pad.kind, 96).h <= h - 24 ? 96 : 64;
        const float keys_q = wide ? 1.5f : w >= 80 ? 1.f : 0.75f;
        const int art_h = pad.keyboard ? int(24 * keys_q) : pad_still(app, pad.kind, size).h;
        const int from = wide ? s.y + 4 : s.y + 27, ay = from + (s.bottom() - 16 - from - art_h) / 2 - up - hop;
        const int cx = s.cx() + (wide && pad.keyboard ? 8 : 0);
        if (pad.keyboard) draw_keyboard(app, c, cx, ay + art_h / 2, keys_q, false);
        else c.blend(pad_still(app, pad.kind, size), s.cx() - size / 2, ay);
        c.text_center(s.cx(), s.bottom() - 12 - up, ellipsis(pad.name, s.w - 12), t.text, Font::Thin);
        if (const std::string kind = pad.keyboard ? "" : pad.kind == PadKind::PlayStation ? "ps" : name_of(pad.kind); wide) c.text(s.right() - 9 - Canvas::text_width(kind, Font::Thin), s.y + 11 - up, kind, t.dim, Font::Thin);
    }
    const Rect lit = slot(light_);
    draw_focus(app, c, held_ >= 0 ? lit.moved(0, -int(std::lround(lift_ * 2))) : lit, app.look.panel());
}

std::vector<Hint> PlayerOrder::hints(App& app) const {
    if (held_ >= 0) return {{Act::Left, tr("levar", "carry")}, {Act::Ok, tr("soltar", "put down")}, {Act::Back, tr("desfazer", "undo")}};
    std::vector<Hint> out{{Act::Left, tr("escolher", "choose")}};
    if (focus_ < int(app.input.controllers().size())) out.push_back({Act::Ok, tr("pegar", "pick up")});
    out.push_back({Act::Notices, tr("qual é qual", "which is which")});
    out.push_back({Act::Back, tr("voltar", "back")});
    return out;
}

}  // namespace catui
