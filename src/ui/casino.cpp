#include "ui/casino.hpp"

#include <algorithm>
#include <cmath>

#include "ui/tiles.hpp"

namespace catui {
namespace {

// Odds and timing from casino_widget.gd.
constexpr float kTriple = 0.14f, kPair = 0.56f;
constexpr float kBase = 1.0f, kStagger = 0.42f, kSuspense = 0.9f, kSlam = 5, kOvershoot = 0.22f, kSettle = 0.12f, kHold = 0.9f, kHoldSeen = 0.18f;
constexpr int kPool = 16;

// Layout in a 128 x 128 box.
constexpr int kReelX[3] = {11, 48, 85}, kReelW = 32, kReelTop = 51, kReelH = 42;
constexpr float kCell = 32, kArt = 27;

// Frame ranges in casino.txt.
constexpr int kRest = 0, kRestN = 48, kWatch = 48, kWatchN = 6, kHappy = 54, kHappyN = 12, kSad = 66, kSadN = 12;

float ease_quart(float t) { return 1 - std::pow(1 - std::clamp(t, 0.f, 1.f), 4.f); }
float ease_sine(float t) { return 0.5f - 0.5f * std::cos(std::clamp(t, 0.f, 1.f) * 3.14159f); }

// Replaces characters that our font doesn't have.
std::string shout(const std::string& s) {
    std::string out;
    for (unsigned char ch : s) out += char(std::toupper(ch));
    return out;
}
}  // namespace

std::array<int, 3> Casino::pick(int n, std::mt19937& rng) {
    if (n <= 1) return {0, 0, 0};
    std::uniform_real_distribution<float> roll(0, 1);
    const float r = roll(rng);
    const int a = std::uniform_int_distribution<int>(0, n - 1)(rng);
    const int b = (a + std::uniform_int_distribution<int>(1, n - 1)(rng)) % n;
    if (r < kTriple) return {a, a, a};
    if (r < kTriple + kPair || n == 2) {
        switch (std::uniform_int_distribution<int>(0, 2)(rng)) {
            case 0: return {a, a, b};
            case 1: return {a, b, a};
            default: return {b, a, a};
        }
    }
    int c = a;
    while (c == a || c == b) c = std::uniform_int_distribution<int>(0, n - 1)(rng);
    return {a, b, c};
}

int Casino::winner(const std::array<int, 3>& r) {
    if (r[0] == r[1] || r[0] == r[2]) return r[0];
    return r[1] == r[2] ? r[1] : -1;
}

void Casino::fill(App& app) {
    const auto& games = app.library.games();
    library_ = games.size();
    pool_.clear();
    for (int i = 0; i < int(games.size()); ++i) pool_.push_back(i);
    std::mt19937 rng(2026u + uint32_t(games.size()));
    std::shuffle(pool_.begin(), pool_.end(), rng);
    if (pool_.size() > size_t(kPool)) pool_.resize(kPool);
    for (int reel = 0; reel < 3; ++reel) {
        strip_[size_t(reel)].clear();
        for (int k = 0; k < 3; ++k) strip_[size_t(reel)].push_back(pool_.empty() ? 0 : int((reel * 5 + k * 3) % pool_.size()));
        at_[size_t(reel)] = 1;
    }
    state_ = pool_.empty() ? State::Empty : State::Ready;
    won_ = -1, holding_ = false;
}

void Casino::spin(App& app) {
    if (pool_.empty()) return;
    std::mt19937 rng(uint32_t(spins_++) * 2654435761u + uint32_t(pool_.size()));
    result_ = pick(int(pool_.size()), rng);
    state_ = State::Spinning, won_ = -1, stopped_ = 0, spun_ = 0, speed_ = 1, coins_.clear(), coins_for_ = 0;
    suspense_ = false, shake_ = std::max(shake_, 2.5f);
    const int n = int(pool_.size());
    const bool alike = result_[0] == result_[1];
    for (size_t reel = 0; reel < 3; ++reel) {
        std::vector<int>& s = strip_[reel];
        const int seen = s.empty() ? 0 : s[size_t(std::clamp(int(std::lround(at_[reel])), 0, int(s.size()) - 1))];
        std::vector<int> next{seen};
        for (int i = 0; i < 16 + int(reel) * 8; ++i) next.push_back(std::uniform_int_distribution<int>(0, n - 1)(rng));
        next.push_back(result_[reel]);
        // One more than visible, so there's never an empty slot.
        next.push_back(std::uniform_int_distribution<int>(0, n - 1)(rng));
        s = std::move(next);
        at_[reel] = 0, land_[reel] = float(s.size() - 2);
        length_[reel] = kBase + kStagger * float(reel) + (reel == 2 && alike ? kSuspense : 0);
    }
    tick_ = 0;
    app.mixer.sfx("open");
}

void Casino::stop(App& app, int reel) {
    bump_[size_t(reel)] = 1, shake_ = std::max(shake_, 2.f), stopped_++;
    app.mixer.sfx("pop", 0.9f + 0.1f * float(reel));
    if (stopped_ == 2 && result_[0] == result_[1]) suspense_ = true;
    if (stopped_ == 3) finish(app);
}

void Casino::finish(App& app) {
    suspense_ = false;
    const int w = winner(result_);
    won_ = w < 0 ? -1 : pool_[size_t(w)];
    if (w < 0) {
        state_ = State::Miss;
        return app.mixer.sfx("back");
    }
    const bool triple = result_[0] == result_[1] && result_[1] == result_[2];
    state_ = triple ? State::Triple : State::Pair;
    if (triple) shake_ = 6, flash_ = 1, coins_for_ = 1.8f, app.mixer.sfx("achievement");
    else {
        flash_ = 0.35f, app.mixer.sfx("notice");
        for (int i = 0; i < 10; ++i) coins_.push_back({std::uniform_real_distribution<float>(20, 108)(coin_rng_), 60,
                                                       std::uniform_real_distribution<float>(-42, 42)(coin_rng_),
                                                       std::uniform_real_distribution<float>(-120, -60)(coin_rng_),
                                                       std::uniform_real_distribution<float>(0, 6.28f)(coin_rng_)});
    }
    app.mixer.sfx("meow", 1.1f);
}

void Casino::act(App& app, Act a, int tile, Play play) {
    if (a != Act::Ok) return;
    (void)play;
    tile_ = tile;
    if (library_ != app.library.games().size()) fill(app);
    switch (state_) {
        case State::Ready:
        case State::Miss: return spin(app);
        case State::Spinning:
            if (speed_ == 1) speed_ = kSlam, shake_ = std::max(shake_, 2.f);
            return;
        case State::Pair:
        case State::Triple: holding_ = true, held_ = 0; return;
        case State::Empty: return app.mixer.sfx("back");
    }
}

void Casino::update(App& app, double dt, int tile, Play play) {
    const float t = float(dt);
    if (library_ != app.library.games().size() && state_ != State::Spinning) fill(app);
    clock_ += t;
    shake_ = std::max(0.f, shake_ - t * 9), flash_ = std::max(0.f, flash_ - t * 2.6f);
    for (float& b : bump_) b = std::max(0.f, b - t * 6);
    if (holding_) {
        if (tile != tile_) holding_ = false;
        else if (!app.input.holding(Act::Ok)) {
            holding_ = false;
            if (won_ >= 0 && play) {
                const Rect cell = cell_rect(last_, 1, int(std::lround(at_[1])));
                play(won_, cell);
            }
        } else if ((held_ += t) >= kHold) holding_ = false, shake_ = 5, flash_ = 0.5f, spin(app);
    }
    if (state_ == State::Spinning) {
        spun_ += t * speed_;
        for (size_t reel = 0; reel < 3; ++reel) {
            if (int(reel) < stopped_) continue;
            const float len = length_[reel], to = land_[reel];
            at_[reel] = spun_ < len ? (to + kOvershoot) * ease_quart(spun_ / len) : to + kOvershoot - kOvershoot * ease_sine((spun_ - len) / kSettle);
            if (spun_ >= len + kSettle) at_[reel] = to;
        }
        int passed = 0;
        for (float a : at_) passed += int(a);
        if (passed != tick_ && clock_ - tick_at_ > 0.07f) tick_ = passed, tick_at_ = clock_, app.mixer.sfx("nav", 1.25f);
        while (stopped_ < 3 && spun_ >= length_[size_t(stopped_)] + kSettle) stop(app, stopped_);
    }
    if (coins_for_ > 0) {
        coins_for_ -= t;
        if (int(clock_ * 30) % 2 == 0)
            coins_.push_back({std::uniform_real_distribution<float>(20, 108)(coin_rng_), 60, std::uniform_real_distribution<float>(-42, 42)(coin_rng_),
                              std::uniform_real_distribution<float>(-120, -60)(coin_rng_), std::uniform_real_distribution<float>(0, 6.28f)(coin_rng_)});
    }
    for (Coin& k : coins_) k.vy += 170 * t, k.x += k.vx * t, k.y += k.vy * t;
    std::erase_if(coins_, [](const Coin& k) { return k.y > 134; });
}

bool Casino::alive() const {
    return state_ == State::Spinning || holding_ || shake_ > 0 || flash_ > 0 || !coins_.empty() || coins_for_ > 0;
}

std::vector<Hint> Casino::hints() const {
    switch (state_) {
        case State::Spinning: return {{Act::Ok, tr("parar", "stop")}, {Act::Edit, tr("opções", "options")}};
        case State::Pair:
        case State::Triple: return {{Act::Ok, tr("jogar", "play")}, {Act::Edit, tr("opções", "options")}};
        default: return {{Act::Ok, tr("girar", "spin")}, {Act::Edit, tr("opções", "options")}};
    }
}

Rect Casino::cell_rect(const Rect& r, int reel, int k) const {
    const float sx = float(r.w) / 128, sy = float(r.h) / 128, s = std::min(sx, sy);
    const int art = std::max(4, int(std::lround(kArt * s)));
    const float mid = (float(kReelTop) + float(kReelH) / 2 + (float(k) - at_[size_t(reel)]) * kCell + bump_[size_t(reel)] * 3) * sy;
    const int cx = r.x + int(std::lround((float(kReelX[reel]) + float(kReelW) / 2) * sx));
    return {cx - art / 2, r.y + int(std::lround(mid)) - art / 2, art, art};
}

const Image& Casino::picture(App& app, int game, int size) {
    if (arrived_ != app.art.arrived()) arrived_ = app.art.arrived(), pictures_.clear();
    const int64_t key = int64_t(game) * 4096 + size;
    auto it = pictures_.find(key);
    if (it == pictures_.end()) {
        const Game& g = app.library.games()[size_t(game)];
        it = pictures_.emplace(key, game_picture(app, game, g.name, size, size, app.art.worn(ArtPlace::Library, g.path), app.art.crop(ArtPlace::Library, g.path))).first;
    }
    return it->second;
}

std::string Casino::line(App& app) const {
    auto cycle = [&](std::initializer_list<const char*> lines) { return std::string(*(lines.begin() + int(clock_ / 1.8f) % int(lines.size()))); };
    const std::string title = won_ >= 0 && won_ < int(app.library.games().size()) ? shout(app.library.games()[size_t(won_)].name) : "";
    switch (state_) {
        case State::Empty: return tr("sem jogos aqui", "no games here");
        case State::Spinning: return suspense_ ? tr("quase...", "so close...") : cycle({tr("boa sorte!", "good luck!"), tr("vai!", "come on!")});
        case State::Miss: return cycle({tr("não deu...", "no match"), tr("mais uma?", "one more?")});
        case State::Pair: return title;
        case State::Triple: return "JACKPOT! " + title;
        case State::Ready: break;
    }
    return cycle({tr("tá com sorte?", "feeling lucky?"), tr("o que jogar?", "what to play?")});
}

// Caches images that only depend on the size and colors.
const Image& Casino::kept(int what, int w, int h, Color a, Color b, int radius) {
    const int64_t key = ((int64_t(what) * 4096 + w) * 4096 + h) * 64 + radius;
    auto it = kept_.find(key);
    if (it != kept_.end() && it->second.first == (uint64_t(a) << 32 | b)) return it->second.second;
    Image img(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (what == 0) {
                if (!in_round(x, y, w, h, radius)) continue;
                const float t = float(y) / float(std::max(1, h - 1));
                img.at(x, y) = mix(mix(b, a, 0.16f * (1 - t) * (1 - t)), brand::black, 0.18f * t);
            } else if (what == 1) {
                const float dx = (float(x) + 0.5f) / float(w) * 2 - 1, dy = (float(y) + 0.5f) / float(h) * 2 - 1, d = std::sqrt(dx * dx + dy * dy);
                if (d < 1) img.at(x, y) = see_through(a, 0.28f * (1 - d) * (1 - d));
            } else {
                // 0 at the edges, 1 in the middle.
                const float t = (float(y) + 0.5f) / float(h), edge = std::min(t, 1 - t) * 2;
                const float dark = std::pow(1 - std::clamp(edge * 1.6f, 0.f, 1.f), 2.f) * 0.72f;
                if (dark > 0.01f) img.at(x, y) = see_through(a, dark);
            }
        }
    auto& slot = kept_[key];
    slot = {uint64_t(a) << 32 | b, std::move(img)};
    return slot.second;
}

void Casino::draw(App& app, Canvas& c, const Rect& r, int radius, int tile) {
    if (library_ != app.library.games().size() && state_ != State::Spinning) fill(app);
    static Sheet cat_;
    if (cat_.frames.empty()) cat_.load("sprites/catui_pet/casino");
    const Theme& t = app.theme();
    const Color accent = app.look.accent, accent2 = app.look.accent_to;
    const bool mine = true;
    (void)tile;
    const bool won = mine && (state_ == State::Pair || state_ == State::Triple);
    const float sx = float(r.w) / 128, sy = float(r.h) / 128;
    auto X = [&](float u) { return r.x + int(std::lround(u * sx)); };
    auto Y = [&](float u) { return r.y + int(std::lround(u * sy)); };
    auto box_of = [&](float x, float y, float w, float h) { return Rect{X(x), Y(y), std::max(1, X(x + w) - X(x)), std::max(1, Y(y + h) - Y(y))}; };
    const Rect was = c.clip(), own = intersect(r, was);
    c.set_clip(own);
    c.blend(kept(0, r.w, r.h, accent, t.panel, radius), r.x, r.y);

    const int s = std::max(1, int(std::min(r.w, r.h) / 118));
    int first = kRest, n = kRestN;
    if (mine && state_ == State::Spinning) first = kWatch, n = kWatchN;
    else if (won) first = kHappy, n = kHappyN;
    else if (mine && state_ == State::Miss) first = kSad, n = kSadN;
    const Rect bar = box_of(5, kReelTop - 6, 118, kReelH + 12);
    const int gw = cat_.w * s * 2, gh = cat_.h * s * 3 / 2;
    c.blend(kept(1, gw, gh, won ? accent2 : accent, 0, 0), r.cx() - gw / 2, bar.y - gh * 3 / 4);
    c.set_clip(intersect(own, {r.x, r.y, r.w, bar.y + 2 * s - r.y}));
    c.frame(cat_, first + int(clock_ * 12) % n, r.cx() - cat_.w * s / 2, bar.y - cat_.h * s + 18 * s, s);
    c.set_clip(own);

    const int jolt = mine ? int(std::lround(std::sin(clock_ * 91) * std::min(1.f, shake_ * 0.5f))) : 0;
    const int bar_r = std::max(2, radius * 2 / 3);
    c.fill_round(bar, mix(t.back, brand::black, 0.45f), bar_r);
    c.fill({bar.x + bar_r, bar.y, bar.w - 2 * bar_r, 1}, mix(t.edge, t.back, 0.3f));
    const float charge = holding_ && held_ > kHoldSeen ? std::clamp((held_ - kHoldSeen) / (kHold - kHoldSeen), 0.f, 1.f) : 0;
    const int chase = int(clock_ * (mine && state_ == State::Spinning ? 18 : 4)), lights = 11;
    for (int i = 0; i < lights; ++i) {
        bool lit = (i + chase) % 3 == 0;
        if (charge > 0) lit = float(i) / float(lights) < charge;
        else if (won && state_ == State::Triple) lit = int(clock_ * 10) % 2 == i % 2;
        else if (won) lit = true;
        else if (mine && state_ == State::Miss) lit = false;
        const Rect dot{bar.x + bar_r + 2 + (bar.w - 2 * bar_r - 6) * i / (lights - 1), bar.y + 2, std::max(2, s * 2), std::max(2, s * 2)};
        c.fill_round(dot, lit ? (i % 2 ? accent2 : accent) : mix(t.panel_light, t.back, 0.35f), 1);
    }

    const bool blink = int(clock_ * 6) % 2 == 0;
    for (int reel = 0; reel < 3; ++reel) {
        const Rect window = box_of(float(kReelX[reel]), kReelTop, kReelW, kReelH).moved(0, jolt);
        const int wr = std::max(2, bar_r - 2);
        const bool winning = won && result_[size_t(reel)] == winner(result_);
        if (winning) c.fill_round(window.grown(2), blink ? accent : accent2, wr + 2);
        c.fill_round(window, mix(t.panel_light, t.back, 0.55f), wr);
        c.set_clip(intersect(own, window));
        const std::vector<int>& strip = strip_[size_t(reel)];
        if (!pool_.empty())
            for (int k = int(at_[size_t(reel)]) - 1; k <= int(at_[size_t(reel)]) + 2; ++k) {
                if (k < 0 || k >= int(strip.size())) continue;
                const Rect cell = cell_rect(r, reel, k).moved(0, jolt);
                const int game = pool_[size_t(std::clamp(strip[size_t(k)], 0, int(pool_.size()) - 1))];
                const Game& g = app.library.games()[size_t(game)];
                const fs::path& wears = g.wears(app.art.worn(ArtPlace::Library, g.path));
                c.fine(wears.empty() ? nullptr : app.art.image(wears), picture(app, game, cell.w), cell, std::max(2, cell.w / 6), 1, 0, 0, 1,
                       app.art.crop(ArtPlace::Library, g.path));
            }
        c.blend(kept(2, window.w, window.h, brand::black, 0, 0), window.x, window.y);
        c.set_clip(own);
        if (mine && state_ == State::Miss) c.dim(t.back, 0.35f, window, wr);
    }
    const int mid = Y(float(kReelTop) + float(kReelH) / 2) + jolt;
    for (int k = 0; k < 3; ++k) {
        c.fill({bar.x + 1, mid - k, 1 + (2 - k), 1 + 2 * k}, accent);
        c.fill({bar.right() - 2 - (2 - k), mid - k, 1 + (2 - k), 1 + 2 * k}, accent);
    }

    const Rect pill = box_of(10, 104, 108, 15);
    c.fill_round(pill, won ? mix(accent, t.back, 0.78f) : mix(t.back, brand::black, 0.3f), pill.h / 2);
    if (charge > 0) {
        const Rect in = pill.grown(-2);
        c.fill_round({in.x, in.y, std::max(in.h, int(float(in.w) * charge)), in.h}, charge < 1 ? accent : accent2, in.h / 2);
    }
    const std::string say = mine ? line(app) : tr("tá com sorte?", "feeling lucky?");
    const Color ink = won ? (state_ == State::Triple && blink ? accent2 : accent) : t.text;
    const int tw = Canvas::text_width(say), ty = pill.y + (pill.h - 5) / 2;
    c.set_clip(intersect(own, pill.grown(-4)));
    if (tw <= pill.w - 10) c.text(pill.cx() - tw / 2, ty, say, ink);
    else {
        const int loop = tw + 24, shift = int(clock_ * 24) % loop;
        c.text(pill.x + 5 - shift, ty, say, ink), c.text(pill.x + 5 - shift + loop, ty, say, ink);
    }
    c.set_clip(own);

    for (const Coin& k : coins_) {
        const int w = 1 + int(std::lround(std::fabs(std::sin(clock_ * 14 + k.phase)) * 3));
        const Rect coin{X(k.x) - w * s / 2, Y(k.y), w * s, 4 * s};
        c.fill(coin, accent2), c.fill({coin.x, coin.bottom() - s, coin.w, s}, mix(accent2, brand::black, 0.3f));
    }
    if (mine && flash_ > 0) c.dim(mix(accent2, brand::cream, 0.6f), flash_ * 0.5f, r, radius);
    c.set_clip(was);
    last_ = r;
}

}  // namespace catui
