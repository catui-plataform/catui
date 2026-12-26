// First-time setup, guided by the mascot: language and look, account, name, avatar, Discord, games
// and party. Signing in to an existing account skips the name and avatar. Creating another profile
// later uses a shorter version. Nothing is saved until the last step.
#include <algorithm>
#include <cmath>
#include <map>
#include <random>

#include "library/home_layout.hpp"
#include "ui/account_page.hpp"
#include "ui/avatar_picker.hpp"
#include "ui/cover_picker.hpp"
#include "ui/entrance.hpp"
#include "ui/look_picker.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

enum class Step { Language, Account, Name, Cat, Discord, Games, Done };

// Mascot introduction, only on the first start.
enum class Intro { Run, Talk, Go, Over };
constexpr float kWait = 1.5f;
// Frames per second of the walking animation. A full cycle moves it by its own width.
constexpr float kStepFps = 13;
struct Said { const char *pt, *en; };
const Said kIntroLines[] = {
    {"seja bem-vindo ao catui!", "welcome to catui!"},
    {"aqui todos os seus jogos moram juntinhos, numa casa só", "here all your games live together, in one cozy home"},
    {"vem, vamos montar o seu perfil!", "come on, let us make your profile!"},
};
constexpr int kIntroCount = int(std::size(kIntroLines));


class Welcome final : public Screen {
public:
    const char* name() const override { return "welcome"; }
    bool outside() const override { return true; }
    bool backdrop() const override { return true; }
    bool typing() const override { return step() == Step::Name || (step() == Step::Account && account_.typing()); }
    const char* music() const override { return "about-cats"; }

    Welcome(App& app, bool first) : first_(first) {
        plan();
        cat_.avatar = AvatarPicker::lucky(std::random_device{}());
        // Restored if the setup is canceled.
        was_portuguese_ = said_portuguese_ = app.settings.portuguese;
        if (first) intro_ = Intro::Run;
    }

    void act(App& app, Act a) override {
        pressed_now_ = true;  // Don't play the speech bubble sound on top of the button sound.
        if (leaving_ >= 0) return;
        if (intro_ != Intro::Over) return act_intro(app, a);
        // There is no dock here, so the menu button (Esc) goes back.
        if (a == Act::Menu && step() == Step::Language) a = Act::Back;
        else if (a == Act::Menu && step() != Step::Cat && step() != Step::Name && step() != Step::Account) return back(app);
        switch (step()) {
            case Step::Language: return act_language(app, a);
            case Step::Account:
                if (account_.act(app, a) == OwnPage::Went::Back) back(app);
                return with_account(app);
            case Step::Name: return act_name(app, a);
            case Step::Cat: {
                const AvatarPicker::Went went = cat_.act(app, a);
                if (went == AvatarPicker::Went::Done) next(app);
                else if (went == AvatarPicker::Went::Back) back(app);
                return;
            }
            case Step::Discord: return act_discord(app, a);
            case Step::Done: return act_done(app, a);
            default:
                if (a == Act::Ok) return next(app);
                if (a == Act::Back) return back(app);
        }
    }

    void update(App& app, double dt) override {
        opened_ += float(dt), hop_time_ += float(dt);
        if (intro_ != Intro::Over) update_intro(app, dt);
        entrance_.update(app.look, dt);
        step_time_ += float(dt), said_time_ += float(dt);
        if (step() == Step::Language) picker_.update(dt);
        if (const std::string now = line(app); now != said_) {
            // The language changed, so translate the current line without animating it again.
            if (app.settings.portuguese != said_portuguese_) said_ = now;
            else {
                if (!now.empty() && !pressed_now_) app.mixer.sfx("pop");
                was_said_ = said_, was_time_ = 0, said_ = now, said_time_ = 0, meowed_ = 0;
            }
        }
        said_portuguese_ = app.settings.portuguese, pressed_now_ = false;
        was_time_ += float(dt);
        meow(app, dt);
        if (step() == Step::Cat) cat_.update(app, dt);
        if (step() == Step::Done) covers_.update(app, dt);
        if (step() == Step::Name) name_.update(app, dt);
        if (step() == Step::Account) account_.update(app, dt), with_account(app);
        if (leaving_ < 0) return;
        leaving_ += float(dt);
        if (leaving_ >= kLeaving && !gone_) gone_ = true, app.show(make_home(app));
    }

