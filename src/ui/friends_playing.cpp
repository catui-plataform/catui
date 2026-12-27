#include "ui/friends_playing.hpp"

#include <algorithm>
#include <cmath>

#include "ui/avatar.hpp"
#include "ui/player_bubble.hpp"
#include "ui/widgets.hpp"

namespace catui {

static constexpr float kPop = 0.36f, kLeave = 0.2f;
// Space at the right end of the tile for the dot of the name bubble.
static constexpr int kNameDot = 12;

struct Size {
    int face, step, most, out, up;  // out and up: how far it goes past the corner of the tile.
};
static constexpr Size kFaces{23, 14, 5, 5, 11}, kDots{7, 5, 3, 3, 3};

static Color color_of(const Friend& f) {
    const auto& colors = avatar_colors();
    return colors[size_t(std::clamp(f.avatar.color, 0, int(colors.size()) - 1))].color;
}

const FriendsPlaying::Group* FriendsPlaying::of(int game) const {
    const auto it = std::find_if(groups_.begin(), groups_.end(), [&](const Group& g) { return std::find(g.games.begin(), g.games.end(), game) != g.games.end(); });
    return it == groups_.end() ? nullptr : &*it;
}

void FriendsPlaying::update(App& app, double dt) {
    std::vector<const Friend*> playing;
    auto add = [&](const Friend& f) {
        if (!f.playing.empty() && std::none_of(playing.begin(), playing.end(), [&](const Friend* o) { return o->key() == f.key(); })) playing.push_back(&f);
    };
    for (const Friend& f : app.party.friends()) add(f);
    for (const Friend& f : app.friends.friends())
        if (f.here) add(f);

    const bool same = library_ == app.library.changes() && std::equal(playing.begin(), playing.end(), known_.begin(), known_.end(), [](const Friend* f, const auto& k) { return f->key() == k.first && f->playing == k.second; });
    if (!same) {
        library_ = app.library.changes(), known_.clear();
        for (Group& g : groups_) g.here = false, g.games.clear();
        for (const Friend* f : playing) {
            known_.push_back({f->key(), f->playing});
            const std::string key = search_key(f->playing);
            auto g = std::find_if(groups_.begin(), groups_.end(), [&](const Group& o) { return o.key == key; });
            if (g == groups_.end()) g = groups_.insert(groups_.end(), Group{key});
            else if (!g->here) g->friends.clear();
            g->here = true, g->friends.push_back(*f);
        }
        const std::vector<Game>& games = app.library.games();
        for (size_t i = 0; i < games.size() && !groups_.empty(); ++i) {
            const std::string key = search_key(games[i].name);
            for (Group& g : groups_)
                if (g.key == key) g.games.push_back(int(i));
        }
    }
    for (Group& g : groups_) g.in = std::clamp(g.in + float(dt) / (g.here ? kPop : -kLeave), 0.f, 1.f);
    std::erase_if(groups_, [](const Group& g) { return !g.here && g.in <= 0; });
}

void FriendsPlaying::draw(App& app, Canvas& c, int game, const Rect& r, bool small) {
    const Group* g = of(game);
    if (!g || g->in <= 0) return;
    const Size& size = small ? kDots : kFaces;
    const int n = int(g->friends.size()), room = r.w + size.out - kNameDot;
    auto width = [&](int seats) { return size.face + (seats - 1) * size.step; };
    int seats = std::min(n, size.most);
    while (seats > 1 && width(seats) > room) --seats;
    const int faces = seats < n && !small ? seats - 1 : seats;  // The last seat counts the others.
    const Rect box{r.x - size.out, r.y - size.up, width(seats), size.face};
    auto draw_all = [&](Canvas& on) {
        const int radius = app.look.round(float(size.face) / 2);
        for (int i = 0; i < seats; ++i) {
            const Rect face{box.x + i * size.step, box.y, size.face, size.face};
            const Color own = i < faces ? color_of(g->friends[size_t(i)]) : brand::ink;
            on.fill_round(face.grown(1), mix(own, brand::ink, 0.65f), radius + 1);
            if (small) on.fill_round(face, own, radius);
            else if (i < faces) draw_friend(app, on, face.cx(), face.cy(), size.face, g->friends[size_t(i)], false);
            else on.fill_round(face, brand::ink, radius), on.text_center(face.cx() + 1, face.cy() - 2, "+" + std::to_string(n - faces), brand::cream);
        }
    };
    if (g->in >= 1) return draw_all(c);
    const float grown = g->here ? ease_back(g->in, app.look.bounce) : ease_out(g->in);
    if (grown <= 0.05f) return;
    const Rect place = box.grown(14);
    layer_.layer_of(c, place);
    draw_all(layer_);
    c.stretch(layer_, place, grown, grown, (1 - g->in) * 6, std::min(1.f, g->in * 3));
}

}  // namespace catui
