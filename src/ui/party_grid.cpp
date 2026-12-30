#include "ui/party_grid.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "core/platform.hpp"
#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {
namespace {

constexpr double kMost = 350e3, kLeast = 50e3, kMostOfAll = 900e3;  // Bytes per second, to each one and to all.
constexpr double kKnock = 30;  // Seconds until a direct connection is tried again.
constexpr double kStale = 3;  // Without anything, the game of a friend is paused.
constexpr size_t kPhotoSize = 16000;
constexpr float kNamed = 4;  // Seconds our own name is shown.

// Lines of core/party_net can't have these bytes.
std::string escaped(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (const char c : in)
        if (c == '\0' || c == '\n' || c == '\x1b') out += '\x1b', out += c == '\0' ? '0' : c == '\n' ? 'n' : 'e';
        else out += c;
    return out;
}
std::string plain(const std::string& in, size_t from) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = from; i < in.size(); ++i)
        if (in[i] == '\x1b' && i + 1 < in.size()) ++i, out += in[i] == '0' ? '\0' : in[i] == 'n' ? '\n' : '\x1b';
        else out += in[i];
    return out;
}

}  // namespace

std::vector<Rect> grid_places(int n, int mine, float aspect, int w, int h, int gap) {
    constexpr float kLarger = 1.5f;  // The one of the player, at least.
    if (n <= 1) return {{0, 0, w, h}};
    std::vector<Rect> out(static_cast<size_t>(n));
    const bool portrait = h > w;
    auto tall = [&](int wide) { return int(std::lround(float(wide) / aspect)); };
    if (mine < 0) {
        const int across = portrait ? 1 : 2, down = (n + across - 1) / across, alone = across == 2 && n % 2;
        const int sw = std::min((w - (across + 1) * gap) / across, int(float((h - (down + 1) * gap) / down) * aspect)), sh = tall(sw);
        const int left = (w - across * sw - (across - 1) * gap) / 2, top = (h - down * sh - (down - 1) * gap) / 2;
        for (int i = 0; i < n; ++i) {
            const int cell = alone && i ? i + 1 : i;
            out[size_t(i)] = {alone && !i ? (w - sw) / 2 : left + cell % across * (sw + gap), top + cell / across * (sh + gap), sw, sh};
        }
        return out;
    }
    const int others = n - 1;
    int sw, mw;
    if (portrait) {
        sw = std::min((w - (others + 1) * gap) / others, int(float(w - 2 * gap) / kLarger));
        mw = std::min(w - 2 * gap, int(float(h - 3 * gap - tall(sw)) * aspect));
    } else {
        sw = std::min(int(float(w - 3 * gap) / (1 + kLarger)), int(float((h - (others + 1) * gap) / others) * aspect));
        mw = std::min(w - 3 * gap - sw, int(float(h - 2 * gap) * aspect));
    }
    const int sh = tall(sw), mh = tall(mw);
    const int left = portrait ? (w - others * sw - (others - 1) * gap) / 2 : (w - mw - gap - sw) / 2 + mw + gap;
    const int top = portrait ? (h - mh - gap - sh) / 2 + mh + gap : (h - others * sh - (others - 1) * gap) / 2;
    for (int i = 0, k = 0; i < n; ++i) {
        if (i == mine) out[size_t(i)] = portrait ? Rect{(w - mw) / 2, top - gap - mh, mw, mh} : Rect{left - gap - mw, (h - mh) / 2, mw, mh};
        else out[size_t(i)] = {left + (portrait ? k * (sw + gap) : 0), top + (portrait ? 0 : k * (sh + gap)), sw, sh}, ++k;
    }
    return out;
}

Rect grid_fit(const Rect& at, float aspect) {
    if (aspect <= 0 || at.w < 1 || at.h < 1) return at;
    int w = std::min(at.w, int(std::lround(float(at.h) * aspect))), h = std::min(at.h, int(std::lround(float(w) / aspect)));
    // A pixel or two of light at the edges would look like a mistake.
    if (at.w - w <= 4) w = at.w;
    if (at.h - h <= 4) h = at.h;
    return {at.x + (at.w - w) / 2, at.y + (at.h - h) / 2, w, h};
}