    void draw(App& app, Canvas& c) override {
        const Theme& t = app.theme();
        draw_pattern(app, c);
        if (intro_ != Intro::Over) return draw_intro(app, c);
        const bool narrow = c.w() < 520;
        const int side = narrow ? 0 : std::clamp(c.w() * 30 / 100, 150, 230), bottom = c.h() - 12 - hints_height(app) - 8;
        const Rect body{side + 16, 40, c.w() - side - 32, bottom - 40};

        entrance_.piece(c, {0, 0, c.w(), 34}, turn::player, [&](Canvas& on) { draw_progress(app, on); });

        const float in = std::min(1.f, step_time_ / 0.4f);
        const int dx = int(std::lround((1 - ease_back(in, app.look.bounce * 0.5f)) * 46 * float(dir_)));
        entrance_.piece(c, body.grown(14), turn::panel, [&](Canvas& on) {
            draw_panel(app, on, body);
            const Rect inside = body.grown(-14).moved(dx, 0);
            on.set_clip(body.grown(-1));
            switch (step()) {
                case Step::Language: draw_language(app, on, inside); break;
                case Step::Account: account_.draw(app, on, inside); break;
                case Step::Name: draw_name(app, on, inside); break;
                case Step::Cat: cat_.draw(app, on, inside, name_.text); break;
                case Step::Discord: draw_discord(app, on, inside); break;
                case Step::Games: draw_games(app, on, inside); break;
                case Step::Done: draw_done(app, on, inside); break;
            }
            on.reset_clip();
        });

        if (!narrow && first_) draw_guide(app, c, side, bottom);
        else if (!narrow) entrance_.piece(c, {0, 34, side + 16, c.h()}, turn::menu, [&](Canvas& on) { draw_guide(app, on, side, bottom); });
        else entrance_.piece(c, {0, 0, c.w(), 40}, turn::menu, [&](Canvas& on) { on.text_center(c.w() / 2, 24, upper(line(app)), t.text); });

        draw_hints(app, c, hints(app), c.w() - 16, c.h() - 12, entrance_, turn::actions);
        if (leaving_ >= 0) c.dim(t.back, std::clamp(leaving_ / kLeaving, 0.f, 1.f));
        draw_opening(app, c, opened_);
    }

private:
    static constexpr float kLeaving = 0.45f;
    Step step() const { return steps_[size_t(at_)]; }

    void plan() {
        const bool mine = account_.took() && account_.took()->card;
        steps_ = {Step::Language, Step::Account};
        if (!account_.took()) steps_.push_back(Step::Name);
        if (!mine) steps_.push_back(Step::Cat);
        steps_.push_back(Step::Discord);
        if (first_) steps_.push_back(Step::Games);
        steps_.push_back(Step::Done);
    }
    void with_account(App& app) {
        if (!account_.finished()) return;
        plan();
        if (const auto& took = account_.took()) {
            name_.text = took->card ? took->card->name : took->account.name;
            if (took->card) cat_.avatar = took->card->avatar, cat_.picture = picture_from(took->picture), cat_.avatar.picture = !cat_.picture.empty(), covers_.banner = took->banner;
        }
        next(app);
    }
    void next(App& app) {
        if (step() == Step::Done) return finish(app);
        if (step() == Step::Name && letters(name_.text) == 0) return name_.refuse(), app.alert(tr("escreva um nome primeiro", "type a name first")), app.mixer.sfx("back");
        at_++, dir_ = 1, step_time_ = 0, hop_time_ = 0, row_ = step() == Step::Discord && !discord_ ? 1 : 0;
        cat_.start(), picker_.start();
        if (step() == Step::Account) account_.start(app);
        app.mixer.sfx(step() == Step::Done ? "open" : "ok");
    }
    void back(App& app) {
        if (at_ == 0) {
            if (first_) return;
            // Canceled, so restore the language and the default look.
            if (app.settings.portuguese != was_portuguese_) app.settings.portuguese = was_portuguese_, set_portuguese(was_portuguese_);
            app.settings.wear(false);
            app.mixer.sfx("back"), app.show(make_profiles(app));
            return;
        }
        at_--, dir_ = -1, step_time_ = 0, hop_time_ = 0, row_ = step() == Step::Discord && !discord_ ? 1 : 0;
        cat_.start(), picker_.start();
        app.mixer.sfx("back");
    }
    // Creates the profile and makes it active.
    void finish(App& app) {
        const Profile& made = app.profiles.add(name_.text, cat_.avatar, covers_.banner);
        HomeLayout().save();  // The home starts empty.
        std::error_code ec;
        if (cat_.avatar.picture || covers_.banner == kOwnBanner) fs::create_directories(profile_folder(made), ec);
        if (cat_.avatar.picture) save_png((profile_folder(made) / "avatar.png").string(), cat_.picture), forget_profile_pictures();
        if (covers_.banner == kOwnBanner) save_png((profile_folder(made) / "banner.png").string(), covers_.own);
        app.settings.player = name_.text;
        app.settings.discord = discord_;
        app.settings.inside = true;
        app.settings.save();
        app.use_profile(app.profiles.active()->id);
        if (account_.took()) {
            app.sign_in(*account_.took());
            Profile me = *app.profiles.active();
            me.banner = covers_.banner, app.profiles.update(me);
        }
        app.mixer.sfx("profile");
        leaving_ = 0;
    }

    void act_language(App& app, Act a) {
        const LookPicker::Went went = picker_.act(app, a);
        if (went == LookPicker::Went::Done) next(app);
        else if (went == LookPicker::Went::Back) back(app);
    }
    void draw_language(App& app, Canvas& c, const Rect& r) {
        c.text(r.x, r.y, tr("idioma e tema", "language and theme"), app.theme().text, Font::Big);
        picker_.draw(app, c, {r.x, r.y + 26, r.w, r.h - 26});
    }

