// The grid mode of a party (PartySetup::Grid): everyone opens the same game, each one plays their own
// and sees the screens of the others beside it. The pictures (gfx/live) only go directly between the
// players. Through the server, where every message counts, there is just a photo now and then.
// Nothing is sent to someone who isn't looking.
// Lines, after the id of core/party_net:
//   #w 1, #w 0   looking at the grid or not
//   #v<packet>   LiveEncoder::encode, direct only
//   #s<packet>   LiveEncoder::still in base64, through the server
//   #l <n>       percent of the packets that were lost
// The game is opened with the same lines as a shared one, `start` and `stop` (Netplay::Start::own).
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/worker.hpp"
#include "gfx/canvas.hpp"
#include "gfx/live.hpp"
#include "session/netplay.hpp"

namespace catui {

class App;
struct Friend;

// Places for n screens of this aspect. The one of the player, `mine`, is larger with the others beside
// it, or below it in portrait. With -1 all are equal, and the first one is alone on top if they are odd.
std::vector<Rect> grid_places(int n, int mine, float aspect, int w, int h, int gap = 6);
// Where a picture goes in its place, whole.
Rect grid_fit(const Rect& place, float aspect);

class PartyGrid {
public:
    bool on(const App& app) const;
    void update(App& app, double dt);
    bool hear(const std::string& id, const std::string& text);  // False if it's not for the grid.
    void way(const std::string& id, bool direct);

    // Host only. Tells the others to open this game, also those who come later.
    void begin(const App& app, Netplay::Start run) { run_ = std::move(run), join(app, run_->run); }
    // Our game is the one of the party, until it's closed.
    void join(const App& app, const std::string& run);
    bool plays() const { return !joined_.empty(); }

    // Someone is looking and it's time for another picture of our game.
    bool wants() const { return sends_ && since_ >= kEvery && !out_->busy; }
    void show(const Frame& frame);  // Only with pixels.
    void show(Image picture, float aspect);  // Already at live_size.

    // There are screens beside ours.
    bool shown() const { return tiles_.size() > 1; }
    Rect place(float aspect);  // For our own game, in canvas pixels.
    // Colors of our game, for the light around it.
    void glow(const Frame& frame);
    void draw_under(App& app, Canvas& c) const;
    void draw(App& app, Canvas& c);
    std::string about(const App& app) const;  // For the `party` command.

private:
    static constexpr double kEvery = 1 / 31.0, kPhoto = 0.33;
    struct Stream {  // Decoded in the worker.
        LiveDecoder decoder;
        std::mutex lock;
        std::shared_ptr<const Image> picture;
        float aspect = 0;
        std::atomic<int> loss{0};
        int count = 0;  // Packets since the loss was measured.
    };
    struct Peer {
        bool direct = false, watches = false, knows = false;
        int told = -1;  // What we said about watching.
        std::string given;  // The run we told them about.
        double again = 0, heard = -1, since = 0;
        std::vector<std::string> came;
        std::shared_ptr<Stream> stream = std::make_shared<Stream>();
        std::string playing;
    };
    struct Tile {
        std::string id;  // Empty for ours.
        int seat = 0;
        float x = 0, y = 0, w = 0, h = 0, in = 0;
        Rect at() const;
        std::shared_ptr<const Image> of;  // What `small` was made from.
        std::shared_ptr<const Image> small;
        float aspect = 0;  // Of the picture, 0 until there is one.
        Image glow;  // The picture in a few colors.
        double glowed = -1;
    };
    struct Out {
        std::atomic<bool> busy{false};
        std::mutex lock;
        std::vector<std::string> packets;
        std::string photo;
    };
    void arrange(App& app, double dt);
    void send(App& app);
    void encode(std::function<Image()> make, float aspect);
    void glow_from(Tile& tile, const uint32_t* pixels, int w, int h, int stride, bool bgra) const;
    Tile* own();
    void draw_tile(App& app, Canvas& c, Tile& tile, const Friend& f);
    void draw_name(App& app, Canvas& c, const Tile& tile, const std::string& name, float alpha) const;

    std::map<std::string, Peer> peers_;
    std::vector<Tile> tiles_;
    std::optional<Netplay::Start> run_;
    std::string joined_;
    bool linked_ = false, sends_ = false, refresh_ = false, served_ = false;
    double time_ = 0, since_ = 0, photo_ = 0, moved_ = 0, told_loss_ = 0, began_ = 0;
    double rate_ = 200e3;
    float aspect_ = 0;  // Of all the places.
    int near_ = 0;  // Viewers with a direct connection. served_: there is one without it.
    std::shared_ptr<Out> out_ = std::make_shared<Out>();
    LiveEncoder encoder_, photos_;  // Only used in the worker.
    Worker worker_;  // Last, so it stops first.
};

}  // namespace catui
