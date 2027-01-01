#include "ui/debug.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ui/widgets.hpp"

namespace catui {

static Color from_hsv(float h, float s, float v) {
    auto part = [&](float n) {
        float k = std::fmod(n + h * 6, 6.f);
        return uint32_t(std::lround(255 * (v - v * s * std::clamp(std::min(k, 4 - k), 0.f, 1.f))));
    };
    return 0xff000000u | part(5) | part(3) << 8 | part(1) << 16;
}
static void to_hsv(Color c, float* out) {
    const float r = float(c & 255) / 255, g = float(c >> 8 & 255) / 255, b = float(c >> 16 & 255) / 255;
    const float most = std::max({r, g, b}), range = most - std::min({r, g, b});
    float h = 0;
    if (range > 0) h = most == r ? (g - b) / range : most == g ? 2 + (b - r) / range : 4 + (r - g) / range;
    out[0] = (h < 0 ? h + 6 : h) / 6, out[1] = most > 0 ? range / most : 0, out[2] = most;
}

void Debug::toggle(App& app) {
    open_ = !open_, held_ = kNothing;
    if (!open_) return;
    to_hsv(app.look.accent, hsv_[0]), to_hsv(app.look.accent_to, hsv_[1]);
    const std::vector<Tab> all = tabs(app);
    int tall = 0;
    for (const Tab& t : all) tall = std::max(tall, int(t.rows.size()) * 14 + 22 + (int(t.actions.size()) + 1) / 2 * 17 + 4);
    if (!box_.w) box_ = {12, 12, 312, 0};
    box_.h = 28 + std::max(int(all.size()) * 16, tall) + 6;
}

std::vector<Debug::Tab> Debug::tabs(App& app) {
    App* a = &app;
    std::vector<Tab> all;
    for (int i = 0; i < int(LookTab::Count); ++i) all.push_back({name_of(LookTab(i)), {}});

    const Look& original = app.settings.shipped;
    float first[2][3];
    to_hsv(original.accent, first[0]), to_hsv(original.accent_to, first[1]);
    const char* parts[] = {tr("matiz", "hue"), tr("saturação", "vivid"), tr("brilho", "light")};
    for (int which = 0; which < 2; ++which)
        for (int part = 0; part < 3; ++part) {
            auto with = [this, which, part](float v) {
                float p[3] = {hsv_[which][0], hsv_[which][1], hsv_[which][2]};
                p[part] = v;
                return part ? from_hsv(p[0], p[1], p[2]) : from_hsv(v, 1, 1);
            };
            all[size_t(LookTab::Focus)].rows.push_back({std::string(tr("cor ", "colour ")) + (which ? "2 " : "1 ") + parts[part], hsv_[which][part], first[which][part], 0, 1, [this, a, which, part](float v) {
                hsv_[which][part] = v;
                // Changes both the defaults and the current look.
                (which ? a->settings.defaults.accent_to : a->settings.defaults.accent) =
                    (which ? a->look.accent_to : a->look.accent) = from_hsv(hsv_[which][0], hsv_[which][1], hsv_[which][2]);
            }, with});
        }
    for (const LookSetting& s : look_settings())
        all[size_t(s.tab)].rows.push_back({tr(s.pt, s.en), app.look.*s.value, original.*s.value, s.least, s.most, [a, &s](float v) { a->settings.defaults.*s.value = a->settings.look.*s.value = v, a->wear_look(); }, nullptr});
    all[size_t(LookTab::Alert)].actions = {{tr("chamar o alerta", "call the alert"), [a] { a->alert(tr("isso é um alerta", "this is an alert")); }}};
    all[size_t(LookTab::General)].actions = {{tr("iidb falso", "fake iidb"), [a] { a->library.fake_media(12); }},
                                              {std::string(tr("testar o hardcore: ", "try hardcore: ")) + (Achievements::trying ? tr("sim", "yes") : tr("não", "no")), [] { Achievements::trying = !Achievements::trying; }, 0, true},
                                              {tr("100 saves falsos", "100 fake saves"), [a] { a->fake_saves = !a->fake_saves; }, 0, true}};
    all[size_t(LookTab::Home)].actions = {{tr("widgets falsos: lotar ou tirar", "fake widgets: fill or clear"), [a] { a->fake_widgets = !a->fake_widgets; }, 0, true}};
    auto send = [a](NoticeKind kind, const char* title, const char* text) { a->notices.push(*a, kind, title, text); };
    // Colors match the notification sounds. Tests with several or long ones are lilac, tools use
    // the default color.
    auto kind = [send](NoticeKind k, const char* name, const char* title, const char* text) {
        const NoticeKind sounds_as = k == NoticeKind::Invite ? NoticeKind::Message : k;
        return Action{name, [send, k, title, text] { send(k, title, text); }, notice_color(sounds_as)};
    };
    constexpr Color kTest = rgb(0xb48cf0);
    all[size_t(LookTab::Notice)].actions = {
        kind(NoticeKind::Message, tr("mensagem", "message"), tr("mensagem", "message"), tr("bom jogo hoje!", "have a good game today!")),
        kind(NoticeKind::Invite, tr("convite", "invite"), tr("convite de amigo", "friend invite"), tr("ay quer jogar com você", "ay wants to play with you")),
        kind(NoticeKind::Update, tr("atualização", "update"), tr("atualização pronta", "update ready"), tr("catui 1.1 está pronto para instalar", "catui 1.1 is ready to install")),
        kind(NoticeKind::Download, tr("download", "download"), tr("loja", "store"), tr("baixado: snes9x", "downloaded: snes9x")),
        kind(NoticeKind::Cloud, tr("nuvem", "cloud"), tr("saves na nuvem", "cloud saves"), tr("agora em todos os seus aparelhos", "now on all of your devices")),
        kind(NoticeKind::Alert, tr("aviso", "warning"), tr("aviso", "warning"), tr("o servidor volta em 10 min", "the server is back in 10 min")),
        kind(NoticeKind::Achievement, tr("conquista", "achievement"), tr("conquista de teste", "test achievement"), tr("testando as notificações de conquistas", "testing the achievement notifications")),
        kind(NoticeKind::Mastery, tr("jogo 100%", "game 100%"), tr("jogo de teste", "test game"), tr("todas as conquistas desbloqueadas!", "all achievements unlocked!")),
        {tr("cinco seguidas", "five in a row"), [send] {
            for (int i = 0; i < 5; ++i) send(NoticeKind(i % 4), tr("notificação de teste", "test notification"), tr("uma de cinco, uma atrás da outra", "one of five, one after the other"));
        }, kTest},
        {tr("texto longo", "long text"), [send] {
            send(NoticeKind::Message, tr("um título bem comprido para ver onde ele é cortado", "a very long title to see where it is cut"),
                 tr("e um texto ainda maior embaixo dele, que também não cabe e precisa ser cortado", "and an even longer text under it, that does not fit either and must be cut"));
        }, kTest},
        {std::string(tr("canto: ", "corner: ")) + corner_name(app.settings.notice_corner), [a] {
            a->settings.notice_corner = (a->settings.notice_corner + 1) % int(Corner::Count);
            a->settings.save();
        }, 0, true},
        {tr("marcar não lidas", "mark unread"), [a] { a->notices.unread_all(); }, 0, true},
        {tr("limpar tudo", "clear all"), [a] { a->notices.clear(); }, 0, true},
    };
    auto xp = [a](int amount) {
        if (!a->profiles.active()) return a->alert(tr("ninguém está jogando", "nobody is playing"));
        a->profiles.gain(amount);
    };
    auto level_up = [a, xp] {
        if (const Profile* me = a->profiles.active()) {
            const Level l = level_of(me->xp);
            xp(l.need - l.into);
        } else xp(0);
    };
    all[size_t(LookTab::Profile)].actions = {
        {"+10 xp", [xp] { xp(10); }},
        {"+50 xp", [xp] { xp(50); }},
        {tr("subir de nível", "level up"), level_up},
        {"-50 xp", [xp] { xp(-50); }},
        {tr("zerar xp", "reset xp"), [a, xp] {
            if (const Profile* me = a->profiles.active()) xp(-me->xp);
            else xp(0);
        }},
    };
    Tab party{"party", {}};
    auto fake = [a](const char* name, const char* what, Color tint) { return Action{name, [a, what] { a->fake_party(what); }, tint}; };
    constexpr Color kFriends = rgb(0x4a9cf0), kGreen = brand::green;
    party.actions = {fake(tr("amigo entra", "a friend joins"), "join", kGreen), fake(tr("amigo sai", "a friend leaves"), "leave", rgb(0xf0506e)),
                     fake(tr("lotar a party", "fill the party"), "fill", kGreen), fake(tr("esvaziar", "empty it"), "clear", rgb(0xf0506e)),
                     fake(tr("amigo convida", "a friend invites"), "invite", kFriends), fake(tr("amigo fala", "a friend talks"), "say", kFriends),
                     fake(tr("amigo abre jogo", "a friend plays"), "play", kFriends), fake(tr("amigos ocupados", "friends busy"), "busy", kFriends),
                     fake(tr("mudar o ping", "change the ping"), "ping", kFriends),
                     {std::string(tr("eu: ", "me: ")) + status_name(app.settings.status), [a] {
                         a->settings.status = Status((int(a->settings.status) + 1) % int(Status::Count));
                         a->settings.save();
                     }, 0, true},
                     fake(tr("minhas tags", "my tags"), "tags", brand::orange),
                     {tr("ganhar 50 xp", "gain 50 xp"), [xp] { xp(50); }, 0, true}};
    all.push_back(std::move(party));
    Tab people{tr("amigos", "friends"), {}};
    people.actions = {{std::string(tr("de mentira: ", "made up: ")) + (app.pretend.on() ? tr("sim", "yes") : tr("não", "no")), [a] { a->fake_party("people"); }, kGreen, true},
                      fake(tr("me chamar", "call me"), "host", kFriends), fake(tr("trocar jogo", "change game"), "change", kFriends),
                      fake(tr("pedir amizade", "ask to be a friend"), "ask", kFriends), fake(tr("mandar mensagem", "write to me"), "whisper", kFriends),
                      fake(tr("entrar / sair", "come / go"), "away", kFriends)};
    all.push_back(std::move(people));
    return all;
}

void Debug::update(App& app) {
    const Mouse& m = app.mouse();
    const bool pressed = m.down && !was_down_, released = !m.down && was_down_;
    was_down_ = m.down;
    if (!open_ || app.canvas.h() < box_.h) return;
    const int x = int(m.x), y = int(m.y);
    auto on = [&](const Rect& r) { return x >= r.x && y >= r.y && x < r.right() && y < r.bottom(); };
    const std::vector<Tab> all = tabs(app);
    const std::vector<Row>& rows = all[size_t(tab_)].rows;
    auto change = [&](int i, float v) {
        rows[size_t(i)].set(std::clamp(v, rows[size_t(i)].least, rows[size_t(i)].most));
        ++app.settings.look.version, app.wear_look();
    };

    if (pressed && on(box_)) {
        held_ = kWindow, from_x_ = x - box_.x, from_y_ = y - box_.y;
        if (on(close())) return toggle(app);
        const std::vector<Action>& actions = all[size_t(tab_)].actions;
        for (int i = 0; i < int(actions.size()); ++i)
            if (on(action(i, int(actions.size())))) held_ = kButton, actions[size_t(i)].run();
        if (on(reset())) {
            held_ = kButton;
            for (int i = 0; i < int(rows.size()); ++i) change(i, rows[size_t(i)].original);
            app.settings.save_defaults();
        }
        for (int i = 0; i < int(rows.size()); ++i)
            if (on(row(i))) held_ = i;
        for (int i = 0; i < int(all.size()); ++i)
            if (on(tab(i))) tab_ = i, held_ = kButton;
    }
    if (held_ == kWindow) box_.x = x - from_x_, box_.y = y - from_y_;
    const int room = app.canvas.w() - box_.w;
    box_.x = std::clamp(box_.x, std::min(0, room), std::max(0, room)), box_.y = std::clamp(box_.y, 0, std::max(0, app.canvas.h() - box_.h));
    if (held_ >= 0 && held_ < int(rows.size())) {
        const Rect l = line(held_);
        const float t = std::clamp((m.x - float(l.x)) / float(l.w), 0.f, 1.f);
        change(held_, rows[size_t(held_)].least + t * (rows[size_t(held_)].most - rows[size_t(held_)].least));
    }
    if (m.wheel != 0)
        for (int i = 0; i < int(rows.size()); ++i)
            if (on(row(i))) change(i, rows[size_t(i)].value + m.wheel * (rows[size_t(i)].most - rows[size_t(i)].least) / 50), app.settings.save_defaults();
    if (released) {
        if (held_ >= 0) app.settings.save_defaults();
        held_ = kNothing;
    }
}

void Debug::draw(App& app, Canvas& c) {
    if (!open_ || c.h() < box_.h) return;
    const Theme& t = app.theme();
    app.spots.cover(c, box_);
    draw_panel(app, c, box_, true);
    c.text(box_.x + 12, box_.y + 12, "DEBUG", t.dim);
    const std::vector<Tab> all = tabs(app);
    for (int i = 0; i < int(all.size()); ++i) {
        if (i == tab_) draw_button(app, c, tab(i), all[size_t(i)].name, true);
        else c.text_center(tab(i).cx(), tab(i).y + 4, all[size_t(i)].name, t.dim);
    }
    c.fill({box_.x + 71, box_.y + 28, 1, box_.h - 37}, t.panel_light);
    draw_button(app, c, close(), "X");
    const std::vector<Action>& actions = all[size_t(tab_)].actions;
    for (int i = 0; i < int(actions.size()); ++i) {
        const Rect r = action(i, int(actions.size()));
        const Action& it = actions[size_t(i)];
        draw_button(app, c, r, ellipsis(it.name, r.w - 6), !it.plain, it.tint);
    }
    draw_button(app, c, reset(), tr("voltar ao original", "back to the original"));

    const std::vector<Row>& rows = all[size_t(tab_)].rows;
    for (int i = 0; i < int(rows.size()); ++i) {
        const Row& r = rows[size_t(i)];
        const Rect l = line(i);
        const float at = std::clamp((r.value - r.least) / (r.most - r.least), 0.f, 1.f);
        const int knob = l.x + int(at * float(l.w - 1));
        c.text(row(i).x + 2, l.y - 1, r.name, held_ == i ? t.text : t.dim);
        c.fill(l, t.panel_light);
        if (r.color)
            for (int x = 0; x < l.w; ++x) c.fill({l.x + x, l.y, 1, l.h}, r.color(float(x) / float(l.w - 1)));
        else c.fill({l.x, l.y, knob - l.x, l.h}, app.look.accent);
        c.fill({knob - 1, l.y - 2, 3, l.h + 4}, t.text);
        char number[16];
        std::snprintf(number, sizeof number, r.most - r.least > 4 ? "%.1f" : "%.2f", double(r.value));
        c.text(box_.right() - 12 - Canvas::text_width(number), l.y - 1, number, t.text);
    }
}

}  // namespace catui