void PartyGrid::join(const App& app, const std::string& run) { joined_ = run, began_ = app.time; }

Rect PartyGrid::Tile::at() const { return {int(std::lround(x)), int(std::lround(y)), int(std::lround(w)), int(std::lround(h))}; }

bool PartyGrid::on(const App& app) const { return app.in_party() && app.party.setup.mode == PartySetup::Grid && !app.net; }

PartyGrid::Tile* PartyGrid::own() {
    const auto it = std::find_if(tiles_.begin(), tiles_.end(), [](const Tile& t) { return t.id.empty(); });
    return it == tiles_.end() ? nullptr : &*it;
}

Rect PartyGrid::place(float aspect) {
    Tile* const tile = own();
    return tile ? tile->aspect = aspect, tile->at() : Rect{};
}

void PartyGrid::glow(const Frame& f) {
    if (Tile* const tile = own(); tile && f.pixels) glow_from(*tile, f.pixels, f.width, f.height, f.stride, f.bgra);
}

// Each color is the mean of a few pixels, darker so the game stands out.
void PartyGrid::glow_from(Tile& tile, const uint32_t* px, int w, int h, int stride, bool bgra) const {
    constexpr int kWide = 12, kTall = 9, kEach = 3;
    constexpr double kGlow = 0.08;
    if (w < 1 || h < 1 || time_ - tile.glowed < kGlow) return;
    const bool fresh = tile.glow.empty();
    if (fresh) tile.glow = Image(kWide, kTall);
    tile.glowed = time_;
    for (int y = 0; y < kTall; ++y)
        for (int x = 0; x < kWide; ++x) {
            uint32_t sum[3] = {};
            for (int i = 0; i < kEach * kEach; ++i) {
                const int sx = (x * kEach + i % kEach) * w / (kWide * kEach), sy = (y * kEach + i / kEach) * h / (kTall * kEach);
                const uint32_t p = px[size_t(sy) * size_t(stride) + size_t(sx)];
                for (int k = 0; k < 3; ++k) sum[bgra ? 2 - k : k] += p >> (8 * k) & 255;
            }
            auto dark = [&](int k) { return sum[k] / (kEach * kEach) * 9 / 20; };
            const Color now = 0xff000000u | dark(0) | dark(1) << 8 | dark(2) << 16;
            tile.glow.at(x, y) = fresh ? now : mix(tile.glow.at(x, y), now, 0.3f);
        }
}

void PartyGrid::arrange(App& app, double dt) {
    const int w = app.canvas.w(), h = app.canvas.h();
    if (!on(app) || !app.open_game() || w < 1) return tiles_.clear();
    std::vector<std::pair<int, std::string>> now{{app.party.mine, ""}};
    for (const Friend& f : app.party.friends()) now.push_back({f.seat, f.id});
    std::sort(now.begin(), now.end());
    // The mean shape of the games that are seen.
    float sum = 0;
    int known = 0;
    for (const Tile& t : tiles_)
        if (t.aspect > 0) sum += std::log(t.aspect), ++known;
    const float aspect = std::clamp(known ? std::exp(sum / float(known)) : 4 / 3.f, 4 / 3.f, 16 / 9.f);
    aspect_ = aspect_ <= 0 || still() || tiles_.size() < 2 ? aspect : follow(aspect_, aspect, dt, 8);
    const int mine = int(std::find_if(now.begin(), now.end(), [](const auto& one) { return one.second.empty(); }) - now.begin());
    const std::vector<Rect> places = grid_places(int(now.size()), app.settings.party_look.equal ? -1 : mine, aspect_, w, h);
    std::vector<Tile> tiles;
    for (size_t i = 0; i < now.size(); ++i) {
        const Rect& to = places[i];
        const auto was = std::find_if(tiles_.begin(), tiles_.end(), [&](const Tile& t) { return t.id == now[i].second; });
        const bool fresh = was == tiles_.end();
        Tile t = fresh ? Tile{} : *was;
        t.id = now[i].second, t.seat = now[i].first;
        auto glide = [&](float& v, int to) { v = fresh || still() ? float(to) : follow(v, float(to), dt, 12); };
        glide(t.x, to.x), glide(t.y, to.y), glide(t.w, to.w), glide(t.h, to.h);
        t.in = still() ? 1.f : std::min(1.f, t.in + float(dt) / 0.35f);
        tiles.push_back(std::move(t));
    }
    moved_ = tiles.size() == tiles_.size() ? moved_ + dt : 0;
    tiles_ = std::move(tiles);
}

