// Profile selection screen, with an extra card to create a new one.
#include <algorithm>
#include <cmath>

#include "ui/entrance.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

class ProfilesScreen final : public Screen {
public:
    const char* name() const override { return "profiles"; }
    bool backdrop() const override { return true; }
    bool outside() const override { return true; }
    ProfilesScreen(App& app, bool behind) {
        app.profiles.refresh();
        at_ = std::max(0, app.profiles.active_index());
        if (behind) entrance_.rest();
    }

    bool goes_back() const override { return false; }
    void act(App& app, Act a) override {
        if (chosen_ >= 0) return;
        const int n = count(app);
        if ((a == Act::Left && at_ > 0) || (a == Act::Right && at_ < n - 1)) at_ += a == Act::Right ? 1 : -1, app.mixer.sfx("nav");
        else if (a == Act::Ok && at_ == int(app.profiles.all().size())) app.mixer.sfx("open"), app.show(make_welcome(app, false));
        else if (a == Act::Ok && app.plays_elsewhere(app.profiles.all()[size_t(at_)].id)) app.mixer.sfx("back"), app.alert(tr("esse perfil está aberto em outra janela", "that profile is open in another window"));
        else if (a == Act::Ok)
            chosen_ = at_, leaving_ = 0, into_ = theme_of(app.profiles.all()[size_t(at_)]).back, app.mixer.sfx("profile");
    }

    void update(App& app, double dt) override {
        entrance_.update(app.look, dt);
        if (chosen_ < 0) return;
        leaving_ += float(dt);
        if (leaving_ >= kLeaving && !gone_) {
            gone_ = true;
            app.use_profile(app.profiles.all()[size_t(chosen_)].id);
            app.show(make_home(app));
        }
    }

    void draw(App& app, Canvas& c) override {
        const Theme& t = app.theme();
        draw_pattern(app, c);
        const float leave = chosen_ < 0 ? 0 : std::min(1.f, leaving_ / kLeaving);
        const int bw = c.w() - 32, bh = std::min(bw * 224 / 1128, c.h() * 30 / 100);
        const Rect banner{16, 12, bw, bh};
        const bool titled = Canvas::text_width(tr("quem vai jogar?", "who is playing?"), Font::Big) + 36 <= bw / 2;
        entrance_.piece(c, banner.grown(14), turn::panel, [&](Canvas& on) { draw_banner(app, on, banner, titled); });

        const bool under = !titled;
        if (under) entrance_.piece(c, {0, banner.bottom(), c.w(), 40}, turn::player, [&](Canvas& on) {
            const std::string title = tr("quem vai jogar?", "who is playing?");
            on.text(18, banner.bottom() + 12, title, t.text, Canvas::text_width(title, Font::Big) + 34 <= c.w() ? Font::Big : Font::Small);
            on.text(18, banner.bottom() + 28, ellipsis(tr("escolha o seu perfil", "choose your profile"), c.w() - 36), t.dim);
        });
        const int top = banner.bottom() + (under ? 40 : 0);
        const int n = count(app), gap = 12, h = 128, room = c.h() - 12 - hints_height(app) - 8 - top;
        const int w = std::clamp((c.w() - 32 - (n - 1) * gap) / std::max(1, n), 56, 100);
        const int x0 = (c.w() - (n * w + (n - 1) * gap)) / 2, y = top + std::max(8, (room - h) / 2);
        for (int i = 0; i < n; ++i) {
            Rect r{x0 + i * (w + gap), y, w, h};
            float alpha = 1;
            if (chosen_ >= 0 && i != chosen_) r = r.moved(0, int(leave * leave * 40)), alpha = 1 - leave;
            if (chosen_ == i) r = r.moved(0, -int(std::sin(std::min(1.f, leaving_ / 0.3f) * 3.1416f) * 10));
            if (alpha <= 0) continue;
            if (chosen_ < 0) app.spots.pick(c, r, at_, i);
            entrance_.piece(c, r.grown(14), turn::tile(i, 0), [&](Canvas& on) {
                if (alpha >= 1) return draw_card(app, on, r, i);
                fade_.layer_of(c, r.grown(14));
                draw_card(app, fade_, r, i);
                on.stretch(fade_, r.grown(14), 1 - 0.12f * leave, 1 - 0.12f * leave, 0, alpha);
            });
        }
        const bool adding = at_ == int(app.profiles.all().size());
        draw_hints(app, c, {{Act::Ok, adding ? tr("criar", "create") : tr("jogar", "play")}}, c.w() - 16, c.h() - 12, entrance_, turn::actions);
        if (chosen_ >= 0) c.dim(into_, std::clamp((leaving_ - kLeaving * 0.55f) / (kLeaving * 0.45f), 0.f, 1.f));
        draw_opening(app, c, entrance_.time());
    }

private:
    static constexpr float kLeaving = 0.55f;
    int count(const App& app) const { return int(app.profiles.all().size()) + (app.profiles.can_add() ? 1 : 0); }