    void act_name(App& app, Act a) {
        if (const TextEntry::Went went = name_.act(app, a); went == TextEntry::Went::Done) next(app);
        else if (went == TextEntry::Went::Back) back(app);
    }
    void draw_name(App& app, Canvas& c, const Rect& r) {
        name_.draw(app, c, r, tr("o seu nome", "your name"), tr("como você quer ser chamado?", "what should we call you?"), step_time_);
    }

    // Nothing is sent to Discord before this step.
    void act_discord(App& app, Act a) {
        if (a == Act::Back) return back(app);
        if (a == Act::Ok) return discord_ = row_ == 0, next(app);
        const int to = a == Act::Up ? 0 : a == Act::Down ? 1 : row_;
        if (to != row_) row_ = to, app.mixer.sfx("nav");
    }
    void draw_discord(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const char* const title = tr("mostrar no discord?", "show it on discord?");
        const std::vector<std::string> about = wrap(upper(tr("com ele aberto, o seu perfil mostra o jogo, o console e há quanto tempo você joga", "while it is open, your profile shows the game, its console and for how long you play")), std::min(r.w, 260), Font::Thin);
        const std::vector<std::string> later = wrap(upper(tr("dá para mudar em ajustes > sistema > integrações", "it can be changed in settings > system > integrations")), r.w, Font::Thin);
        constexpr int kHigh = 24, kGap = 6;
        const int w = std::min(r.w, 290), lines = int(about.size() + later.size());
        int y = r.y + std::max(0, (r.h - (34 + 20 + lines * 9 + 10 + 2 * kHigh + kGap + 10)) / 2);
        draw_mask(c, mask::discord, r.cx(), y + 11, 3, kDiscord), y += 34;
        c.text_center(r.cx(), y, title, t.text, Canvas::text_width(title, Font::Big) <= r.w ? Font::Big : Font::Small), y += 20;
        for (const std::string& line : about) c.text_center(r.cx(), y, line, mix(t.dim, t.text, 0.3f), Font::Thin), y += 9;
        y += 10;
        for (int i = 0; i < 2; ++i, y += kHigh + kGap) {
            const Rect at{r.cx() - w / 2, y, w, kHigh};
            const bool on = row_ == i;
            app.spots.pick(c, at, row_, i);
            c.fill_round(at, i == 0 ? kDiscord : mix(t.panel, t.text, on ? 0.2f : 0.12f), app.look.key() + 1);
            c.text_center(at.cx(), at.cy() - 2, i == 0 ? tr("mostrar o que eu jogo", "show what i play") : tr("agora não", "not now"), i == 0 ? brand::cream : t.text);
            if (on) draw_focus(app, c, i == 0 ? at.grown(1) : at, app.look.key() + (i == 0 ? 2 : 1));
        }
        y += 10 - kGap;
        for (const std::string& line : later) c.text_center(r.cx(), y, line, t.dim, Font::Thin), y += 9;
    }
    bool discord_ = true;