void PartyGrid::update(App& app, double dt) {
    time_ = app.time, since_ += dt, photo_ += dt;
    arrange(app, dt);
    // Its screen only opens on the next frame.
    if (plays() && !app.open_game() && !app.on("loading") && time_ - began_ > 1) {
        joined_.clear();
        if (run_) app.party_link.raw("~*|stop " + run_->run), run_.reset();
    }
    const bool linked = on(app) && app.party_link.state() == PartyLink::State::On;
    if (!linked) {
        // A shared game uses these connections too.
        if (linked_ && !app.net) app.party_link.raw("-");
        if (!on(app)) run_.reset(), joined_.clear();
        return peers_.clear(), void(linked_ = sends_ = false);
    }
    linked_ = true;
    const bool watches = app.on("play"), plays = app.shown_game();
    std::erase_if(peers_, [&](const auto& p) { return !app.party.find(p.first); });
    served_ = false, near_ = 0;
    for (const Friend& f : app.party.friends()) {
        Peer& p = peers_[f.id];
        if (run_ && p.given != run_->run) p.given = run_->run, app.party_link.raw("~" + f.id + "|start " + run_->json().dump());
        if (p.told != int(watches)) p.told = watches, app.party_link.raw("~" + f.id + "|#w " + (watches ? "1" : "0"));
        if (((plays && p.watches) || (watches && p.knows && !f.playing.empty())) && !p.direct && time_ >= p.again) app.say_net("+" + f.id), p.again = time_ + kKnock;
        if (p.playing != f.playing) p.playing = f.playing, p.since = time_, p.heard = -1, p.stream = std::make_shared<Stream>();
        if (plays && p.watches) near_ += p.direct, served_ = served_ || !p.direct;
        if (p.came.empty()) continue;
        p.heard = time_;
        worker_.add([stream = p.stream, came = std::exchange(p.came, {})] {
            bool ready = false;
            for (const std::string& one : came) ready = stream->decoder.take(one[1] == 's' ? from_base64(one.substr(2)) : plain(one, 2)) || ready;
            if ((stream->count += int(came.size())) > 100) stream->count = 0, stream->loss = int(std::lround(stream->decoder.take_loss() * 100));
            if (!ready) return;
            auto picture = std::make_shared<const Image>(stream->decoder.image());
            const std::lock_guard hold(stream->lock);
            stream->picture = std::move(picture), stream->aspect = stream->decoder.aspect();
        });
    }
    if (const bool sends = near_ || served_; sends != std::exchange(sends_, sends) && sends) refresh_ = true, since_ = kEvery;
    if (time_ - told_loss_ >= 1) {
        told_loss_ = time_;
        for (const auto& [id, p] : peers_)
            if (p.direct && p.heard > time_ - 1) app.party_link.raw("!" + id + "|#l " + std::to_string(p.stream->loss.load()));
    }
    send(app);
}

void PartyGrid::send(App& app) {
    std::vector<std::string> packets;
    std::string photo;
    {
        const std::lock_guard hold(out_->lock);
        packets.swap(out_->packets), photo.swap(out_->photo);
    }
    std::string near;
    for (const auto& [id, p] : peers_)
        if (p.watches && p.direct) near += (near.empty() ? "" : ",") + id;
    if (!near.empty())
        for (const std::string& one : packets) app.party_link.raw("!" + near + "|#v" + escaped(one));
    if (photo.empty()) return;
    photo = base64(photo);
    for (const auto& [id, p] : peers_)
        if (p.watches && !p.direct) app.party_link.raw("~" + id + "|#s" + photo);
}

