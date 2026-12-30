// How the party plays, a tab of its page (PlayerPage): a ticket with the game, the mode and the code of
// the party, and the button to play. The leader changes the game and the mode, and the others see the
// same ticket.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/party.hpp"
#include "gfx/canvas.hpp"
#include "input/input.hpp"

namespace catui {

class App;
class GamePicker;
struct Hint;

const char* mode_name(PartySetup::Mode mode);

class PartyLobby {
public:
    PartyLobby();
    ~PartyLobby();
    // making: the party was just created, so choose the mode and then the game.
    void open(App& app, bool making);
    void close();
    bool making() const { return making_; }
    bool picking() const { return picking_; }
    bool typing() const;
    // Made: the mode and the game of a new party were chosen. Game: back to the one that is open.
    enum class Went { Stay, Made, Game };
    Went act(App& app, Act a);
    void update(App& app, double dt, bool here);  // here: it has the focus.
    void draw(App& app, Canvas& c, const Rect& r, float lit);  // lit: opacity of the focus.
    std::vector<Hint> hints(App& app) const;

private:
    enum class Part { Game, Mode, Play };
    // Places on the ticket. In a narrow page the stub is below.
    struct Ticket {
        Rect all, art, words, mosaic, stub;
        bool upright = true;  // The code goes down the stub.
    };
    Ticket ticket_in(const Rect& r) const;
    void step(App& app, int way);  // Another mode.
    void swipe(App& app, float dx);  // Moved by a finger, in pixels.
    void turn_code(App& app);  // Shows the code, or covers it.
    void refuse(App& app);  // Only the leader can change it.
    bool wear(App& app);  // Uses the mode of the ticket. False if it can't be used now.
    void pick(App& app);
    Went play(App& app);
    bool can_play(App& app) const;
    void focus(App& app, Part part);
    void draw_paper(Canvas& c, const Ticket& t);
    void draw_game(App& app, Canvas& c, const Rect& r);
    void draw_words(App& app, Canvas& c, const Rect& r, bool narrow);
    void draw_mosaic(App& app, Canvas& c, const Rect& r) const;
    void draw_stub(App& app, Canvas& c, const Ticket& t);
    void draw_play(App& app, Canvas& c, const Rect& r, float lit);

    Part part_ = Part::Game;
    int card_ = 0, was_ = 0;  // The mode on the ticket, and the one before.
    float since_ = 9, opened_ = 9, coded_ = 9;  // Seconds since the mode changed, it opened and the code was shown or covered.
    bool shown_ = false;  // The code is covered by default, in case the player is streaming.
    float card_x_ = 0, drag_ = 0;  // The drawings of the modes are side by side. card_x_: which one is seen.
    bool held_ = false, swiped_ = false;  // A finger is on the screen, and it already changed the mode.
    std::unique_ptr<GamePicker> picker_;
    bool picking_ = false, making_ = false;
    Image paper_, small_, logo_;  // small_, logo_: low resolution copies of the art and the logo.
    std::shared_ptr<const Image> small_of_, logo_of_;
};

}  // namespace catui