    // Number of games found and how many can be played, by console, with a hint about where to get
    // the missing cores.
    void draw_games(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const auto& ready = app.library.games();
        const auto& waiting = app.library.waiting();
        const int total = int(ready.size() + waiting.size());
        const float counted = ease_out(std::min(1.f, step_time_ / 1.1f)), land = std::clamp((step_time_ - 1.1f) / 0.3f, 0.f, 1.f);
        const int hop = int(std::sin(land * 3.1416f) * 2), sy = r.y, gap = 8;
        constexpr int kRing = 30, kThick = 6;
        const bool narrow = r.w < 260;
        const int cx = narrow ? r.cx() : r.x + kRing, cy = sy + kRing - hop, stat_h = 2 * kRing + (narrow ? 28 : 0);
        const float part = total ? float(ready.size()) / float(total) * counted : 0;
        for (int y = -kRing; y < kRing; ++y)
            for (int x = -kRing; x < kRing; ++x) {
                const float d = std::hypot(float(x) + 0.5f, float(y) + 0.5f);
                if (d > float(kRing) || d < float(kRing - kThick)) continue;
                // 0 at the top, clockwise.
                const float turn = std::fmod(std::atan2(float(x) + 0.5f, -(float(y) + 0.5f)) / 6.2832f + 1, 1.f);
                c.fill({cx + x, cy + y, 1, 1}, turn < part ? app.look.accent : t.panel_light);
            }
        const std::string of = tr("de ", "of ") + std::to_string(int(std::lround(float(total) * counted)));
        const int shown = int(std::lround(float(ready.size()) * counted)), nw = 6 * 2 * int(std::to_string(shown).size()) - 2;
        draw_number(c, cx - nw / 2, cy - 11, shown, 2, ready.empty() ? t.dim : t.text);
        c.text_center(cx, cy + 6, of, t.dim, Font::Thin);
        const std::string ready_text = tr("prontos para jogar", "ready to play");
        const std::string found_text = std::to_string(total) + (total == 1 ? tr(" encontrado nas suas pastas", " found in your folders")
                                                                           : tr(" encontrados nas suas pastas", " found in your folders"));
        if (narrow) {
            c.text_center(r.cx(), sy + 2 * kRing + 8, ellipsis(ready_text, r.w), t.text);
            c.text_center(r.cx(), sy + 2 * kRing + 18, std::to_string(total) + (total == 1 ? tr(" encontrado", " found") : tr(" encontrados", " found")), t.dim);
        } else {
            const int tx = r.x + 2 * kRing + 14, room_x = r.right() - tx;
            const bool big = Canvas::text_width(ready_text, Font::Big) <= room_x;
            c.text(tx, sy + kRing - (big ? 15 : 10), ellipsis(ready_text, room_x, big ? Font::Big : Font::Small), t.text, big ? Font::Big : Font::Small);
            c.text(tx, sy + kRing + 3, ellipsis(found_text, room_x), t.dim);
        }

        struct Console { const System* system; int n; bool ready; };
        std::vector<Console> consoles;
        auto count = [&](const Game& g, bool can) {
            if (!g.system) return;
            const auto it = std::find_if(consoles.begin(), consoles.end(), [&](const Console& k) { return k.system == g.system; });
            if (it == consoles.end()) consoles.push_back({g.system, 1, can});
            else it->n++;
        };
        for (const Game& g : ready) count(g, true);
        for (const Game& g : waiting) count(g, false);
        std::stable_sort(consoles.begin(), consoles.end(), [](const Console& a, const Console& b) { return a.ready != b.ready ? a.ready : a.n > b.n; });
        const bool short_words = r.w < 260;
        const std::string where = short_words ? tr("veja na loja", "see the store") : tr("baixe em ajustes > sistema > loja", "settings > system > store");
        const std::string wait = std::to_string(waiting.size()) + (short_words ? tr(" sem core", " without a core")
                                                                   : waiting.size() == 1 ? tr(" jogo sem core", " game without a core") : tr(" jogos sem core", " games without a core"));
        const bool two = 22 + Canvas::text_width(wait) + 18 + Canvas::text_width(where) + 8 > r.w;
        const int foot = waiting.empty() ? 0 : two ? 36 : 26, top = sy + stat_h + 18, room = r.bottom() - foot - top;
        const int columns = std::max(1, std::min(4, (r.w + gap) / (84 + gap))), card_w = (r.w - (columns - 1) * gap) / columns;
        const int card_h = 22, lines = std::max(1, (room + gap) / (card_h + gap));
        for (int i = 0; i < int(consoles.size()); ++i) {
            const Console& k = consoles[size_t(i)];
            if (i / columns >= lines) break;
            const bool more = i == columns * lines - 1 && int(consoles.size()) > columns * lines;
            const float in = std::clamp((step_time_ - 0.15f - 0.04f * float(i)) / 0.25f, 0.f, 1.f);
            if (in <= 0) continue;
            const Rect card{r.x + i % columns * (card_w + gap), top + i / columns * (card_h + gap) + int(std::lround((1 - ease_out(in)) * 6)), card_w, card_h};
            draw_panel(app, c, card);
            if (more) {
                c.text_center(card.cx(), card.cy() - 2, "+" + std::to_string(int(consoles.size()) - i) + tr(" consoles", " consoles"), t.dim);
                break;
            }
            const Color hue = rgb(k.system->color);
            const std::string n = std::to_string(k.n);
            const int nw = Canvas::text_width(n, Font::Big);
            c.text(card.right() - 8 - nw, card.cy() - 5, n, k.ready ? app.look.accent : mix(t.dim, t.panel, 0.3f), Font::Big);
            draw_tag(c, card.x + 8, card.cy() - 5, k.system->tag, k.ready ? hue : mix(hue, t.panel, 0.65f));
        }
        if (consoles.empty()) c.text(r.x, top + 4, tr("aponte as pastas dos jogos em ajustes > emulação", "point to your games folders in settings > emulation"), t.dim);
        if (!waiting.empty()) {
            const Rect bar{r.x, r.bottom() - (two ? 30 : 20), r.w, two ? 30 : 20};
            draw_panel(app, c, bar);
            if (two) {
                const int x = narrow ? bar.x + 8 : bar.x + 22;
                if (!narrow) c.mask(mask::store, 7, bar.x + 8, bar.y + 7, app.look.accent);
                c.text(x, bar.y + 8, ellipsis(wait, bar.right() - 6 - x), t.text);
                c.text(x, bar.y + 18, ellipsis(where, bar.right() - 6 - x), t.dim);
            } else {
                c.mask(mask::store, 7, bar.x + 8, bar.cy() - 3, app.look.accent);
                c.text(bar.x + 22, bar.cy() - 2, wait, t.text);
                c.text(bar.right() - 8 - Canvas::text_width(where), bar.cy() - 2, where, t.dim);
            }
        }
    }

    void act_done(App& app, Act a) {
        if (a == Act::Back) return back(app);
        if (row_ == 1) {
            if (a == Act::Ok) next(app);
            else if (a == Act::Up) row_ = 0, app.mixer.sfx("nav");
            return;
        }
        const CoverPicker::Went went = covers_.act(app, a);
        if (went != CoverPicker::Went::Stay) row_ = 1, app.mixer.sfx(went == CoverPicker::Went::Done ? "ok" : "nav");
    }

