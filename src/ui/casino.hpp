// Slot machine tile (Tile::Kind::Casino, "tigrinho" in Portuguese), based on casino_widget.gd from
// the Godot version. Ok spins the reels, and pressing it again stops them early. With two or three
// matching games, Ok launches the game and holding it spins again. The result depends on the number
// of spins, not on the time, so scripts are reproducible.
#pragma once
#include <array>
#include <functional>
#include <random>
#include <unordered_map>

#include "ui/widgets.hpp"

namespace catui {

// State of a single machine. Each one on the home has its own.
class Casino {
public:
    using Play = std::function<void(int game, const Rect& cell)>;
    // tile is the index of the focused machine, or -1.
    void act(App& app, Act a, int tile, Play play);
    void update(App& app, double dt, int tile, Play play);
    void draw(App& app, Canvas& c, const Rect& r, int radius, int tile);
    bool alive() const;  // Returns true if anything needs to be redrawn, apart from the idle cat.
    std::vector<Hint> hints() const;
    bool holds() const { return state_ == State::Pair || state_ == State::Triple; }  // Holding Ok spins again.

    // Picks three results out of n and the winner, or -1. Separate so it can be tested.
    static std::array<int, 3> pick(int n, std::mt19937& rng);
    static int winner(const std::array<int, 3>& result);

private:
    enum class State { Empty, Ready, Spinning, Miss, Pair, Triple };
    void fill(App& app);
    void spin(App& app);
    void stop(App& app, int reel);
    void finish(App& app);
    Rect cell_rect(const Rect& r, int reel, int k) const;
    const Image& picture(App& app, int game, int size);
    std::string line(App& app) const;

    State state_ = State::Empty;
    int tile_ = -1;
    std::vector<int> pool_;
    size_t library_ = size_t(-1);
    std::array<std::vector<int>, 3> strip_;  // Indexes into pool_, from the top.
    std::array<float, 3> at_{1, 1, 1};  // Position on the strip, in images.
    std::array<float, 3> length_{}, land_{};
    std::array<float, 3> bump_{};
    std::array<int, 3> result_{};
    int stopped_ = 0, won_ = -1, spins_ = 0;
    // spun_ is the time since the spin started, speed_ is 5 when stopping early.
    float clock_ = 0, spun_ = 0, speed_ = 1;
    float shake_ = 0, flash_ = 0, coins_for_ = 0;
    bool suspense_ = false;  // The last reel takes longer if the first two match.
    bool holding_ = false;
    float held_ = 0;
    int tick_ = 0;
    float tick_at_ = 0;
    Rect last_;
    struct Coin {
        float x, y, vx, vy, phase;
    };
    std::vector<Coin> coins_;
    std::mt19937 coin_rng_{7};
    std::unordered_map<int64_t, Image> pictures_;
    const Image& kept(int what, int w, int h, Color a, Color b, int radius);
    std::unordered_map<int64_t, std::pair<uint64_t, Image>> kept_;
    unsigned arrived_ = 0;
};

}  // namespace catui
