#include "ui/tune_edit.hpp"

#include <SDL3/SDL_clipboard.h>

#include <algorithm>
#include <cmath>

#include "ui/avatar.hpp"

namespace catui {

static constexpr int kSide = 20, kToolHeight = 17, kStage = 21, kFoot = 13, kLeastCell = 12;
static constexpr Color kColors[Tune::kTracks] = {rgb(0xff8fb8), rgb(0x7cc4ff), rgb(0xffcf5c)};
static constexpr Named kTrackNames[Tune::kTracks] = {{"melodia", "melody"}, {"baixo", "bass"}, {"ritmo", "beat"}};
static constexpr Named kNoteNames[Tune::kNotes] = {{"dó", "do"}, {"ré", "re"}, {"mi", "mi"}, {"fá", "fa"}, {"sol", "sol"}, {"lá", "la"}, {"si", "ti"}, {"dó", "do"}};
static constexpr Named kDrumNames[Tune::kDrums] = {{"tum", "boom"}, {"tá", "tap"}, {"clap", "clap"}, {"tss", "tss"}};
static constexpr Named kSpeedNames[Tune::kSpeeds] = {{"devagar", "slow"}, {"normal", "normal"}, {"rápido", "fast"}};
static const char* const* const kTrackIcons[Tune::kTracks] = {mask::note, mask::wave, mask::drum};

void draw_tune_notes(App& app, Canvas& c, int x, int y) {
    constexpr int kRise = 22;
    for (int i = 0; i < 3; ++i) {
        const float k = still() ? 0.3f + 0.3f * float(i) : float(std::fmod(app.time * 0.42 + i / 3.0, 1.0));
        const float seen = std::min(1.f, std::min(k / 0.2f, (1 - k) / 0.35f));
        c.mask(mask::note, 7, x + i * 7 - 7 + int(std::lround(std::sin(k * 7 + float(i)) * 2)), y - int(k * kRise), see_through(kColors[i], seen));
    }
}

void draw_tune_small(Canvas& c, const Rect& r, const Tune& tune, int now, Color ink) {
    constexpr int kGap = 2, kLeast = 5;
    int count = Tune::kPart;
    while (count > 4 && r.w / count < kLeast) count /= 2;
    const int first = std::max(0, now) / count * count, w = std::max(1, r.w / count), lane = (r.h - (Tune::kTracks - 1) * kGap) / Tune::kTracks, x = r.x + (r.w - w * count) / 2;
    const int bw = std::clamp(w - 1, 1, 8), bh = std::clamp((lane + 1) / 2, 2, 6);
    if (now >= 0) c.fill_round({x + (now - first) * w, r.y - 1, w, r.h + 2}, see_through(ink, 0.16f), 2);
    for (int i = 0; i < Tune::kTracks; ++i) {
        const int bottom = r.y + i * (lane + kGap) + lane;
        for (int s = first; s < first + count; ++s) {
            const int note = tune.notes[size_t(i)][size_t(s)], left = x + (s - first) * w + (w - bw) / 2;
            if (!note) {
                c.fill({left + bw / 2, bottom - lane / 2, 1, 1}, see_through(ink, 0.16f));
                continue;
            }
            const bool sings = s == now;
            const Rect body{left, bottom - bh - (lane - bh) * (note - 1) / (Tune::most(i) - 1) - sings, bw, bh};
            c.fill_round(body, sings ? mix(kColors[i], rgb(0xffffff), 0.4f) : kColors[i], bw > 4 ? 2 : 1);
            if (bw < 5 || bh < 5) continue;
            const int eye = body.cx() - 2, y = body.y + 2;
            c.fill({eye, y, 1, 1}, brand::ink), c.fill({eye + 3, y, 1, 1}, brand::ink);
            if (sings) c.fill({eye + 1, y + 1, 2, 2}, brand::ink);
        }
    }
}

void TuneEdit::start(App&) {
    track_ = step_ = 0, last_ = {3, 1, 1}, before_ = {};
    playing_ = changed_ = pulling_ = sharing_ = false, at_ = cat_ = 0;
}

void TuneEdit::set(App& app, int to) {
    note() = uint8_t(to), changed_ = true, before_ = {};
    if (to) last_[size_t(track_)] = uint8_t(to), app.mixer.note(track_, to);
    else app.mixer.sfx("back");
}

void TuneEdit::toggle_play(App& app) {
    if (!playing_ && tune.empty()) return app.mixer.sfx("back"), app.alert(tr("coloque uma nota primeiro", "place a note first"));
    playing_ = !playing_, at_ = 0;
}

void TuneEdit::use(App& app, Tool tool) {
    switch (tool) {
        case Play: return toggle_play(app);
        case Speed: return tune.speed = uint8_t((tune.speed + 1) % Tune::kSpeeds), changed_ = true, app.mixer.sfx("nav");
        case Share:
            if (tune.empty()) return app.mixer.sfx("back"), app.alert(tr("coloque uma nota primeiro", "place a note first"));
            sharing_ = true, friends_.open(app, {.extras = {{mask::copy, tr("copiar código", "copy code")}}, .party = true});
            return app.mixer.sfx("open");
        case Paste: {
            Tune got;
            if (char* text = SDL_GetClipboardText()) got = Tune::from(text), SDL_free(text);
            if (got.empty()) return app.mixer.sfx("back"), app.alert(tr("copie o código de uma música primeiro", "copy the code of a song first"));
            before_ = tune, tune = got, changed_ = playing_ = true, step_ = 0, at_ = 0;
            return app.mixer.sfx("ok");
        }
        case Clear:
            if (can_undo()) return tune = std::exchange(before_, {}), changed_ = true, app.mixer.sfx("ok");
            if (!tune.empty()) before_ = tune, tune.notes = {}, changed_ = true, playing_ = false, step_ = 0;
            return app.mixer.sfx("back");
        case kTools: return;
    }
}

void TuneEdit::act_share(App& app, Act a) {
    const FriendPicker::Went went = friends_.act(app, a);
    if (went == FriendPicker::Went::Back) sharing_ = false;
    if (went != FriendPicker::Went::Chosen) return;
    if (friends_.extra() == 0) {
        SDL_SetClipboardText(tune.code().c_str()), app.alert(tr("código copiado", "code copied")), app.mixer.sfx("ok");
        return void(sharing_ = false);
    }
    if (friends_.marked()) return app.mixer.sfx("back"), app.alert(tr("já foi enviada", "already sent"));
    if (friends_.party()) app.say(tune.code());
    else if (const Friend* f = friends_.chosen(app)) {
        const Friend to = *f;  // Copy it, the lists may change.
        app.say(tune.code(), &to);
    }
    friends_.mark(tr("enviada", "sent")), app.mixer.sfx("friend");
}

OwnPage::Went TuneEdit::act(App& app, Act a) {
    if (sharing_) return act_share(app, a), Went::Stay;
    if (a == Act::Back || a == Act::Menu) return playing_ = false, app.mixer.sfx("back"), Went::Back;
    for (int i = 0; i < kTools; ++i)
        if (a == button_of(i)) return use(app, Tool(i)), Went::Stay;
    if (a == Act::Left || a == Act::Right) {
        if (const int to = std::clamp(step_ + (a == Act::Right ? 1 : -1), 0, Tune::kSteps - 1); to != step_) step_ = to, app.mixer.sfx("nav");
    } else if (a == Act::Up || a == Act::Down) {
        if (const int to = std::clamp(track_ + (a == Act::Down ? 1 : -1), 0, Tune::kTracks - 1); to != track_) track_ = to, app.mixer.sfx("nav");
    } else if (a == Act::Ok) set(app, note() ? 0 : last_[size_t(track_)]);
    else if (a == Act::PrevPage || a == Act::NextPage) {
        // On an empty step this places a note, so there is always something to hear.
        const int from = note() ? note() + (a == Act::NextPage ? 1 : -1) : last_[size_t(track_)];
        if (const int to = std::clamp(from, 1, Tune::most(track_)); to != note()) set(app, to);
    }
    return Went::Stay;
}

// With the mouse the note goes where it was clicked, and follows the mouse up and down until it's
// released. A click on a note removes it.
void TuneEdit::pull(App& app, float y, const Grid& g) {
    const Rect cell = g.cell(track_, step_);
    const float up = 1 - (y - float(cell.y)) / float(std::max(1, cell.h));
    const int most = Tune::most(track_), to = std::clamp(int(up * float(most)) + 1, 1, most);
    if (!pulling_) {
        pulling_ = true, removes_ = note() != 0;
        if (!removes_) set(app, to);
        last_[size_t(track_)] = uint8_t(to);
    } else if (to != last_[size_t(track_)]) removes_ = false, set(app, to);
}

void TuneEdit::update(App& app, double dt) {
    if (sharing_) friends_.update(app, dt);
    if (pulling_ && !app.input.mouse.down) {
        if (removes_) set(app, 0);
        pulling_ = removes_ = false;
    }
    if (playing_ && tune.empty()) playing_ = false;
    if (playing_) {
        const float heard = app.mixer.tune_at();
        at_ = std::fmod(heard >= 0 ? heard : at_ + float(dt / tune.step_time()), float(tune.steps()));
    }
    const float to = (playing_ ? std::floor(at_) : float(step_)) + 0.5f;
    cat_ = std::fabs(cat_ - to) > 3 ? to : follow(cat_, to, dt, 26);
}

std::vector<Hint> TuneEdit::hints(App& app) const {
    if (sharing_) return friends_.hints(app, friends_.extra() == 0 ? tr("copiar", "copy") : tr("enviar", "send"));
    return {{Act::PrevPage, tr("grave", "lower")}, {Act::NextPage, tr("agudo", "higher")}, {Act::Ok, note() ? tr("tirar", "remove") : tr("nota", "note")}, {Act::Back, tr("voltar", "back")}};
}

// Every action has its own button, so the focus never leaves the notes.
Act TuneEdit::button_of(int tool) {
    static constexpr Act kButtons[kTools] = {Act::View, Act::Edit, Act::PrevArea, Act::NextArea, Act::Notices};
    return kButtons[tool];
}

std::string TuneEdit::text_of(int tool) const {
    switch (tool) {
        case Play: return playing_ ? tr("parar", "stop") : tr("tocar", "play");
        case Speed: return tr(kSpeedNames[tune.speed].pt, kSpeedNames[tune.speed].en);
        case Share: return tr("enviar", "send");
        case Paste: return tr("colar", "paste");
        default: return can_undo() ? tr("desfazer", "undo") : tr("limpar", "clear");
    }
}

void TuneEdit::draw(App& app, Canvas& c, const Rect& r) {
    if (sharing_) return friends_.draw(app, c, r, tr("enviar música", "send song"), 12);
    const Theme& t = app.theme();
    draw_tools(app, c, {r.x, r.y, r.w, kToolHeight});
    const int top = r.y + kToolHeight + kStage, room = r.bottom() - top - kFoot;
    Grid g;
    g.gap = 4, g.h = std::clamp((room - (Tune::kTracks - 1) * g.gap) / Tune::kTracks, 10, 64);
    if ((r.w - kSide) / Tune::kPart < kLeastCell) g.count = Tune::kPart / 2;
    const int now = playing_ ? int(at_) : -1;
    g.first = (playing_ ? now : step_) / g.count * g.count, g.w = (r.w - kSide) / g.count;
    const int wide = kSide + g.w * g.count;
    g.r = {r.x + (r.w - wide) / 2 + kSide, top, g.w * g.count, Tune::kTracks * (g.h + g.gap) - g.gap};
    for (int i = 0; i < Tune::kTracks; ++i) {
        const Rect lane = g.cell(i, g.first);
        c.mask(kTrackIcons[i], 7, lane.x - kSide + 3, lane.cy() - 3, i == track_ ? kColors[i] : mix(t.dim, kColors[i], 0.4f));
        draw_track(app, c, g, i, now);
    }
    app.spots.drag(c, g.r, [this, g](App& app, float x, float y) {
        const float at = float(g.r.y) + y * float(g.r.h);
        if (!pulling_) track_ = std::clamp(int((at - float(g.r.y)) / float(g.h + g.gap)), 0, Tune::kTracks - 1), step_ = g.first + std::clamp(int(x * float(g.count)), 0, g.count - 1);
        pull(app, at, g);
    });
    if (step_ >= g.first && step_ < g.first + g.count) draw_focus(app, c, g.cell(track_, step_).grown(-1), std::min(app.look.key(), g.w / 3));

    // The cat of the player hops from step to step.
    const float in = playing_ ? at_ - std::floor(at_) : 0;
    const int hop = playing_ && !still() ? int(std::lround(5 * std::sin(in * 3.14159f))) : 0;
    if (const Profile* me = app.profiles.active()) draw_head(c, std::clamp(g.r.x + int(std::lround((cat_ - float(g.first)) * float(g.w))), g.r.x + 9, g.r.right() - 9), g.r.y - 10 - hop, me->avatar);

    // One dot for each page of steps. The song grows by itself when there are notes in the next one.
    const int pages = Tune::kSteps / g.count, y = r.bottom() - 6;
    c.text(g.r.x, y, tr(kTrackNames[track_].pt, kTrackNames[track_].en), mix(kColors[track_], t.text, app.settings.dark ? 0 : 0.5f));
    if (note()) {
        const Named& said = (track_ == Tune::Drums ? kDrumNames : kNoteNames)[note() - 1];
        c.text(g.r.x + Canvas::text_width(tr(kTrackNames[track_].pt, kTrackNames[track_].en)) + 7, y, tr(said.pt, said.en), t.text);
    }
    for (int i = 0; i < pages; ++i) {
        const Rect dot{g.r.right() - (pages - i) * 10 + 3, y, 6, 6};
        app.spots.add(c, dot.grown(3), nullptr, [this, i, count = g.count](App& app) {
            if (!playing_) step_ = i * count, app.mixer.sfx("page");
        });
        c.fill_round(dot, i == g.first / g.count ? app.look.accent : t.panel_light, 3);
    }
}

void TuneEdit::draw_tools(App& app, Canvas& c, const Rect& r) {
    const Theme& t = app.theme();
    constexpr int kGap = 4, kIcon = 9, kBetween = 4;
    const char* const* const icons[kTools] = {playing_ ? mask::stop : mask::play, mask::fast, mask::send, mask::import, can_undo() ? mask::undo : mask::trash};
    // C and V on a keyboard (Input::copies).
    std::string keys[kTools];
    for (int i = 0; i < kTools; ++i) keys[i] = app.input.using_gamepad() || (i != Share && i != Paste) ? app.input.prompt(button_of(i)) : i == Share ? "key:c" : "key:v";
    Canvas nowhere;
    int inside[kTools], all = 0;
    bool named = true, keyed = true;
    // The names go first when there isn't enough room, then the keys.
    auto fits = [&] {
        all = (kTools - 1) * kGap;
        for (int i = 0; i < kTools; ++i) all += inside[i] = (keyed ? draw_prompt(app, nowhere, keys[i], 0, 0) + kBetween : 0) + (named ? Canvas::text_width(text_of(i)) : kIcon);
        return all + kTools * 6 <= r.w;
    };
    if (!fits() && (named = false, !fits())) keyed = false, fits();
    const int around = std::clamp((r.w - all) / kTools, 0, 24);
    for (int i = 0, x = r.x + (r.w - all - around * kTools) / 2; i < kTools; ++i) {
        const Rect at{x, r.y, inside[i] + around, r.h};
        x += at.w + kGap;
        const bool quiet = tune.empty() && !(i == Clear && can_undo()) && i != Speed && i != Paste;
        const bool under = app.spots.button(c, at, button_of(i));
        c.fill_round(at, mix(t.panel_light, t.panel, under ? 0.1f : 0.5f), app.look.key());
        const int from = at.x + around / 2;
        const int after = from + (keyed ? draw_prompt(app, c, keys[i], from, at.y + (at.h - 13) / 2, app.input.since(button_of(i)) < 0.14f) + kBetween : 0);
        const Color ink = quiet ? mix(t.dim, t.panel, 0.4f) : i == Play ? app.look.accent : t.text;
        if (named) c.text(after, at.y + (at.h - 5) / 2, text_of(i), ink);
        else c.mask(icons[i], 7, after, at.y + (at.h - 7) / 2, ink);
    }
}

void TuneEdit::draw_track(App& app, Canvas& c, const Grid& g, int track, int now) {
    const Theme& t = app.theme();
    const Color color = kColors[track];
    const int most = Tune::most(track), radius = std::min(app.look.key(), g.w / 3);
    const int w = std::min(g.w - 2, 24), h = std::clamp(g.h / 3, 5, 18);
    for (int s = g.first; s < g.first + g.count; ++s) {
        const Rect cell = g.cell(track, s).grown(-1);
        const bool playing = s == now;
        const Color ground = mix(t.panel_light, t.panel, s / 4 % 2 ? 0.7f : 0.35f);
        c.fill_round(cell, playing ? mix(ground, color, 0.3f) : ground, radius);
        const int note = tune.notes[size_t(track)][size_t(s)];
        if (!note) {
            c.fill_round({cell.cx() - 1, cell.cy() - 1, 3, 3}, see_through(t.text, 0.12f), 1);
            continue;
        }
        const int room = cell.h - h - 4, y = cell.bottom() - 2 - h - room * (note - 1) / (most - 1) - 2 * (playing && !still());
        const Rect body{cell.cx() - w / 2, std::max(cell.y, y), w, h};
        c.fill_round({body.x + w / 5, body.cy(), body.w - w / 5 * 2, cell.bottom() - 1 - body.cy()}, mix(ground, color, 0.35f), 2);
        c.fill_round(body, playing ? mix(color, rgb(0xffffff), 0.4f) : color, std::min(w, h) / 3);
        if (w < 11 || h < 9) continue;
        // Eyes closed until it sings.
        const int eye = body.cy() - 2, left = body.cx() - 5, right = body.cx() + 3;
        for (const int x : {left, right}) playing ? c.fill({x, eye - 1, 2, 3}, brand::ink) : c.fill({x, eye, 2, 2}, brand::ink);
        playing ? c.fill_round({body.cx() - 2, eye + 3, 4, 4}, brand::ink, 1) : c.fill({body.cx() - 1, eye + 3, 2, 1}, brand::ink);
        if (w >= 18)
            for (const int x : {left - 3, right + 3}) c.fill({x, eye + 3, 2, 1}, mix(color, rgb(0xff5a7a), 0.5f));
    }
}

}  // namespace catui