    void draw_done(App& app, Canvas& c, const Rect& r) {
        const Theme& t = app.theme();
        const float in = step_time_;
        const int button = 20;
        const int banner_h = std::max(40, std::min(r.h * 30 / 100, r.w * 224 / 1128));
        const Rect banner{r.x, r.y, r.w, banner_h};
        const int bump = covers_.changed() < 0.2f ? int(std::lround((1 - ease_out(covers_.changed() / 0.2f)) * 3)) : 0;
        // The avatar overlaps the cover with a gap around it. Restore the original background
        // there, so it works with any theme.
        const int side = std::clamp(r.h * 26 / 100, 40, 80);
        const int drop = int(std::lround((1 - ease_out(std::min(1.f, in / 0.32f))) * 18));
        const Rect cat{r.x + 12, banner.bottom() - side / 2 - drop, side, side};
        const Rect rim = cat.grown(4);
        const int rr = app.look.tile() + 4;
        const Image before = c.image();
        covers_.draw_cover(app, c, banner.moved(0, -bump), std::min(1.f, in / 0.3f));
        Image after = c.image();
        for (int y = std::max(0, rim.y); y < std::min(c.h(), rim.bottom()); ++y)
            for (int x = std::max(0, rim.x); x < std::min(c.w(), rim.right()); ++x) {
                const int lx = x - rim.x, ly = y - rim.y;
                const int dx = std::max({0, rr - lx, lx - (rim.w - 1 - rr)}), dy = std::max({0, rr - ly, ly - (rim.h - 1 - rr)});
                if (dx * dx + dy * dy <= rr * rr) after.at(x, y) = before.at(x, y);
            }
        c.restore(after);
        draw_avatar(c, cat, cat_.avatar, app.look.tile(), &cat_.picture);
        const int tx = cat.right() + 14, ty = banner.bottom() + 7;
        const std::string name = upper(name_.text);
        const bool big = Canvas::text_width(name, Font::Big) <= r.right() - tx;
        c.text(tx, ty, big ? name : ellipsis(name, r.right() - tx), t.text, big ? Font::Big : Font::Small);
        const Tint& tint = tint_of(app.settings.tint);
        std::string about = std::string(app.settings.portuguese ? "português" : "english") + "  //  " + (app.settings.dark ? tr("escuro", "dark") : tr("claro", "light")) + " " + tr(tint.pt, tint.en);
        if (first_) about += "  //  " + std::to_string(app.library.games().size() + app.library.waiting().size()) + tr(" jogos", " games");
        c.text(tx, ty + (big ? 16 : 10), ellipsis(upper(about), r.right() - tx), t.dim);

        const Rect covers{r.x, cat.bottom() + 10, r.w, r.bottom() - button - 8 - cat.bottom() - 10};
        app.spots.pick(c, covers, row_, 0), app.spots.add(c, covers, nullptr), app.spots.quiet();
        covers_.draw(app, c, covers, row_ == 0, in);

        const Rect go{r.x, r.bottom() - button, r.w, button};
        app.spots.pick(c, go, row_, 1);
        c.fill_round(go, row_ == 1 ? app.look.accent : mix(t.panel_light, t.panel, 0.3f), app.look.key());
        c.text_center(go.cx(), go.y + (go.h - 5) / 2, tr("concluir", "finish"), row_ == 1 ? brand::ink : t.text);
        if (row_ == 1) draw_focus(app, c, go, app.look.key());
    }

