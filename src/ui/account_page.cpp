#include "ui/account_page.hpp"

#include <SDL3/SDL_clipboard.h>

#include <algorithm>
#include <cmath>
#include <ctime>

#include "ui/widgets.hpp"

namespace catui {

static const char* const kDoor[7] = {"####.....", "#.....#..", "#......#.", "#..######", "#......#.", "#.....#..", "####....."};
static const char* const kAsk[7] = {"...###...", "..#...#..", "......#..", "....##...", "....#....", ".........", "....#...."};
static bool is_secret(int field) { return field >= 2; }
static constexpr float kTurn = 0.36f;

std::string rename_wait_text(const Account& of) {
    const int wait = of.rename_wait(), hours = (wait + 3599) / 3600, days = (hours + 23) / 24;
    if (!wait) return "";
    return tr("em ", "in ") + (hours <= 24 ? std::to_string(hours) + " h" : std::to_string(days) + tr(" dias", " days"));
}

std::vector<AccountPage::Row> AccountPage::rows(const App& app) const {
    if (at_ != At::Form) return {{Item::Submit}};
    std::vector<Row> all;
    auto fields = [&](std::initializer_list<Field> some) { for (const Field f : some) all.push_back({Item::Field, f}); };
    switch (want_) {
        case Want::Make: all.push_back({Item::Tabs}), fields({Name, Password, Again}); break;
        case Want::Recover: fields({Name, Code, Password, Again}); break;
        case Want::Change: app.account.password ? fields({Old, Password, Again}) : fields({Password, Again}); break;
        case Want::Name: fields({Name}); break;
        case Want::Tie: fields({Password}); break;
        case Want::Delete:
            if (app.account.password) fields({Password});
            break;
        case Want::Rename: app.account.password ? fields({Name, Password}) : fields({Name}); break;
        default: all.push_back({Item::Tabs}), fields({Name, Password});
    }
    all.push_back({Item::Submit});
    if (want_ == Want::Enter) all.push_back({Item::Forgot});
    if (want_ == Want::Enter || want_ == Want::Make) {
        if (first_) all.push_back({Item::Guest});
        all.push_back({Item::Discord});
    }
    return all;
}
AccountPage::Row AccountPage::chosen(const App& app) const {
    const std::vector<Row> all = rows(app);
    return all[size_t(std::clamp(row_, 0, int(all.size()) - 1))];
}

void AccountPage::start(App& app) {
    link_.stop(), took_.reset(), finished_ = false, error_.clear(), recovery_.clear(), bound_ = None, keys_ = false;
    for (std::string& v : values_) v.clear();
    at_ = At::Form, want_ = Want::Enter, tab_ = 0, scroll_ = 0, roll_.reset();
    if (of_ == Of::Rename) values_[Name] = app.account.name;
    if (of_ == Of::Discord) {
        form(app, Want::Tie);
        if (app.account.discord) let_go(), at_ = At::Tied, row_ = 0;
    }
    else form(app, of_ == Of::Password ? Want::Change : of_ == Of::Delete ? Want::Delete : of_ == Of::Rename ? Want::Rename : Want::Enter);
    since_ = 9;
}

void AccountPage::form(App& app, Want want) {
    let_go();
    const auto tabs = [](Want w) { return w == Want::Enter || w == Want::Make; };
    seen_ = eye_ = false, way_ = !tabs(want) ? 1 : tabs(want_) && at_ == At::Form ? 0 : -1;
    at_ = At::Form, want_ = want, since_ = 0, turned_ = 9, error_.clear();
    values_[Old].clear(), values_[Password].clear(), values_[Again].clear();
    if (want == Want::Make && values_[Name].empty() && !first_) values_[Name] = search_key(app.settings.player).substr(0, kAccountName);
    const std::vector<Row> all = rows(app);
    row_ = 0;
    while (all[size_t(row_)].item != Item::Field && row_ + 1 < int(all.size())) ++row_;
    bind(app);
}
void AccountPage::let_go() {
    if (bound_ != None) values_[size_t(bound_)] = entry_.text;
    if (bound_ != None && is_secret(bound_)) seen_ = entry_.seen;
    bound_ = None, keys_ = false;
}

void AccountPage::bind(App& app) {
    const Row row = chosen(app);
    const Field to = at_ == At::Form && row.item == Item::Field && !link_.waits() && !ask_.is_open() && !eye_ && (keys_ || !app.input.using_gamepad()) ? row.field : None;
    if (to == bound_) return;
    const bool keys = keys_;
    let_go();
    if (to == None) return;
    keys_ = keys, bound_ = to;
    entry_.start(values_[size_t(to)], to == Name ? kAccountName : to == Code ? kRecovery + 3 : kPassword, false, !keys);
    if (is_secret(to)) entry_.hide(seen_);
    if (to == Name) entry_.of_account();
    if (keys) since_ = 0;
}

void AccountPage::focus(App& app, int row) {
    const int to = std::clamp(row, 0, int(rows(app).size()) - 1);
    if (to == row_) return;
    let_go(), eye_ = false, row_ = to, app.mixer.sfx("nav"), bind(app);
}

void AccountPage::next(App& app) {
    const bool keys = keys_;
    let_go(), ++row_, app.mixer.sfx("ok");
    keys_ = keys && chosen(app).item == Item::Field;
    bind(app);
}

void AccountPage::turn(App& app, Want to) {
    if (to == want_) return;
    const bool tabs = chosen(app).item == Item::Tabs;
    const float was = turned_;
    form(app, to), app.mixer.sfx("page");
    turned_ = std::max(0.f, kTurn - was);  // Reverse the animation if the tab changes halfway.
    if (tabs) let_go(), row_ = 0;
}

void AccountPage::wrong(App& app, const char* why, Field field) {
    error_ = why, error_of_ = field, wrong_t_ = 0, app.mixer.sfx("back");
    const std::vector<Row> all = rows(app);
    for (int i = 0; field != None && i < int(all.size()); ++i)
        if (all[size_t(i)].field == field) let_go(), row_ = i;
    bind(app);
}

void AccountPage::submit(App& app) {
    let_go();
    if (at_ == At::Recovery) return finish(app);
    if (at_ == At::Browser && want_ == Want::Delete) return error_.clear(), paged_ = false, link_.forget(app.account, ""), app.mixer.sfx("ok");
    if (at_ == At::Browser && want_ == Want::Rename) return error_.clear(), paged_ = false, link_.rename(app.account, values_[Name], ""), app.mixer.sfx("ok");
    if (at_ == At::Browser) return error_.clear(), paged_ = false, link_.tie(app.account, values_[Password]), app.mixer.sfx("ok");
    // Set a password first, or there would be no way to sign in.
    if (at_ == At::Tied && !app.account.password) return form(app, Want::Change), app.mixer.sfx("ok");
    if (at_ == At::Tied) return error_.clear(), link_.untie(app.account.token), app.mixer.sfx("ok");
    const std::vector<Row> all = rows(app);
    auto has = [&](Field f) { return std::any_of(all.begin(), all.end(), [&](const Row& r) { return r.field == f; }); };
    const std::string name = search_key(values_[Name]);
    if (has(Name) && (name.size() < 3 || name.size() > size_t(kAccountName))) return wrong(app, tr("o nome tem de 3 a 16 letras e números", "a name has 3 to 16 letters and numbers"), Name);
    if (want_ == Want::Rename && name == app.account.name) return wrong(app, tr("esse já é o seu @", "that is your @ already"), Name);
    if (has(Code) && search_key(values_[Code]).size() != size_t(kRecovery)) return wrong(app, tr("o código tem 16 letras e números", "the code has 16 letters and numbers"), Code);
    if (has(Old) && values_[Old].empty()) return wrong(app, tr("escreva a senha atual", "type the current password"), Old);
    if (has(Password) && values_[Password].empty()) return wrong(app, tr("escreva a senha", "type the password"), Password);
    if (has(Again) && letters(values_[Password]) < kLeastPassword) return wrong(app, tr("a senha tem pelo menos 8 letras", "a password has at least 8 letters"), Password);
    if (has(Again) && values_[Password] != values_[Again]) return wrong(app, tr("as senhas não são iguais", "the passwords are not the same"), Again);
    error_.clear();
    if (want_ == Want::Delete) return ask_.open(app);
    if (has(Name)) values_[Name] = name;
        if (want_ == Want::Enter) link_.enter(name, values_[Password]);
    else if (want_ == Want::Make) link_.make(name, values_[Password]);
    else if (want_ == Want::Recover) link_.recover(name, values_[Code], values_[Password]);
    else if (want_ == Want::Change) link_.change(app.account, values_[Old], values_[Password]);
    else if (want_ == Want::Tie) paged_ = false, link_.tie(app.account, values_[Password]), at_ = At::Browser, row_ = 0, since_ = 0;
    else if (want_ == Want::Rename) {
        if (!app.account.password) paged_ = false, at_ = At::Browser, row_ = 0, since_ = 0;
        link_.rename(app.account, name, values_[Password]);
    } else if (link_.knows()) link_.name(name);
    else link_.discord();  // The Discord grant has expired, so ask again.
    app.mixer.sfx("ok");
}

void AccountPage::finish(App& app) {
    for (std::string& v : values_) v.clear();
    recovery_.clear(), app.mixer.sfx("friend");
    if (!first_ && took_) app.sign_in(*took_), took_.reset(), app.alert(tr("você entrou na conta", "you are in your account"));
    finished_ = true, at_ = At::Form, want_ = Want::Enter;
}

void AccountPage::choose(App& app, Item item) {
    switch (item) {
        case Item::Submit: return submit(app);
        case Item::Forgot: return form(app, Want::Recover), app.mixer.sfx("ok");
        case Item::Discord:
            return error_.clear(), let_go(), link_.discord(), app.mixer.sfx("ok");
        case Item::Guest: return took_.reset(), finished_ = true, void();
        default: return;
    }
}

OwnPage::Went AccountPage::back(App& app) {
    app.mixer.sfx("back"), let_go();
    if (at_ == At::Browser || (at_ == At::Tied && !link_.waits())) return link_.stop(), Went::Back;
    if (link_.waits()) return link_.stop(), bind(app), Went::Stay;
    if (root()) return Went::Back;
    return link_.stop(), form(app, Want::Enter), Went::Stay;
}

OwnPage::Went AccountPage::act(App& app, Act a) {
    if (ask_.act(app, a)) return Went::Stay;
    if (link_.waits()) return a == Act::Back || a == Act::Menu ? back(app) : Went::Stay;
    bind(app);
    if (at_ == At::Recovery) {
        if (a == Act::Edit) SDL_SetClipboardText(recovery_.c_str()), app.alert(tr("código copiado", "code copied")), app.mixer.sfx("ok");
        else if (a == Act::Ok && since_ > 1) finish(app);  // Ignore presses made before the page changed.
        return Went::Stay;
    }
    if (const Row at = chosen(app); at_ == At::Form && at.item == Item::Field && is_secret(at.field) && !keys_) {
        auto see = [&] { let_go(), seen_ = !seen_, app.mixer.sfx("page"), bind(app); };
        if (a == Act::Right && !eye_) return let_go(), eye_ = true, app.mixer.sfx("nav"), Went::Stay;
        if (eye_ && (a == Act::Left || a == Act::Back)) return eye_ = false, bind(app), app.mixer.sfx("nav"), Went::Stay;
        if (eye_ && a == Act::Ok) return see(), Went::Stay;
        if (a == Act::Edit && bound_ == None) return see(), Went::Stay;
    }
    if (bound_ != None && (keys_ || (a != Act::Up && a != Act::Down))) {
        const TextEntry::Went went = entry_.act(app, a);
        if (went == TextEntry::Went::Back) return keys_ ? (let_go(), app.mixer.sfx("back"), Went::Stay) : back(app);
        if (went != TextEntry::Went::Done) return Went::Stay;
        // Enter on the last field submits the form. With a gamepad, only move to the button.
        const std::vector<Row> all = rows(app);
        if (!keys_ && all[size_t(row_ + 1)].item == Item::Submit) return submit(app), Went::Stay;
        return next(app), Went::Stay;
    }
    if (a == Act::Back || a == Act::Menu) return back(app);
    const Row row = chosen(app);
    const bool tabs = want_ == Want::Enter || want_ == Want::Make;
    if (tabs && (a == Act::PrevPage || a == Act::NextPage)) return turn(app, a == Act::PrevPage ? Want::Enter : Want::Make), Went::Stay;
    if (row.item == Item::Tabs && (a == Act::Left || a == Act::Right)) return turn(app, a == Act::Left ? Want::Enter : Want::Make), Went::Stay;
    if (row.item == Item::Submit && a == Act::Right && want_ == Want::Enter) return focus(app, row_ + 1), Went::Stay;
    if (row.item == Item::Forgot && a == Act::Left) return focus(app, row_ - 1), Went::Stay;
    if (a == Act::Up || a == Act::Down) {
        const int way = a == Act::Down ? 1 : -1;
        const std::vector<Row> all = rows(app);
        int to = row_ + way + (row.item == Item::Forgot && way < 0 ? -1 : 0);
        if (to > 0 && to < int(all.size()) && all[size_t(to)].item == Item::Forgot) to += way;
        return focus(app, to), Went::Stay;
    }
    if (a != Act::Ok) return Went::Stay;
    if (row.item == Item::Tabs) return focus(app, row_ + 1), Went::Stay;
    if (row.item == Item::Field) return keys_ = true, bind(app), app.mixer.sfx("open"), Went::Stay;
    return choose(app, row.item), Went::Stay;
}

void AccountPage::hear(App& app, const AccountLink::Answer& a) {
    if (a.error == "name" && a.did == "discord") return values_[Name] = a.like, form(app, Want::Name), app.mixer.sfx("ok");
    if (a.did == "forget" && a.error.empty()) {
        for (std::string& v : values_) v.clear();
        return app.lose_account(), finished_ = true, app.mixer.sfx("back"), app.alert(tr("conta apagada", "account deleted"));
    }
    if (a.did == "rename" && a.error.empty()) {
        app.account.name = a.account.name, app.account.rename_at = int64_t(std::time(nullptr)) + a.seconds, app.account.save();
        return finish(app), app.alert(tr("agora você é ", "now you are ") + handle_text(app.account.name));
    }
    if (a.error.empty()) {
        if (a.did == "password") {
            app.account.password = true, app.account.save();
            if (a.recovery.empty()) return finish(app), app.alert(tr("senha trocada", "password changed"));
        } else if (at_ == At::Tied) return app.account.discord = false, app.account.save(), finish(app), app.alert(tr("discord desvinculado", "discord unlinked"));
        else if (at_ == At::Browser) return app.account.discord = true, app.account.save(), finish(app), app.alert(tr("discord vinculado", "discord linked"));
        else took_ = a;
        if (!a.recovery.empty()) return let_go(), at_ = At::Recovery, row_ = 0, since_ = 0, recovery_ = a.recovery, app.mixer.sfx("open");
        return finish(app);
    }
    if (want_ == Want::Rename && (a.error == "taken" || a.error == "name" || a.error == "soon")) form(app, Want::Rename);
    if (a.error == "soon") {
        app.account.rename_at = int64_t(std::time(nullptr)) + a.seconds, app.account.save();
        return wrong(app, (tr("dá pra trocar de novo ", "it can be changed again ") + rename_wait_text(app.account)).c_str());
    }
    if ((want_ == Want::Delete || want_ == Want::Rename) && !app.account.password && (a.error == "wrong" || a.error == "wait")) return wrong(app, a.error == "wait" ? tr("muitas tentativas, espere um minuto", "too many tries, wait a minute") : tr("esse discord não é o da conta", "that discord is not the one of the account"));
    if (want_ == Want::Tie && (a.error == "wrong" || a.error == "wait")) form(app, Want::Tie);
    if (a.error == "wrong")
        return want_ == Want::Tie || want_ == Want::Delete || want_ == Want::Rename ? wrong(app, tr("a senha não é essa", "that is not the password"), Password) : want_ == Want::Change ? wrong(app, tr("a senha atual não é essa", "that is not your password"), Old) : want_ == Want::Recover ? wrong(app, tr("o nome ou o código não confere", "the name or the code is not right"), Code)
                                                                                                      : wrong(app, tr("o nome ou a senha não confere", "the name or the password is not right"), Password);
    if (a.error == "wait") return wrong(app, (tr("muitas tentativas, espere ", "too many tries, wait ") + std::to_string(std::max(1, (a.seconds + 59) / 60)) + " min").c_str());
    if (a.error == "spent") return wrong(app, (tr("o servidor chegou no limite de hoje, volta às ", "the server is at its limit of today, back at ") + midnight_text()).c_str());
    if (a.error == "taken") return wrong(app, tr("esse nome já tem dono", "that name is taken"), Name);
    if (a.error == "name") return wrong(app, tr("o nome tem de 3 a 16 letras e números", "a name has 3 to 16 letters and numbers"), Name);
    wrong(app, a.error == "often" ? tr("muitas tentativas, espere um minuto", "too many tries, wait a minute") : a.error == "tied" ? tr("esse discord já é de outra conta", "that discord is of another account") :
               a.error == "denied" ? tr("você não autorizou no discord", "you did not say yes on discord") : a.error == "late" || a.error == "old" ? tr("demorou demais, tente de novo", "it took too long, try again") :
               a.error == "off" ? tr("o discord ainda não está ligado no servidor", "discord is not on in the server yet") : a.error == "discord" ? tr("o discord não respondeu", "discord did not answer") :
                                  tr("sem conexão com o catui", "no connection to catui"));
}

void AccountPage::update(App& app, double dt) {
    since_ += float(dt), wrong_t_ += float(dt), turned_ += float(dt);
    if (ask_.update(app, dt)) {
        if (!app.account.password) at_ = At::Browser, row_ = 0, since_ = 0, paged_ = false;
        link_.forget(app.account, values_[Password]), app.mixer.sfx("ok");
    }
    tab_ = follow(tab_, want_ == Want::Make ? 1.f : 0.f, float(dt), 16);
    scroll_ = follow(scroll_, roll_.to(row_, std::clamp(float(focus_y_ - seen_h_ / 2), 0.f, float(most_))), dt, 16);
    if (link_.waits()) {
        if (const auto a = link_.update()) return hear(app, *a);
        // Don't open the browser in tests.
        if (const AccountLink::Page page = link_.take_page(); !page.url.empty()) {
            paged_ = true;
            if (!app.visible) log("open %s", page.url.c_str());
            else if (page.app.empty() || !open_in_system(page.app)) open_in_system(page.url);
        }
        return;
    }
    bind(app);
    if (bound_ != None) entry_.update(app, dt);
}

bool AccountPage::spot(App& app, const Canvas& c, const Rect& r, Item item, Field field) {
    const std::vector<Row> all = rows(app);
    const auto at = std::find_if(all.begin(), all.end(), [&](const Row& one) { return one.item == item && one.field == field; });
    if (link_.waits() || at == all.end()) return false;
    if (const Row now = chosen(app); now.item == item && now.field == field) focus_y_ = r.cy() - top_;
    return app.spots.add(c, r, nullptr, [this, row = int(at - all.begin()), item](App& app) {
        eye_ = false;
        // a touch screen has no keys to type with
        if (item == Item::Field && app.settings.screen_keyboard) return let_go(), row_ = row, keys_ = true, bind(app), app.mixer.sfx("open");
        focus(app, row);
        if (item != Item::Field) let_go(), choose(app, item);
    });
}

void AccountPage::draw_field(App& app, Canvas& c, const Rect& r, Field field, bool on) {
    const Theme& t = app.theme();
    static const char* const* const icons[kFields] = {nullptr, mask::info, mask::key, mask::key, mask::key};
    const char* const names[kFields] = {tr("nome da conta", "account name"), tr("código de recuperação", "recovery code"), tr("senha atual", "current password"),
                                        want_ == Want::Change || want_ == Want::Recover ? tr("nova senha", "new password") : tr("senha", "password"), tr("repita a senha", "password again")};
    const bool bad = !error_.empty() && error_of_ == field, typed = bound_ == field && !keys_;
    const Rect at = r.moved(bad && wrong_t_ < 0.3f ? int(std::lround(std::sin(wrong_t_ * 50) * (1 - wrong_t_ / 0.3f) * 4)) : 0, 0);
    const Color inside = mix(t.back, t.panel, 0.4f), red = notice_color(NoticeKind::Alert);
    const bool under = spot(app, c, r, Item::Field, field);
    c.fill_round(at, bad ? red : mix(t.panel, t.text, under ? 0.4f : 0.22f), app.look.key() + 1), c.fill_round(at.grown(-1), inside, app.look.key());
    if (field == Name) c.text(at.x + 9, at.cy() - 2, "@", on ? app.look.accent : t.dim);
    else c.mask(icons[field], 7, at.x + 9, at.cy() - 3, on ? app.look.accent : t.dim);
    const bool secret = is_secret(field), seen = typed ? entry_.seen : seen_;
    const std::string& text = typed ? entry_.text : values_[size_t(field)];
    const int x = at.x + 25, y = at.cy() - 2, room = at.right() - (secret ? 32 : 12) - x;
    if (secret) {
        const Rect eye{at.right() - 25, at.y + 3, 22, at.h - 6};
        const bool lit = (on && eye_) || (!link_.waits() && app.spots.add(c, eye, nullptr, [this](App& app) { let_go(), seen_ = !seen_, app.mixer.sfx("page"), bind(app); }));
        if (lit) c.fill_round(eye, see_through(app.look.accent, 0.3f), std::max(1, app.look.key() - 1));
        c.mask(seen ? mask::eye : mask::no_eye, 7, eye.cx() - 4, eye.cy() - 3, lit || seen ? app.look.accent : t.dim);
    }
    if (text.empty()) c.text(x + (typed ? 4 : 0), y, ellipsis(names[field], room), mix(t.dim, inside, 0.15f));
    std::string shown = text;
    while (!secret && !shown.empty() && Canvas::text_width(shown, Font::Cased) > room) drop_first_letter(shown);
    int end = x;
    if (secret) end = draw_password(app, c, x, at.cy() - 3, room, text, seen, typed ? &entry_ : nullptr, t.text, inside);
    else if (typed) end = draw_typed(app, c, x, at.cy() - 3, shown, entry_.typed(), entry_.gone(), entry_.erased(), t.text, inside, Font::Cased);
    else c.text(x, at.cy() - 3, shown, t.text, Font::Cased);
    if (typed && int(app.time * 2.2) % 2 == 0) c.fill({end + 1, at.cy() - 4, 1, 9}, app.look.accent);
    if (on) draw_focus(app, c, at, app.look.key() + 1);
}

float AccountPage::made(const App& app) const {
    const float k = still() || turned_ >= kTurn ? 1.f : ease_back(turned_ / kTurn, app.look.bounce * 0.6f);
    return want_ == Want::Make ? k : 1 - k;
}

// Both tabs share the same form. Only the extra fields expand and collapse.
void AccountPage::draw_form(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const std::vector<Row> all = rows(app);
    const Row now = chosen(app);
    const bool waits = link_.waits(), both = want_ == Want::Enter || want_ == Want::Make;
    const int fields = both ? 3 : int(std::count_if(all.begin(), all.end(), [](const Row& one) { return one.item == Item::Field; }));
    constexpr int kGap = 5, kTitle = 31, kTabs = kPageTabs + 9, kError = 11, kOr = 18;
    // Use the height of the tallest tab, shrinking the fields if there isn't enough room.
    auto tall = [&](int high) { return (both ? kTabs : 0) + fields * (high + kGap) + kError - 1 + high + (both ? kOr + high : 0) + (both && first_ ? high + kGap : 0); };
    int high = 24;
    while (high > 18 && kTitle + tall(high) > r.h) --high;
    const bool titled = kTitle + tall(high) <= r.h;
    const int w = std::min(r.w, 290), slide = both && way_ == 0 ? 0 : int(std::lround((1 - (still() ? 1.f : ease_back(std::min(1.f, since_ / 0.32f), app.look.bounce * 0.5f))) * 60 * float(way_)));
    const int x = r.x + (r.w - w) / 2 + slide, cx = r.cx() + slide;
    const float m = both ? made(app) : 0;
    const int all_h = tall(high) + (titled ? kTitle : 0), now_h = all_h - (both ? int(std::lround(float(high + kGap) * (1 - std::min(m, 1.f)))) : 0);
    constexpr int kSpare = 8;  // Of the margin of the panel, used before scrolling.
    most_ = now_h - r.h > kSpare ? now_h - r.h : 0, seen_h_ = r.h, top_ = r.y + std::max(0, (r.h - all_h) / 2) - std::min(int(scroll_), most_);
    if (now.item == Item::Tabs) focus_y_ = 0;
    if (most_) roll_.area(app, c, r, 1, float(most_), scroll_);
    int y = top_;
    const Rect clip = c.clip();
    auto swap = [&](const Rect& in, const char* enter, const char* make, Color ink, bool big) {
        c.set_clip(intersect(clip, in));
        const Font font = big ? Font::Big : Font::Small;
        for (const bool of_make : {false, true}) {
            const float there = std::clamp(of_make ? m : 1 - m, 0.f, 1.f);
            if (there < 0.04f) continue;
            const int off = int(std::lround((1 - there) * float(in.h))) * (of_make ? 1 : -1);
            c.text_center(in.cx(), in.cy() - (big ? 5 : 2) + off, of_make ? make : enter, see_through(ink, there), font);
        }
        c.set_clip(clip);
    };
    if (titled) {
        const char* const enter = tr("entre no catui", "sign in to catui"), *const make = tr("crie sua conta", "make your account");
        const char* const title = want_ == Want::Rename ? tr("trocar o seu @", "change your @") : want_ == Want::Delete ? tr("apagar a conta", "delete the account") : want_ == Want::Tie ? tr("vincular o discord", "link discord") : want_ == Want::Recover ? tr("esqueci a senha", "forgot the password") : want_ == Want::Change ? (app.account.password ? tr("mudar senha", "change password") : tr("criar uma senha", "make a password")) : tr("quase lá!", "almost there!");
        const char* const about = want_ == Want::Rename ? (app.account.password ? tr("a cada 7 dias - os outros pcs entram de novo", "every 7 days - other pcs sign in again") : tr("a cada 7 dias - depois confirme no discord", "every 7 days - then confirm on discord")) : want_ == Want::Delete && !app.account.password ? tr("depois confirme no discord, na página que abrir", "then say yes on discord, on the page that opens") : want_ == Want::Tie || want_ == Want::Delete ? tr("a senha da sua conta, para saber que é você", "the password of your account, to know it is you") : want_ == Want::Change && !app.account.password ? tr("depois confirme no discord, na página que abrir", "then say yes on discord, on the page that opens") : want_ == Want::Recover ? tr("com o código que apareceu ao criar a conta", "with the code shown as the account was made") : want_ == Want::Change ? tr("os outros pcs vão ter que entrar de novo", "the other pcs will have to sign in again") :
                                  want_ == Want::Name ? tr("escolha o nome que seus amigos vão procurar", "choose the name your friends will look for") : tr("seus amigos e seu nível em qualquer pc", "your friends and your level on any pc");
        const int widest = both ? std::max(Canvas::text_width(enter, Font::Big), Canvas::text_width(make, Font::Big)) : Canvas::text_width(title, Font::Big);
        const bool big = widest <= r.w;
        if (both) swap({r.x + slide, y - 1, r.w, 14}, enter, make, t.text, big);
        else c.text_center(cx, y + (big ? 0 : 3), title, t.text, big ? Font::Big : Font::Small);
        c.text_center(cx, y + 17, ellipsis(about, r.w, Font::Thin), mix(t.dim, t.text, 0.3f), Font::Thin);
        y += kTitle;
    }
    auto label = [&](const Rect& at, const char* const* icon, const std::string& word, Color ink, int off = 0) {
        const int tw = Canvas::text_width(word), all = 15 + tw;
        const bool named = all + 8 <= at.w;
        const int from = at.cx() - (named ? all : 9) / 2;
        c.mask(icon, 7, from, at.cy() - 3 + off, ink);
        if (named) c.text(from + 15, at.cy() - 2 + off, word, ink);
    };
    auto is = [&](Item item, Field field = None) { return !waits && now.item == item && now.field == field; };
    const int step = high + kGap;
    if (both) {
        const Rect at{x, y, w, kPageTabs};
        draw_page_tabs(app, c, at, {{kDoor, tr("entrar", "sign in")}, {mask::people, tr("criar conta", "new account")}}, want_ == Want::Make, tab_, bound_ == None && !waits);
        for (int i = 0; i < 2 && !waits; ++i)
            app.spots.add(c, {at.x + i * (at.w / 2), at.y, at.w / 2, at.h}, nullptr, [this, i](App& app) { turn(app, i ? Want::Make : Want::Enter); });
        if (is(Item::Tabs)) draw_focus(app, c, at.grown(2), app.look.panel());
        y += kTabs;
        const int again = y + step + int(std::lround(float(step) * m));
        if (m > 0.04f) draw_field(app, c, {x, again, w, high}, Again, is(Item::Field, Again));
        draw_field(app, c, {x, y + step, w, high}, Password, is(Item::Field, Password));
        draw_field(app, c, {x, y, w, high}, Name, is(Item::Field, Name));
        y = again + step;
    } else for (const Row& one : all)
        if (one.item == Item::Field) draw_field(app, c, {x, y, w, high}, one.field, is(Item::Field, one.field)), y += step;
    if (!error_.empty()) c.text_center(cx, y, ellipsis(error_, r.w), notice_color(NoticeKind::Alert));
    const int line = y + kError - 1, side = both ? (w < 220 ? high + 6 : 84) : 0, open = both ? int(std::lround(float(side + kGap) * (1 - m))) : 0;
    const Rect send{x, line, std::min(w, w - open), high};
    if (both && m < 0.96f) {
        const bool on = is(Item::Forgot);
        const Rect at{x + w - side, line, side, high};
        const Rect seen{send.right() + kGap, line, std::max(0, x + w - send.right() - kGap), high};
        c.set_clip(intersect(clip, seen.grown(3)));
        const bool under = spot(app, c, at, Item::Forgot);
        c.fill_round(at, mix(t.panel, t.text, on || under ? 0.2f : 0.12f), app.look.key() + 1);
        label(at, kAsk, tr("esqueci", "forgot"), see_through(waits ? t.dim : t.text, std::clamp(1 - m, 0.f, 1.f)));
        if (on) draw_focus(app, c, at, app.look.key() + 1);
        c.set_clip(clip);
    }
    const Color face = want_ == Want::Delete ? notice_color(NoticeKind::Alert) : app.look.accent;
    const bool sends = spot(app, c, send, Item::Submit);
    c.fill_round(send, waits ? mix(face, t.panel, 0.75f) : sends ? mix(face, brand::cream, 0.25f) : face, app.look.key() + 1);
    if (waits) draw_loading(app, c, send.cx(), send.cy(), 6);
    else if (both) {
        c.set_clip(intersect(clip, send.grown(-2)));
        for (const bool of_make : {false, true}) {
            const float there = std::clamp(of_make ? m : 1 - m, 0.f, 1.f);
            if (there > 0.04f) label(send, of_make ? mask::people : kDoor, of_make ? tr("criar conta", "make the account") : tr("entrar", "sign in"), see_through(brand::ink, there), int(std::lround((1 - there) * float(high))) * (of_make ? 1 : -1));
        }
        c.set_clip(clip);
    } else if (want_ == Want::Delete) label(send, mask::trash, tr("apagar a conta", "delete the account"), brand::cream);
    else if (want_ == Want::Rename) label(send, mask::at, tr("trocar", "change"), brand::ink);
    else label(send, want_ == Want::Name ? mask::people : mask::key, want_ == Want::Name ? tr("criar conta", "make the account") : want_ == Want::Tie ? tr("continuar", "go on") : tr("trocar a senha", "set the password"), brand::ink);
    if (is(Item::Submit)) draw_light(app, c, send.grown(2), app.look.key() + 3, brand::cream, app.look.accent_to);
    if (!both) return;
    y = send.bottom();
    if (first_) {
        const Rect guest{x, y + kGap, w, high};
        const bool on = is(Item::Guest);
        const bool under = spot(app, c, guest, Item::Guest);
        c.fill_round(guest, mix(t.panel, t.text, on || under ? 0.2f : 0.12f), app.look.key() + 1);
        label(guest, mask::pad, w < 220 ? tr("convidado", "guest") : tr("continuar como convidado", "go on as a guest"), waits ? t.dim : t.text);
        if (on) draw_focus(app, c, guest, app.look.key() + 1);
        y = guest.bottom();
    }
    const std::string word = tr("ou", "or");
    const int ww = Canvas::text_width(word) / 2 + 8;
    c.text_center(cx, y + 7, word, t.dim);
    for (const int from : {x, cx + ww}) c.fill({from, y + 9, w / 2 - ww, 1}, see_through(t.dim, 0.35f));
    const Rect at{x, y + kOr, w, high};
    const bool asks = spot(app, c, at, Item::Discord);
    c.fill_round(at, waits ? mix(kDiscord, t.panel, 0.5f) : asks ? mix(kDiscord, brand::cream, 0.2f) : kDiscord, app.look.key() + 1);
    label(at, mask::discord, "discord", brand::cream);
    if (is(Item::Discord)) draw_focus(app, c, at.grown(1), app.look.key() + 2);
}

void AccountPage::draw_discord(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const int w = std::min(r.w, 290), y = r.y + (r.h - 100) / 2;
    const bool waits = link_.waits(), tied = at_ == At::Tied, stuck = tied && !app.account.password;
    draw_mask(c, mask::discord, r.cx(), y + 10, 3, kDiscord);
    const std::string said = !error_.empty() ? error_ : tied ? tr("vinculado à conta ", "linked to the account ") + handle_text(app.account.name) : std::string(paged_ || !waits ? tr("confirme na página que abriu", "say yes on the page that opened") : want_ == Want::Delete || want_ == Want::Rename ? tr("abrindo o discord...", "opening discord...") : tr("conferindo a senha...", "checking the password..."));
    c.text_center(r.cx(), y + 34, ellipsis(said, r.w), error_.empty() ? t.text : notice_color(NoticeKind::Alert));
    if (tied) c.text_center(r.cx(), y + 46, ellipsis(stuck ? tr("crie uma senha antes: sem ela você não entra mais", "make a password first: without it there is no way in") : tr("sem ele, você entra com nome e senha", "without it, you sign in by name and password"), r.w, Font::Thin), mix(t.dim, t.text, 0.3f), Font::Thin);
    if (waits) return draw_loading(app, c, r.cx(), y + 72, 9);
    const Rect at{r.cx() - w / 2, y + 62, w, 24};
    app.spots.button(c, at, Act::Ok);
    c.fill_round(at, tied && !stuck ? notice_color(NoticeKind::Alert) : stuck ? app.look.accent : kDiscord, app.look.key() + 1);
    c.text_center(at.cx(), at.cy() - 2, stuck ? tr("criar uma senha", "make a password") : tied ? tr("desvincular", "unlink") : tr("tentar de novo", "try again"), stuck ? brand::ink : brand::cream);
    draw_light(app, c, at.grown(2), app.look.key() + 3, brand::cream, app.look.accent_to);
}

// Grouped by four digits, to make it easier to copy by hand.
void AccountPage::draw_recovery(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const char* const title = tr("guarde este código", "keep this code");
    const std::vector<std::string> about = wrap(upper(tr("é o único jeito de voltar se você esquecer a senha. ele não aparece de novo", "it is the only way back if you forget the password. it is not shown again")), std::min(r.w, 260), Font::Thin);
    const int parts = Canvas::text_width("WWWW-WWWW-WWWW-WWWW", Font::Big) > r.w - 20 ? 2 : 1, w = std::min(r.w, 290), box_h = parts * 20 + 26;
    const float in = still() ? 1.f : ease_back(std::min(1.f, since_ / 0.34f), app.look.bounce * 0.6f);
    int y = r.y + std::max(0, (r.h - (30 + 20 + int(about.size()) * 9 + 10 + box_h + 10 + 24)) / 2) + int(std::lround((1 - in) * 30));
    draw_mask(c, mask::key, r.cx(), y + 10, 3, app.look.accent), y += 30;
    c.text_center(r.cx(), y, title, t.text, Canvas::text_width(title, Font::Big) <= r.w ? Font::Big : Font::Small), y += 20;
    for (const std::string& line : about) c.text_center(r.cx(), y, line, mix(t.dim, t.text, 0.3f), Font::Thin), y += 9;
    const Rect box{r.cx() - w / 2, y + 10, w, box_h};
    c.fill_round(box, mix(t.panel, t.text, 0.22f), app.look.tile()), c.fill_round(box.grown(-1), mix(t.back, t.panel, 0.4f), std::max(0, app.look.tile() - 1));
    for (int part = 0; part < parts; ++part) {
        std::string shown;
        for (int i = part * 2; i < (parts == 2 ? part * 2 + 2 : 4); ++i) shown += (shown.empty() ? "" : "-") + recovery_.substr(size_t(i * 4), 4);
        c.text_center(box.cx(), box.cy() - 5 + part * 20 - (parts - 1) * 10, shown, app.look.accent, Font::Big);
    }
    const Rect kept{box.x, box.bottom() + 10, w, 24};
    app.spots.button(c, kept, Act::Ok);
    c.fill_round(kept, app.look.accent, app.look.key() + 1), c.text_center(kept.cx(), kept.cy() - 2, tr("já guardei", "i kept it"), brand::ink);
    draw_light(app, c, kept.grown(2), app.look.key() + 3, brand::cream, app.look.accent_to);
}

void AccountPage::draw(App& app, Canvas& c, const Rect& r) {
    if (keys_ && bound_ != None) {
        const char* const what = bound_ == Name ? tr("nome da conta", "account name") : bound_ == Code ? tr("código de recuperação", "recovery code") : bound_ == Again ? tr("repita a senha", "password again") :
                                 bound_ == Old ? tr("senha atual", "current password") : want_ == Want::Recover || want_ == Want::Change ? tr("nova senha", "new password") : tr("senha", "password");
        const char* const empty = bound_ == Name ? tr("de 3 a 16 letras e números", "3 to 16 letters and numbers") : bound_ == Code ? tr("16 letras e números", "16 letters and numbers") : want_ == Want::Enter || bound_ == Old ? "" : tr("pelo menos 8 letras", "at least 8 letters");
        return entry_.draw(app, c, r, what, empty, since_);
    }
    if (at_ == At::Form) draw_form(app, c, r);
    else at_ == At::Recovery ? draw_recovery(app, c, r) : draw_discord(app, c, r);
}

void AccountPage::draw_over(App& app, Canvas& c) {
    const Profile* me = app.profiles.active();
    if (!me) return;
    ask_.draw(app, c, tr("apagar conta?", "delete account?"), handle_text(app.account.name) + ": " + tr("o nome, os amigos e o nível guardados nela somem de vez, em qualquer pc", "its name, its friends and the level kept in it are gone for good, on any pc"),
              tr("este perfil, os jogos e os saves ficam aqui", "this profile, the games and the saves stay here"), [&](Canvas& on, const Rect& r) { draw_avatar(on, r, *me, app.look.key()); });
}

std::vector<Hint> AccountPage::hints(App& app) const {
    if (link_.waits()) return {{Act::Back, tr("cancelar", "cancel")}};
    if (at_ == At::Recovery) return {{Act::Edit, tr("copiar", "copy")}, {Act::Ok, tr("já guardei", "i kept it")}};
    if (keys_ && bound_ != None) return entry_.hints(app, tr("voltar", "back"));
    if (bound_ != None) return {{Act::Ok, tr("continuar", "next")}, {Act::Back, tr("voltar", "back"), "key:escape"}};
    const Row row = chosen(app);
    if (row.item == Item::Field && is_secret(row.field)) {
        const char* const see = seen_ ? tr("ocultar", "hide") : tr("ver", "show");
        if (eye_) return {{Act::Ok, see}, {Act::Back, tr("voltar", "back")}};
        return {{Act::Edit, see}, {Act::Ok, tr("escrever", "type")}, {Act::Back, tr("voltar", "back")}};
    }
    return {{Act::Ok, row.item == Item::Field ? tr("escrever", "type") : tr("escolher", "select")}, {Act::Back, tr("voltar", "back")}};
}

}  // namespace catui
