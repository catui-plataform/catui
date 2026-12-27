#include "ui/profile_edit.hpp"

#include <algorithm>
#include <cmath>

#include "ui/badge.hpp"

namespace catui {

static constexpr int kW = 452, kH = 254, kSmallW = 320, kCard = 150, kRowGap = 4;
static constexpr Turn row_in(int i) { return {0.02f + 0.03f * float(i), 0.24f, 0.95f, 3}; }

static Rect popup_of(App& app, int cw, int ch, float small, float large) {
    auto between = [&](int from, int to) { return from + int(std::lround(float(to - from) * small)); };
    const int whole = std::min(kW, cw - 20), w = between(whole, std::min(kSmallW, whole));
    const int h = std::min(between(whole < 300 ? kH + 60 : kH, app.account.password ? 160 : 134) + popup_foot(app), ch - 24);
    if (large > 0) {
        const int lw = w + int(std::lround(float(std::min(TuneEdit::kW, cw - 12) - w) * large)), lh = h + int(std::lround(float(std::min(TuneEdit::kH + popup_foot(app), ch - 12) - h) * large));
        return {(cw - lw) / 2, (ch - lh) / 2, lw, lh};
    }
    return {(cw - w) / 2, (ch - h) / 2, w, h};
}

void PageColor::draw(App& app, Canvas& c, const Rect& r, const std::string& tint, int radius) {
    const Theme& t = app.theme();
    const Color hue = tint.empty() ? 0 : tint_of(tint).hue;
    if (!hue && !radius) return;
    const Color of = hue ? mix(t.back, hue, app.settings.dark ? 0.5f : 0.42f) : t.back;
    if (image.w != r.w || image.h != r.h || made != of) {
        image = Image(r.w, r.h), made = of;
        for (int y = 0; y < r.h; ++y) {
            const float k = float(y) / float(std::max(1, r.h - 1));
            const Color line = see_through(mix(of, t.back, 0.6f * k), radius ? 1 : 0.94f - 0.34f * k);
            for (int x = 0; x < r.w; ++x)
                if (in_round(x, y, r.w, r.h, radius)) image.at(x, y) = line;
        }
    }
    c.blend(image, r.x, r.y);
}

Color tinted(const std::string& tint, Color base, float much) { return tint.empty() ? base : mix(base, tint_of(tint).hue, much); }

void ProfileHead::draw(App& app, Canvas& c, const Rect& r, const PageLook& page, int change) {
    const Theme& t = app.theme();
    const Profile* me = app.profiles.active();
    if (!me) return;
    if (of_ != change) {
        of_ = change, cover_.forget();
        own_ = me->banner == kOwnBanner ? load_image((profile_folder(*me) / "banner.png").string()) : Image();
    }
    const Color ground = tinted(page.color, t.panel, 0.13f);
    const Rect pic = r.grown(-2);
    const int radius = std::max(0, app.look.panel() - 2), face = std::min(70, r.h - 24), x = pic.x + 14 + face + 14;
    draw_panel(app, c, r);
    // Fill below the image too, since its edges are blended at fractional scales.
    c.fill_round(r.grown(-1), ground, radius + 1);
    // Measure the text first, the cover starts after it.
    const Level level = level_of(me->xp);
    const std::string at = tr("nível ", "level ") + std::to_string(level.level), xp = std::to_string(level.into) + "/" + std::to_string(level.need) + " xp";
    const int most = std::max(40, std::min(pic.w * 46 / 100, pic.right() - 14 - x));
    const bool big = Canvas::text_width(app.settings.player, Font::Big) <= most;
    const std::string name = ellipsis(app.settings.player, most, big ? Font::Big : Font::Small), phrase = ellipsis(page.phrase.empty() ? tr("escreva uma frase sua", "write a phrase of yours") : page.phrase, most);
    int said = std::max({Canvas::text_width(name, big ? Font::Big : Font::Small), Canvas::text_width(phrase), std::min(most, 120)});
    const std::string handle = app.account.in() ? handle_text(app.account.name) : "";
    const int after = x + Canvas::text_width(name, big ? Font::Big : Font::Small) + 7, handle_w = Canvas::text_width(handle, Font::Thin);
    const bool named = !handle.empty() && after + handle_w <= x + most;
    if (named) said = std::max(said, after + handle_w - x);
    const int song_x = named ? after + handle_w + 7 : after;
    const int song_w = tune_tag_width(page.song);
    const bool sung = !page.song.empty(), beside = song_x + song_w <= x + most;
    if (sung && beside) said = std::max(said, song_x + song_w - x);
    const int tags = badges_width(app.account.tags);
    if (tags) said = std::max(said, std::min(most, tags));
    const bool wide = r.w > 330;
    cover_.draw(app, c, pic, me->banner, 1, &own_, true, radius);
    const int from = wide ? x + said + 6 : pic.right() - pic.w / 4, over = std::min(pic.w * 28 / 100, pic.right() - radius - from);
    c.fill_round({pic.x, pic.y, from - pic.x, pic.h}, ground, radius), c.fill({pic.x + radius, pic.y, from - pic.x - radius, pic.h}, ground);
    if (over > 0) draw_veil(c, veil_, {from, pic.y, over, pic.h}, ground);
    app.player_bubble.draw_me(app, c, pic.x + 14 + face / 2, r.cy(), face);
    // the song takes a line of its own if it doesn't fit beside the name
    const int line = sung && !beside ? kTuneTagH + 2 : 0;
    int y = r.cy() - (tags ? 37 : 25) - line / 2;
    c.text(x, y + (big ? 0 : 4), name, t.text, big ? Font::Big : Font::Small);
    if (named) c.text(after, y + 4, handle, mix(t.dim, t.text, 0.4f), Font::Thin);
    song_ = {beside ? song_x : x, beside ? y - 1 : y + 27, song_w, kTuneTagH};
    ground_ = ground;
    c.text(x, y + 17, phrase, page.phrase.empty() ? mix(t.dim, ground, 0.4f) : t.dim);
    y += line;
    tags_ = {x, y + 30, most, tags ? kBadge : 0};
    y += tags ? 57 : 35;
    const int bar = std::min(most, 120);
    c.text(x, y, at, t.text);
    if (Canvas::text_width(at) + Canvas::text_width(xp, Font::Thin) + 8 <= bar) c.text(x + bar - Canvas::text_width(xp, Font::Thin), y, xp, t.dim, Font::Thin);
    c.fill_round({x, y + 10, bar, 5}, mix(t.panel_light, ground, 0.2f), 2);
    if (const int done = bar * level.into / std::max(1, level.need); done > 0) c.fill_round({x, y + 10, std::max(5, done), 5}, app.look.accent, 2);
}

void ProfileHead::draw_over(App& app, Canvas& c, const PageLook& page) const {
    if (tags_.h) draw_badges(app, c, tags_.x, tags_.y, tags_.w, app.account.tags);
    if (!page.song.empty()) draw_tune_tag(app, c, song_.x, song_.y, page.song, ground_);
}

void ProfileEdit::open(App& app, PageLook& page) {
    show_ = &page, open_ = true, page_ = kRows, row_ = 0, small_ = large_ = 0, focus_ = 0, since_ = 9, rows_in_ = {};
    const Profile* me = app.profiles.active();
    own_ = me && me->banner == kOwnBanner ? load_image((profile_folder(*me) / "banner.png").string()) : Image();
    card_cover_.forget();
    app.mixer.sfx("open");
}

void ProfileEdit::open_page(App& app, Row row) {
    const Profile& me = *app.profiles.active();
    if (const std::string wait = rename_wait_text(app.account); row == Handle && !wait.empty())
        return app.mixer.sfx("back"), app.alert(tr("dá pra trocar o @ de novo ", "the @ can be changed again ") + wait);
    page_ = row, since_ = 0;
    app.input.dropped.clear(), app.input.typed.clear();
    if (row == Photo) photo_.start(me.avatar, profile_picture(me));
    if (row == Cover) cover_.start(me.banner, own_);
    if (row == Name) entry_.start(app.settings.player, 14);
    if (row == Handle) handle_.start(app);
    if (row == Phrase) entry_.start(show_->phrase, PageLook::kPhrase);
    if (row == Song) song_.tune = show_->song, song_.start(app);
    app.mixer.sfx("open");
}

void ProfileEdit::leave_page(App& app, const char* sound) {
    Profile me = *app.profiles.active();
    if (page_ == Photo) {
        const fs::path file = profile_folder(me) / "avatar.png";
        std::error_code ec;
        if (photo_.avatar.picture) save_png(file.string(), photo_.picture);
        else fs::remove(file, ec);
        me.avatar = photo_.avatar, app.profiles.update(me), app.picture_changed();
    } else if (page_ == Cover) {
        const fs::path file = profile_folder(me) / "banner.png";
        std::error_code ec;
        if (cover_.banner == kOwnBanner) save_png(file.string(), own_ = cover_.own);
        else fs::remove(file, ec);
        me.banner = cover_.banner, app.profiles.update(me), card_cover_.forget();
    } else if (page_ == Name) {
        me.name = app.settings.player = entry_.text;
        app.profiles.update(me), app.settings.save();
    } else if (page_ == Phrase) show_->phrase = entry_.text, show_->save();
    page_ = kRows, rows_in_ = {}, ++changes_;
    app.mixer.sfx(sound);
}

void ProfileEdit::wear_colour(App& app, int tint) {
    show_->color = tint ? tints()[size_t(tint)].id : "";
    show_->save(), ++changes_, app.mixer.sfx("nav");
}

void ProfileEdit::act(App& app, Act a) {
    if (!open_ || choosing_file()) return;
    if (page_ == Photo) {
        if (const AvatarPicker::Went went = photo_.act(app, a); went != AvatarPicker::Went::Stay) leave_page(app, went == AvatarPicker::Went::Done ? "ok" : "back");
        return;
    }
    if (page_ == Cover) {
        if (a == Act::Back || a == Act::Menu) leave_page(app, "back");
        else if (cover_.act(app, a) == CoverPicker::Went::Done) leave_page(app, "ok");
        return;
    }
    if (page_ == Handle) {
        if (handle_.act(app, a) == OwnPage::Went::Back) page_ = kRows, rows_in_ = {};
        return;
    }
    if (page_ == Song) {
        if (song_.act(app, a) == OwnPage::Went::Back) page_ = kRows, rows_in_ = {}, ++changes_;
        return;
    }
    if (page_ == Name || page_ == Phrase) {
        const TextEntry::Went went = entry_.act(app, a);
        if (went == TextEntry::Went::Back) page_ = kRows, rows_in_ = {}, app.mixer.sfx("back");
        else if (went == TextEntry::Went::Done && page_ == Name && letters(entry_.text) == 0) entry_.refuse(), app.mixer.sfx("back");
        else if (went == TextEntry::Went::Done) leave_page(app, "ok");
        return;
    }
    if (a == Act::Back || a == Act::Menu) open_ = false, app.mixer.sfx("back");
    else if (a == Act::Up || a == Act::Down) {
        if (const int to = std::clamp(row_ + (a == Act::Down ? 1 : -1), 0, kRows - 1); to != row_) row_ = to, app.mixer.sfx("nav");
    } else if (row_ == Colour && (a == Act::Left || a == Act::Right || a == Act::Ok)) {
        const int n = int(tints().size()), at = int(&tint_of(show_->color) - tints().data());
        const int to = (at + (a == Act::Left ? n - 1 : 1)) % n;
        wear_colour(app, to);
    } else if (a == Act::Ok) open_page(app, Row(row_));
}

void ProfileEdit::update(App& app, double dt) {
    out_ = std::clamp(out_ + float(dt) / (open_ ? 0.26f : -0.18f), 0.f, 1.f);
    rows_in_.update(app.look, dt), since_ += float(dt);
    focus_ = follow(focus_, float(row_), dt, 22);
    small_ = still() ? float(wants_small()) : std::clamp(small_ + float(dt) / (wants_small() ? 0.18f : -0.18f), 0.f, 1.f);
    large_ = still() ? float(composing()) : std::clamp(large_ + float(dt) / (composing() ? 0.18f : -0.18f), 0.f, 1.f);
    if (song_.take_change()) show_->song = song_.tune, show_->save();
    if (!open_) return;
    if (page_ == Song) song_.update(app, dt);
    else if (page_ == Photo) photo_.update(app, dt);
    else if (page_ == Cover) cover_.update(app, dt);
    else if (page_ == Handle) {
        handle_.update(app, dt);
        if (handle_.done()) page_ = kRows, rows_in_ = {}, ++changes_;
    } else if (typing()) entry_.update(app, dt);
}

void ProfileEdit::draw(App& app, Canvas& c) {
    if (!is_seen()) return;
    std::vector<Hint> hints;
    if (page_ == Photo) hints = photo_.hints(tr("pronto", "done"));
    else if (page_ == Cover) hints = cover_.hints();
    else if (page_ == Handle) hints = handle_.hints(app);
    else if (page_ == Song) hints = song_.hints(app);
    else if (page_ < kRows) hints = entry_.hints(app, tr("voltar", "back"));
    else if (row_ == Colour) hints = {{Act::Left, tr("trocar", "change")}, {Act::Back, tr("fechar", "close")}};
    else hints = {{Act::Ok, tr("editar", "edit")}, {Act::Back, tr("fechar", "close")}};
    draw_popup(app, c, layer_, popup_of(app, c.w(), c.h(), ease_out(small_), ease_out(large_)), out_, open_, std::move(hints), [&](Canvas& on, const Rect& body) {
        const Rect in = body.grown(-12);
        if (page_ == Photo) return photo_.draw(app, on, in, app.settings.player);
        if (page_ == Name) return entry_.draw(app, on, in, tr("nome de exibição", "display name"), tr("como você quer ser chamado?", "what should we call you?"), since_);
        if (page_ == Handle) return handle_.draw(app, on, in);
        if (page_ == Song) return song_.draw(app, on, in);
        if (page_ == Phrase) return entry_.draw(app, on, in, tr("a sua frase", "your phrase"), tr("algo sobre você", "something about you"), since_);
        if (page_ == Cover) {
            const Rect top{in.x, in.y, in.w, std::min(in.h * 40 / 100, in.w * 224 / 1128)};
            cover_.draw_cover(app, on, top, 1, true);
            return cover_.draw(app, on, {in.x, top.bottom() + 10, in.w, in.bottom() - top.bottom() - 10}, true, since_);
        }
        const bool narrow = body.w < 300;
        const Rect card = narrow ? Rect{in.x, in.y, in.w, 92} : Rect{in.x, in.y, kCard, in.h};
        draw_card(app, on, card);
        draw_rows(app, on, narrow ? Rect{in.x, card.bottom() + 10, in.w, in.bottom() - card.bottom() - 10} : Rect{card.right() + 14, in.y, in.right() - card.right() - 14, in.h});
    }, changes_, large_ > 0 ? std::min(TuneEdit::kW, c.w() - 12) : std::min(kW, c.w() - 20), 0.6f * large_);
}

void ProfileEdit::draw_card(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    const Profile* me = app.profiles.active();
    if (!me) return;
    const int radius = app.look.tile(), side = std::min(64, r.h * 44 / 100), lift = still() ? 0 : int(std::lround(std::sin(float(app.time) * 1.8f)));
    color_.draw(app, c, r, show_->color, radius);
    const Rect cover{r.x + 4, r.y + 4, r.w - 8, r.h * 34 / 100};
    card_cover_.draw(app, c, cover, me->banner, 1, &own_, true, std::max(0, radius - 3));
    const Rect face{r.cx() - side / 2, cover.bottom() - side / 2 + lift, side, side};
    c.fill_round(face.grown(3), color_.made, app.look.round(float(side) / 5) + 3);
    draw_avatar(c, face, *me, app.look.round(float(side) / 5));
    const bool big = Canvas::text_width(upper(app.settings.player), Font::Big) <= r.w - 12;
    int y = cover.bottom() + side / 2 + 9;
    c.text_center(r.cx(), y, big ? app.settings.player : ellipsis(app.settings.player, r.w - 12), t.text, big ? Font::Big : Font::Small);
    y += big ? 15 : 10;
    if (app.account.in()) c.text_center(r.cx(), y, ellipsis(handle_text(app.account.name), r.w - 12, Font::Thin), mix(t.dim, t.text, 0.4f), Font::Thin), y += 12;
    for (const std::string& line : wrap(show_->phrase, r.w - 16)) {
        if (y + 6 > r.bottom() - 4) break;
        c.text_center(r.cx(), y, line, t.dim), y += 9;
    }
}

void ProfileEdit::draw_rows(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    static const char* const kNames[][2] = {{"foto", "picture"}, {"nome", "name"}, {"seu @", "your @"}, {"frase", "phrase"}, {"capa", "cover"}, {"cor da página", "page colour"}, {"música", "song"}};
    static const char* const* const kIcons[] = {mask::people, mask::pencil, mask::at, mask::info, mask::picture, mask::palette, mask::note};
    const int title = 20, pitch = std::min(40, (r.h - title + kRowGap) / kRows), radius = app.look.key();
    c.text(r.x + 2, r.y, ellipsis(tr("editar perfil", "edit profile"), r.w, Font::Big), t.text, Font::Big);
    const Profile* me = app.profiles.active();
    auto place = [&](float i) { return Rect{r.x, r.y + title + int(std::lround(i * float(pitch))), r.w, pitch - kRowGap}; };
    for (int i = 0; i < kRows && me; ++i) {
        const Rect at = place(float(i));
        rows_in_.piece(c, at.grown(4), row_in(i), [&](Canvas& on) {
            const bool lit = i == row_;
            app.spots.pick(on, at, row_, i);
            const int text_y = at.y + (at.h - 5) / 2;
            on.fill_round(at, lit ? t.panel_light : mix(t.panel_light, t.panel, 0.6f), radius);
            on.mask(kIcons[i], 7, at.x + 9, at.y + (at.h - 7) / 2, lit ? app.look.accent : t.dim);
            const char* name = tr(kNames[i][0], kNames[i][1]);
            if (i == Colour && at.w < 200) name = tr("cor", "colour");
            on.text(at.x + 25, text_y, name, lit ? t.text : t.dim);
            const int from = at.x + 25 + Canvas::text_width(name) + 10, right = at.right() - 9, room = right - from;
            if (i == Colour) {
                constexpr int gap = 3, least = 6;
                const int n = int(tints().size()), lines = room < n * (least + gap) - gap ? 2 : 1, across = (n + lines - 1) / lines;
                const int s = std::clamp((room - (across - 1) * gap) / across, least, lines > 1 ? least : 13), worn = int(&tint_of(show_->color) - tints().data());
                const int tall = lines * (s + gap) - gap, ring = lines > 1 ? 1 : 2;
                for (int k = 0; k < n; ++k) {
                    const Rect dot{right - (across - k % across) * (s + gap) + gap, at.y + (at.h - tall) / 2 + k / across * (s + gap), s, s};
                    app.spots.add(on, {dot.x - 1, lines > 1 ? dot.y - 1 : at.y, s + gap, lines > 1 ? s + gap : at.h}, nullptr, [this, k](App& app) { wear_colour(app, k); });
                    if (k == worn) on.fill_round(dot.grown(ring), t.text, app.look.round(float(s) / 2) + ring);
                    on.fill_round(dot, tints()[size_t(k)].hue ? tints()[size_t(k)].hue : t.back, app.look.round(float(s) / 2));
                }
                return;
            }
            std::string value = i == Name ? app.settings.player : i == Handle ? handle_text(app.account.name) : i == Phrase ? show_->phrase : "";
            if (i == Phrase && value.empty()) value = tr("escrever...", "write...");
            if (i == Song) value = show_->song.empty() ? tr("compor...", "compose...") : tr("toca na sua página", "plays on your page");
            if (i == Cover) value = me->banner == kOwnBanner ? tr("a sua imagem", "your picture") : tr(profile_banners()[size_t(me->banner)].pt, profile_banners()[size_t(me->banner)].en);
            if (i == Photo) {
                const Rect face{right - at.h + 8, at.y + 4, at.h - 8, at.h - 8};
                return draw_avatar(on, face, *me, std::max(2, radius - 2));
            }
            const std::string shown = ellipsis(value, room);
            on.text(right - Canvas::text_width(shown), text_y, shown, lit ? t.text : t.dim);
            if (i != Handle) return;
            const std::string wait = rename_wait_text(app.account);
            const int wide = Canvas::text_width(shown) + 10 + Canvas::text_width(wait, Font::Thin);
            if (!wait.empty() && wide <= room) on.text(right - wide, text_y, wait, t.dim, Font::Thin);
        });
    }
    draw_focus(app, c, place(focus_), radius, rows_in_.seen(row_in(row_)));
}

}  // namespace catui