bool PartyGrid::hear(const std::string& id, const std::string& text) {
    if (text.size() < 2 || text[0] != '#') return false;
    Peer& p = peers_[id];
    if (text[1] == 'w') p.knows = true, p.watches = text == "#w 1", refresh_ = refresh_ || p.watches;
    else if (text[1] == 'l') {
        // Everyone gets the same packets, so the worst connection decides.
        const int lost = std::atoi(text.c_str() + 2);
        rate_ = std::clamp(rate_ * (lost > 6 ? 0.75 : 1.05), kLeast, kMost);
    } else if ((text[1] == 'v' || text[1] == 's') && p.came.size() < 400) p.came.push_back(text);
    return true;
}

void PartyGrid::way(const std::string& id, bool direct) {
    const auto it = peers_.find(id);
    if (it == peers_.end() || it->second.direct == direct) return;
    it->second.direct = direct, refresh_ = true;
    if (!direct) it->second.again = time_ + 2;
}

void PartyGrid::show(const Frame& f) {
    if (!f.pixels || f.width < 1 || f.height < 1) return;
    auto kept = std::make_shared<std::vector<uint32_t>>(size_t(f.width) * size_t(f.height));
    for (int y = 0; y < f.height; ++y) std::copy_n(f.pixels + size_t(y) * size_t(f.stride), f.width, kept->data() + size_t(y) * size_t(f.width));
    encode([kept, w = f.width, h = f.height, bgra = f.bgra] { return live_shrink(kept->data(), w, h, w, bgra); }, f.shape());
}

void PartyGrid::show(Image picture, float aspect) {
    auto kept = std::make_shared<Image>(std::move(picture));
    encode([kept] { return std::move(*kept); }, aspect);
}

void PartyGrid::encode(std::function<Image()> make, float aspect) {
    const double seconds = std::exchange(since_, 0), rate = std::min(rate_, kMostOfAll / std::max(1, near_));
    const bool photo = served_ && photo_ >= kPhoto;
    if (photo) photo_ = 0;
    out_->busy = true;
    worker_.add([this, make = std::move(make), aspect, seconds, rate, photo, direct = near_ > 0, refresh = std::exchange(refresh_, false)] {
        const Image image = make();
        if (refresh) encoder_.refresh();
        std::vector<std::string> packets = direct ? encoder_.encode(image, aspect, seconds, rate) : std::vector<std::string>{};
        std::string still = photo ? photos_.still(image, aspect, kPhotoSize) : "";
        const std::lock_guard hold(out_->lock);
        out_->packets.insert(out_->packets.end(), std::make_move_iterator(packets.begin()), std::make_move_iterator(packets.end()));
        if (!still.empty()) out_->photo = std::move(still);
        out_->busy = false;
    });
}

void PartyGrid::draw_under(App& app, Canvas& c) const {
    const Rect was = c.clip();
    for (const Tile& t : tiles_) {
        const Rect at = t.at(), game = grid_fit(at, t.aspect);
        const int round = app.look.tile();
        if (t.glow.empty() || t.aspect <= 0) {
            c.fill_round(at, see_through(mix(app.theme().panel, player_color(t.seat), 0.14f), 0.9f * t.in), round);
            continue;
        }
        // Only around the game, which covers the rest.
        const Rect bars[] = {{at.x, at.y, at.w, game.y - at.y + round}, {at.x, game.bottom() - round, at.w, at.bottom() - game.bottom() + round},
                             {at.x, at.y + round, game.x - at.x + round, at.h - 2 * round}, {game.right() - round, at.y + round, at.right() - game.right() + round, at.h - 2 * round}};
        for (const Rect& bar : bars) c.set_clip(intersect(was, bar)), c.picture(t.glow, at, round, 1, 0, 0, t.in);
    }
    c.set_clip(was);
}

