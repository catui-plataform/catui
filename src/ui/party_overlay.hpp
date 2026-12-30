// Party members over a running game: their photos and connection, stacked on a side of the screen.
// The name and the ping of one appear with the mouse. What they say comes out of the photo in a balloon, and the player can answer right there
// with a key, without opening the chat (PlayerPage). Configured in the panel of the game
// (GameSettings).
#pragma once
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/party.hpp"
#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;
class TextEntry;
struct News;

struct PartyLook {
    bool on = true, signal = true, balloons = true;
    int place = 7;  // Index for stats_place(), only the ones at the sides.
    bool equal = false;  // In the grid, all screens have the same size. Otherwise ours is larger.
    int key = 23;  // SDL_Scancode, T. Another one is used if the game needs it (chat_key).
};
int next_side(int place, int way);
// Keys that can open the balloon to type and that the running game doesn't use. chat_key is the
// chosen one, the first free one if the game uses it, or -1.
std::vector<int> chat_keys(App& app);
int chat_key(App& app);

class PartyOverlay {
public:
    PartyOverlay();
    ~PartyOverlay();
    // Shows an event of a party member in their balloon. Returns false if it has to be shown
    // elsewhere (PlayerBubble).
    bool take(App& app, const News& news);
    bool shows() const;
    // Opens the field in the player's balloon. From the dock, with a gamepad, it's a sheet with the
    // on-screen keyboard instead, since the game doesn't need the buttons there.
    void write(App& app);
    bool typing() const { return writes_ || sheet_; }
    bool sheet() const { return sheet_; }
    // The dock is open over a game and there is someone to talk to.
    bool offers(const App& app) const;
    void act(App& app, Act a);
    void update(App& app, double dt);
    // avoid: area of the performance stats, which may be in the same place.
    void draw(App& app, Canvas& c, const Rect& avoid);
    void draw_sheet(App& app, Canvas& c);

private:
    struct Line {
        std::string text;
        bool said = false;  // Typed by someone, so keep its case.
        bool whole = false;  // Already visible while it was typed, so don't reveal it again.
    };
    struct Row {
        Friend who;
        bool me = false, here = true;
        float in = 0;  // From 0 to 1. Negative while it waits for its turn.
        std::deque<Line> coming;
        std::optional<Line> now;
        bool field = false;  // The balloon is the text field.
        bool shut = false;
        float out = 0, since = 0, wide = 0;  // Balloon: opening animation, time since the text changed, width.
        int ms = 0, level = -1, was = -1;  // level: 0 lost, up to 3. -1 if there is no shared game.
        float turned = 9, hover = 0;
        Rect at;  // Where the photo and the signal were drawn last.
        bool speaks() const { return now || field; }
    };
    // Text of a balloon and its size.
    struct Balloon {
        std::vector<std::string> lines;
        Font font = Font::Cased;
        int w = 0, h = 0, key = 0;
    };
    bool can_write(App& app) const;
    void start_text(App& app);
    void stop(App& app);
    void act_sheet(App& app, Act a);
    Row* mine();
    void talk(App& app, Row& r, double dt);
    void listen(App& app, Row& r, double dt);
    Balloon balloon_of(App& app, const Row& r) const;
    void draw_row(App& app, Canvas& c, const Row& r, const Rect& photo, const Balloon& b, bool left);
    Rect sheet_place(App& app, const Canvas& c) const;
    void draw_beside(App& app, Canvas& c, const Row& r, const Rect& photo, const Balloon& b, bool left);
    void draw_key_chip(App& app, Canvas& c, int y, bool left);
    void draw_words(App& app, Canvas& c, const Row& r, const Balloon& b, int x, int top, int right, int bottom);

    std::vector<Row> rows_;
    bool open_ = false, writes_ = false;
    bool sheet_ = false, asked_ = false;  // asked_: write as soon as the dock is closed.
    float sheet_in_ = 0, sheet_t_ = 0;
    float key_in_ = 0;  // Opening animation of the key to type, below the photos.
    std::unique_ptr<TextEntry> entry_;
    int room_ = 150;  // Width for the text of a balloon, depends on the canvas.
};

}  // namespace catui