    std::string line(App& app) const {
        if (intro_ == Intro::Talk) return tr(kIntroLines[intro_line_].pt, kIntroLines[intro_line_].en);
        if (intro_ != Intro::Over) return "";
        switch (step()) {
            case Step::Language:
                switch (picker_.part()) {
                    case LookPicker::Mode: return tr("claro ou escuro? eu gosto dos dois", "light or dark? i like both");
                    case LookPicker::Panels: return tr("de que cor ficam os painéis?", "what colour are the panels?");
                    case LookPicker::Glass: return tr("painel de vidro ou sólido?", "glass panels or solid ones?");
                    case LookPicker::GlassTune: return tr("e o vidro, como você prefere?", "and the glass, how do you like it?");
                    case LookPicker::Focus: return tr("e qual cor brilha onde você está?", "and what colour shines where you are?");
                    case LookPicker::Corner: return tr("cantos redondinhos ou retinhos?", "round corners or straight ones?");
                    default: return tr("primeiro: como a gente conversa?", "first: how do we talk?");
                }
            case Step::Account: return account_.shows_code() ? tr("anota aí, hein!", "write it down, ok?") : tr("já nos conhecemos?", "have we met before?");
            case Step::Name: return tr("e como eu te chamo?", "and what do i call you?");
            case Step::Cat: {
                if (cat_.avatar.picture) return tr("ficou a sua cara!", "that is so you!");
                if (cat_.changes() == 0 && cat_.part() == AvatarPicker::Face) return std::string(tr("prazer, ", "nice to meet you, ")) + name_.text + tr("! escolha o seu ícone", "! pick your icon");
                if (cat_.part_changes() == 0)
                    switch (cat_.part()) {
                        case AvatarPicker::Fur: return tr("e a cor do pelo?", "and the colour of the fur?");
                        case AvatarPicker::Marks: return tr("listras, manchas ou nada?", "stripes, spots or none?");
                        case AvatarPicker::Behind: return tr("qual cor fica atrás de você?", "what colour goes behind you?");
                        case AvatarPicker::Print: return tr("e uma estampa no fundo?", "and a print behind?");
                        default: break;
                    }
                const char* said[] = {tr("que estiloso!", "so stylish!"), tr("miau! gostei", "meow! i like it"), tr("esse é dos bons", "that one is good"),
                                      tr("hmm... e se for outro?", "hmm... what about another?")};
                return said[(cat_.changes() / 3) % 4];
            }
            case Step::Discord: return tr("conto o que você joga?", "do i say what you play?");
            case Step::Games:
                return app.library.games().empty() && app.library.waiting().empty() ? tr("não achei jogos ainda... tudo bem!", "no games yet... that is fine!")
                                                   : tr("olha só o que eu achei!", "look what i found!");
            case Step::Done:
                return row_ == 0 ? tr("e uma capa pro seu perfil!", "and a cover for your profile!") : tr("tudo pronto! vamos lá?", "all set! shall we?");
        }
        return "";
    }
    // Voice of the mascot. The pitch depends on the word, so it always sounds the same.
    void meow(App& app, double dt) {
        meow_wait_ -= float(dt);
        const std::string all = upper(said_);
        const int said = int(said_time_ * 38);
        int at = 0, started = 0;
        uint32_t hash = 2166136261u;
        bool in_word = false;
        for (size_t i = 0; i < all.size() && at < said; ++i) {
            const uint8_t ch = uint8_t(all[i]);
            if ((ch & 0xc0) == 0x80) continue;  // UTF-8 continuation byte.
            const bool letter = ch != ' ';
            if (letter && !in_word) {
                started++, hash = 2166136261u;
                for (size_t j = i; j < all.size() && all[j] != ' '; ++j) hash = (hash ^ uint8_t(all[j])) * 16777619u;
            }
            in_word = letter, at++;
        }
        if (started > meowed_ && meow_wait_ <= 0) {
            app.mixer.sfx("meow", 0.92f + float(hash % 4) * 0.03f);
            meowed_ = started, meow_wait_ = 0.28f;
        }
    }
    int meowed_ = 0;
    float meow_wait_ = 0;

    struct Spot { int x, floor; };
    Spot guide_spot(App& app, const Canvas& c) const {
        const int side = std::clamp(c.w() * 30 / 100, 150, 230), bottom = c.h() - 12 - hints_height(app) - 8;
        return {16 + (side - 16 - app.guide.w * pet_scale(app, c)) / 2, bottom - 6};
    }
    // Integer scale that fits in its column.
    static int pet_scale(const App& app, const Canvas& c) {
        const int side = std::clamp(c.w() * 30 / 100, 150, 230);
        return std::clamp(std::min((side - 40) / std::max(1, app.guide.w), (c.h() - 200) / std::max(1, app.guide.h)), 1, 3);
    }
    void draw_pet(App&, Canvas& c, const Sheet& sheet, int frame, int x, int floor, int scale, int lift = 0) {
        c.frame(sheet, frame, x, floor - sheet.h * scale - lift, scale);
    }
    int pet_frame(App& app) const {
        const int half = app.guide.count() / 2, frame = int(app.time * 12) % std::max(1, half);
        return (int(said_time_ * 38) < letters(upper(line(app))) ? half : 0) + frame;
    }