    void draw_banner(App& app, Canvas& c, const Rect& r, bool titled) {
        static const auto cover = std::make_shared<const Image>(load_image(asset_path("art/cover_lc.png").string()));
        const Theme& t = app.theme();
        draw_panel(app, c, r);
        const Rect pic = r.grown(-2);
        const int radius = std::max(0, app.look.panel() - 2);
        // Fill below the image too, since its edges are blended at fractional scales.
        c.fill_round(r.grown(-1), t.panel, radius + 1);
        if (cover->empty()) return;
        const int w = titled ? std::min(pic.w, pic.h * cover->w / cover->h) : pic.w;
        const Rect art{pic.right() - w, pic.y, w, pic.h};
        if (fitted_.w != art.w || fitted_.h != art.h) fitted_ = cover_fit(*cover, art.w, art.h);
        c.fine(cover, fitted_, art, radius, 1, 0, 0);
        if (!titled) return;
        const std::string title = tr("quem vai jogar?", "who is playing?");
        const int x = pic.x + 18, y = pic.y + pic.h / 2 - 12;
        const int from = std::max(art.x, x + Canvas::text_width(title, Font::Big)), over = pic.w * 26 / 100;
        c.fill_round({art.x, pic.y, from - art.x, pic.h}, t.panel, radius);
        c.fill({art.x + radius, pic.y, from - art.x - radius, pic.h}, t.panel);
        draw_veil(c, veil_, {from, pic.y, over, pic.h}, t.panel);
        c.text(x, y, title, t.text, Font::Big);
        c.text(x, y + 17, ellipsis(tr("escolha o seu perfil", "choose your profile"), pic.w * 2 / 5), t.dim);
    }

    void draw_card(App& app, Canvas& c, const Rect& r, int i) {
        const Theme& t = app.theme();
        const bool on = i == at_;
        draw_panel(app, c, r);
        const int side = r.w - 20;
        Rect pic{r.x + 10, r.y + 10, side, side};
        const auto& all = app.profiles.all();
        if (i < int(all.size())) {
            if (on) pic = pic.moved(0, int(std::lround(std::sin(app.time * 2.6) * app.look.floating * 0.5f)));
            draw_avatar(c, pic, all[size_t(i)], app.look.tile());
            c.text_center(r.cx(), r.bottom() - 20, ellipsis(all[size_t(i)].name, r.w - 12), on ? t.text : t.dim);
        } else {
            c.fill_round(pic, mix(t.panel, t.back, 0.35f), app.look.tile());
            const Color plus = on ? t.text : t.dim;
            c.fill({pic.cx() - 7, pic.cy() - 1, 15, 3}, plus);
            c.fill({pic.cx() - 1, pic.cy() - 7, 3, 15}, plus);
            c.text_center(r.cx(), r.bottom() - 20, ellipsis(tr("novo perfil", "new profile"), r.w - 12), plus);
        }
        if (on) draw_focus(app, c, r, app.look.panel());
    }

    Entrance entrance_;
    Canvas fade_;
    Image fitted_, veil_;
    int at_ = 0, chosen_ = -1;
    float leaving_ = 0;
    Color into_ = 0;
    bool gone_ = false;
};

}  // namespace

std::unique_ptr<Screen> make_profiles(App& app, bool behind) { return std::make_unique<ProfilesScreen>(app, behind); }

}  // namespace catui