void PartyGrid::draw_name(App& app, Canvas& c, const Tile& t, const std::string& name, float alpha) const {
    if (alpha <= 0) return;
    const Rect at = t.at();
    const std::string whose = ellipsis(name, at.w - 30);
    const int w = Canvas::text_width(whose) + 20;
    // Below the screens where there is room, not over the games.
    const bool under = c.h() - at.bottom() >= 20 && std::all_of(tiles_.begin(), tiles_.end(), [&](const Tile& o) { return o.at().y < at.bottom() || o.at().x >= at.right() || o.at().right() <= at.x; });
    // In the middle there, away from the buttons to touch in the corners.
    const Rect chip{under ? at.cx() - w / 2 : at.x + 5, under ? at.bottom() + 4 : at.bottom() - 18, w, 13};
    c.fill_round(chip, see_through(brand::black, 0.62f * alpha), std::min(app.look.key(), 6));
    c.fill_round({chip.x + 5, chip.cy() - 2, 5, 5}, see_through(player_color(t.seat), alpha), 2);
    c.text(chip.x + 14, chip.cy() - 2, whose, see_through(brand::cream, alpha));
}

void PartyGrid::draw_tile(App& app, Canvas& c, Tile& t, const Friend& f) {
    const Rect at = t.at();
    const int round = app.look.tile();
    const auto it = peers_.find(f.id);
    std::shared_ptr<const Image> picture;
    float aspect = 0;
    if (it != peers_.end() && !f.playing.empty()) {
        const std::lock_guard hold(it->second.stream->lock);
        picture = it->second.stream->picture, aspect = it->second.stream->aspect;
    }
    const Color ink = see_through(brand::cream, 0.75f * t.in), quiet = see_through(app.theme().text, 0.8f * t.in);
    if (!picture || aspect <= 0) {
        t.aspect = 0, t.glow = {};
        const bool plays = !f.playing.empty();
        const bool blind = plays && (it == peers_.end() || time_ - it->second.since > 8);
        if (plays && !blind) draw_loading(app, c, at.cx(), at.cy() - 8, 8);
        else draw_friend(app, c, at.cx(), at.cy() - 8, std::min(41, at.h / 3) | 1, f, false);
        const std::string about = !plays ? std::string(tr("no menu", "in the menus")) : f.playing;
        c.text_center(at.cx(), at.cy() + 20, ellipsis(about, at.w - 20), quiet);
        if (blind) c.text_center(at.cx(), at.cy() + 31, tr("sem imagem", "no picture"), quiet, Font::Thin);
        return;
    }
    t.aspect = aspect;
    if (t.of != picture) glow_from(t, picture->px.data(), picture->w, picture->h, picture->w, false);
    const Rect r = grid_fit(at, t.aspect);
    if (r.w < 2 || r.h < 2) return;
    if (t.of != picture || !t.small || t.small->w != r.w || t.small->h != r.h) {
        auto small = std::make_shared<Image>(r.w, r.h);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) small->at(x, y) = picture->at(x * picture->w / r.w, y * picture->h / r.h);
        t.of = picture, t.small = std::move(small);
    }
    c.fine(picture, *t.small, r, round, 1, 0, 0, t.in, {}, t.seat + 1);
    if (time_ - it->second.heard <= kStale) return;
    c.dim(brand::black, 0.6f, r, round);
    c.text_center(at.cx(), at.cy() - 2, tr("pausado", "paused"), ink);
}

void PartyGrid::draw(App& app, Canvas& c) {
    for (Tile& t : tiles_) {
        if (t.id.empty()) {
            draw_name(app, c, t, app.settings.player, std::clamp(kNamed - float(moved_), 0.f, 1.f));
            continue;
        }
        const Friend* f = app.party.find(t.id);
        if (!f) continue;
        draw_tile(app, c, t, *f);
        draw_name(app, c, t, f->name, t.in);
    }
}

std::string PartyGrid::about(const App& app) const {
    std::string out;
    if (!on(app)) return out;
    for (const Friend& f : app.party.friends()) {
        const auto it = peers_.find(f.id);
        if (it == peers_.end()) continue;
        const std::lock_guard hold(it->second.stream->lock);
        const Image* seen = it->second.stream->picture.get();
        out += " // sees " + f.name + " " + (seen ? std::to_string(seen->w) + "x" + std::to_string(seen->h) : "nothing") + (it->second.direct ? " direct" : " served");
    }
    return out;
}

}  // namespace catui