    // Speech bubble with a typing effect. Its width is based on the full text, so it doesn't change
    // while typing.
    void draw_said(App& app, Canvas& c, int mid, int top, int most, int left, int right) {
        if (was_time_ < kBubbleOut) draw_bubble(app, c, was_said_, 0, 1 - ease_out(was_time_ / kBubbleOut), mid, top, most, left, right);
        const float in = said_time_ - (was_said_.empty() ? 0 : kBubbleOut * 0.5f);
        if (in > 0) draw_bubble(app, c, said_, int(in * 38) - 3, ease_back(std::min(1.f, in / kBubbleIn), app.look.bounce), mid, top, most, left, right);
    }
    static constexpr float kBubbleIn = 0.22f, kBubbleOut = 0.14f;
    void draw_bubble(App& app, Canvas& c, const std::string& line, int shown, float k, int mid, int top, int most, int left, int right) {
        const Theme& t = app.theme();
        const std::string all = upper(line);
        if (all.empty() || k <= 0.02f) return;
        auto wrap = [&](int width) {
            std::vector<std::string> rows{""};
            std::string word;
            auto put = [&](const std::string& w) {
                if (!rows.back().empty() && Canvas::text_width(rows.back() + " " + w) > width) rows.push_back("");
                rows.back() += (rows.back().empty() ? "" : " ") + w;
            };
            for (char ch : all)
                if (ch == ' ') put(word), word.clear();
                else word += ch;
            put(word);
            return rows;
        };
        std::vector<std::string> rows = wrap(most);
        for (int w = most - 4; w > 40; w -= 4)
            if (std::vector<std::string> fewer = wrap(w); fewer.size() == rows.size()) rows = std::move(fewer);
            else break;
        int widest = 0;
        for (const std::string& row : rows) widest = std::max(widest, Canvas::text_width(row));
        const int bw = widest + 20, bh = 12 + int(rows.size()) * 10;
        const Rect whole{std::clamp(mid - bw / 2, left, std::max(left, right - bw)), std::max(8, top - bh), bw, bh};
        const int tx = std::clamp(mid, whole.x + 12, whole.right() - 12);
        auto at = [&](int from, int to) { return int(std::lround(float(from) + float(to - from) * k)); };
        const Rect bubble{at(tx, whole.x), at(whole.bottom(), whole.y), std::max(8, at(0, whole.w)), std::max(8, at(0, whole.h))};
        draw_panel(app, c, bubble, true);
        const Color tail = mix(t.panel, t.edge, 0.12f);
        const int bx = std::clamp(tx, bubble.x + 4, bubble.right() - 4);
        for (int i = 0; i < 4; ++i) c.fill({bx - 3 + i, bubble.bottom() - 1 + i, 7 - 2 * i, 1}, tail);
        if (k < 0.97f) return;  // Only draw the text once the bubble has reached its full size.
        int said = shown;
        for (size_t i = 0; i < rows.size() && said > 0; ++i) {
            // Position it by the full line, so it doesn't move while typing.
            c.text(whole.cx() - Canvas::text_width(rows[i]) / 2, whole.y + 7 + int(i) * 10, first_letters(rows[i], said), t.text);
            said -= letters(rows[i]) + 1;
        }
    }
    std::string was_said_;
    bool said_portuguese_ = false;
    bool pressed_now_ = false;
    float was_time_ = 1;

    void draw_guide(App& app, Canvas& c, int side, int /*bottom*/) {
        const Sheet& cat = app.guide;
        const Spot at = guide_spot(app, c);
        const int scale = pet_scale(app, c);
        const int hop = int(std::sin(std::min(1.f, hop_time_ / 0.38f) * 3.1416f) * 16);
        draw_pet(app, c, cat, pet_frame(app), at.x, at.floor, scale, hop);
        const int top = at.floor - cat.h * scale - hop - 12;
        draw_said(app, c, at.x + cat.w * scale / 2, std::max(44 + 22, top), side - 16 - 20, 16, side);
    }

    void act_intro(App& app, Act a) {
        if (a == Act::Back || a == Act::Menu) {
            if (intro_ == Intro::Run) intro_ = Intro::Go, intro_time_ = walk_aside_;
            else if (intro_ != Intro::Go) intro_ = Intro::Go, intro_time_ = 0;
            app.mixer.sfx("back");
            return;
        }
        if (a != Act::Ok) return;
        if (intro_ == Intro::Run) intro_ = Intro::Talk, intro_time_ = 0, app.mixer.sfx("ok");
        else if (intro_ == Intro::Talk) {
            if (int(said_time_ * 38) < letters(upper(line(app)))) said_time_ = 1000;
            else if (intro_line_ + 1 < kIntroCount) intro_line_++, app.mixer.sfx("ok");
            else intro_ = Intro::Go, intro_time_ = 0;
        }
    }
    void update_intro(App& app, double dt) {
        intro_time_ += float(dt);
        // Footstep sounds, slightly different for each foot.
        const float walked = intro_ == Intro::Run ? (intro_time_ >= kWait && intro_time_ < kWait + walk_in_ ? intro_time_ - kWait : -1)
                             : intro_ == Intro::Go && intro_time_ < walk_aside_ ? intro_time_ : -1;
        if (walked >= 0) {
            const int step = int(walked * kStepFps * 2 / float(std::max(1, app.guide_run.count())));
            if (step != stepped_) stepped_ = step, app.mixer.sfx("step", step % 2 ? 1.12f : 1.f);
        } else stepped_ = -1;
        if (intro_ == Intro::Run && intro_time_ >= kWait + walk_in_) intro_ = Intro::Talk, intro_time_ = 0;
        if (intro_ == Intro::Go && intro_time_ >= walk_aside_) {
            intro_ = Intro::Over, entrance_ = Entrance{}, step_time_ = 0, said_time_ = 0, hop_time_ = 1;
            app.mixer.sfx("appear");
            picker_.start();
        }
    }
    void draw_intro(App& app, Canvas& c) {
        const Sheet& cat = app.guide;
        const Sheet& run = app.guide_run;
        const int big = pet_scale(app, c);
        const int mx = (c.w() - cat.w * big) / 2, mfloor = guide_spot(app, c).floor;
        // Constant speed, matched to the animation so the feet don't slide.
        const float speed = float(run.w * big) * kStepFps / float(std::max(1, run.count()));
        const int from = c.w() + 8;
        // Stored for update(), which doesn't know the canvas size.
        walk_in_ = float(from - mx) / speed;
        if (intro_ == Intro::Run) {
            if (intro_time_ < kWait) return draw_opening(app, c, opened_);
            const float walked = intro_time_ - kWait;
            if (walked < walk_in_)
                draw_pet(app, c, run, int(walked * kStepFps) % std::max(1, run.count()), int(std::lround(float(from) - speed * walked)), mfloor, big);
            else draw_pet(app, c, cat, pet_frame(app), mx, mfloor, big);
        } else if (intro_ == Intro::Talk) {
            draw_pet(app, c, cat, pet_frame(app), mx, mfloor, big);
            draw_said(app, c, c.w() / 2, mfloor - cat.h * big - 10, std::min(c.w() - 40, 300), 16, c.w() - 16);
        } else {
            const bool narrow = c.w() < 520;
            const Spot to = narrow ? Spot{mx, -8} : guide_spot(app, c);
            walk_aside_ = std::max(0.2f, float(std::abs(mx - to.x)) / speed);
            const float k = std::min(1.f, intro_time_ / walk_aside_);
            const int x = int(std::lround(float(mx) + float(to.x - mx) * k)), floor = int(std::lround(float(mfloor) + float(to.floor - mfloor) * k));
            draw_pet(app, c, run, int(intro_time_ * kStepFps) % std::max(1, run.count()), x, floor, big);
            draw_said(app, c, c.w() / 2, mfloor - cat.h * big - 10, std::min(c.w() - 40, 300), 16, c.w() - 16);
        }
        draw_hints(app, c, hints(app), c.w() - 16, c.h() - 12, entrance_, turn::actions);
        draw_opening(app, c, opened_);
    }
    Intro intro_ = Intro::Over;
    int intro_line_ = 0, stepped_ = -1;  // Last step that played a sound.
    float intro_time_ = 0, opened_ = 0, hop_time_ = 0;
    mutable float walk_in_ = 3, walk_aside_ = 1.5f;

    void draw_progress(App& app, Canvas& c) {
        const Theme& t = app.theme();
        const int n = int(steps_.size()), w = 14, wide = 34, gap = 5, total = (n - 1) * w + wide + (n - 1) * gap;
        int x = (c.w() - total) / 2;
        const float grow = ease_out(std::min(1.f, step_time_ / 0.3f));
        for (int i = 0; i < n; ++i) {
            const int pw = i == at_ ? w + int(float(wide - w) * grow) : (i == at_ - dir_ && step_time_ < 0.3f ? wide - int(float(wide - w) * grow) : w);
            const Rect p{x, 16, pw, 6};
            if (i < at_) c.fill_round(p, app.look.accent, 3);
            else if (i == at_) {
                c.fill_round(p, t.panel_light, 3);
                static Image mask;
                if (mask.w != p.w) {
                    Canvas m;
                    m.resize(p.w, p.h), m.clear(0), m.fill_round({0, 0, p.w, p.h}, rgb(0xffffff), 3), mask = m.image();
                }
                draw_accent(app, c, mask, p.x, p.y);
            } else c.fill_round(p, mix(t.panel_light, t.back, 0.4f), 3);
            x += pw + gap;
        }
    }

    std::vector<Hint> hints(App& app) const {
        if (intro_ != Intro::Over) return {{Act::Ok, tr("continuar", "next")}, {Act::Back, tr("pular", "skip")}};
        switch (step()) {
            case Step::Account: return account_.hints(app);
            case Step::Name: return name_.hints(app, tr("voltar", "back"));
            case Step::Done:
                if (row_ == 1) return {{Act::Ok, tr("concluir", "finish")}, {Act::Back, tr("voltar", "back")}};
                return {{Act::Ok, covers_.verb()}, {Act::Back, tr("voltar", "back")}};
            case Step::Language: return {{Act::Ok, !picker_.last() ? app.canvas.w() < 300 ? tr("próxima", "next") : tr("próxima parte", "next part") : tr("continuar", "next")}, {Act::Back, tr("voltar", "back")}};
            case Step::Cat: return cat_.hints(tr("continuar", "next"));
            case Step::Discord: return {{Act::Ok, tr("escolher", "select")}, {Act::Back, tr("voltar", "back")}};
            default: return {{Act::Ok, tr("continuar", "next")}, {Act::Back, tr("voltar", "back")}};
        }
    }

    bool first_;
    std::vector<Step> steps_;
    AccountPage account_{AccountPage::Of::FirstSteps};
    int at_ = 0, dir_ = 1, row_ = 0;
    AvatarPicker cat_;
    CoverPicker covers_;
    std::string said_;
    float said_time_ = 0;
    TextEntry name_;
    float step_time_ = 0, leaving_ = -1;
    bool gone_ = false;
    Entrance entrance_;
    bool was_portuguese_ = false;
    LookPicker picker_{LookPicker::Language, std::random_device{}()};
};

}  // namespace

std::unique_ptr<Screen> make_welcome(App& app, bool first) { return std::make_unique<Welcome>(app, first); }

}  // namespace catui
