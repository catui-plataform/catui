// Player page (Act::Notices), with the party, friends, conversations, notifications and options. It
// has three columns: sections, a list, and the content of the selected item, which only expands
// when there is something to show. Only Ok opens an item, so moving around never answers an invite
// by accident. On narrow screens the content replaces the list.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/tune.hpp"
#include "gfx/canvas.hpp"
#include "input/input.hpp"
#include "ui/banner.hpp"
#include "ui/spots.hpp"

namespace catui {

class App;
struct Friend;
struct Notice;
struct Said;
struct Hint;
class TextEntry;
class GamePicker;
class FriendPage;
class HoldAsk;
class Menu;

class PlayerPage {
public:
    PlayerPage();
    ~PlayerPage();
    void open(App& app);
    void close(App& app);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    bool typing() const;
    // True if the page decides which song plays: the one of a friend's profile, or one from a
    // conversation. tune is nullptr for none, and of is whose it is.
    bool sings(const App& app, const Tune*& tune, std::string& of) const;
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    enum Place { Together, Letters, Options, kPlaces };
    enum class Part { Rail, List, Body };
    enum class Typing { No, Code, Name, Words };
    enum class Tool { Open, Enter, Copy, Show, Add, Account };
    static std::vector<Tool> tools_of(const App& app);
    static Act button_of(Tool tool);
    void use(App& app, Tool tool);
    // A row in the list. Tools is the fixed row of buttons above it.
    struct Line {
        enum Kind { Tools, Call, Ask, All, Setup, Of, Leave, Friend, Letter } kind = Of;
        std::string key;
        const catui::Friend* who = nullptr;
        const Notice* letter = nullptr;
        std::string title = "";  // Section title above the row, with the number of items.
        int count = 0;
        // Part of the party card.
        bool member() const { return kind == Setup || kind == Of || kind == Leave; }
    };
    std::vector<Line> lines(const App& app) const;
    enum class Choice { Page, Talk, Call, Befriend, Remove, Accept, Refuse, Join, Dismiss, Leave, Clear };
    std::vector<Choice> choices(const App& app, const Line& l) const;
    Line chosen(const App& app) const;
    int high_of(const Line& l) const;
    std::vector<int> tops(const std::vector<Line>& all) const;
    // sync updates the selected index after the list changes, remember stores the selected item.
    void sync(const App& app);
    void remember(const App& app);
    void press(App& app, Act a);
    void put_light(const App& app);
    void choose(const App& app, const std::string& key);
    bool reads(const App& app) const;  // The selected item has content to show.
    float opened(const App& app) const;
    bool chats(const App& app) const;
    // The content shows the profile page of the selected friend instead of the conversation.
    bool visits(const App& app) const;
    void to_page(App& app);
    void act_page(App& app, Act a);
    void draw_page(App& app, Canvas& c, const Rect& r);
    // Key of the selected conversation, empty for the party.
    std::string with(const App& app) const;
    void turn(App& app, Place to);
    void act_typing(App& app, Act a);
    void act_list(App& app, Act a);
    void act_chat(App& app, Act a);
    // True if the page shortcuts are active, which is only the case in the first two columns.
    bool roams() const;
    void open_menu(App& app);
    void point_at(App& app, const Canvas& c, const Rect& r, const std::string& key, int tool);
    void to_list(App& app);
    void act_setup(App& app, Act a);
    void to_setup(App& app, bool making = false);
    void draw_setup(App& app, Canvas& c, const Rect& r);
    void draw_host(App& app, Canvas& c, const Rect& r, const catui::Friend& host);
    void draw_played(App& app, Canvas& c, const Rect& g, const catui::Friend* host);
    void draw_places(App& app, Canvas& c, const Rect& r);
    void draw_begin(App& app, Canvas& c, const Rect& r, bool on);
    void draw_mode(App& app, Canvas& c, const Rect& r, int mode, bool chosen, bool on);
    void to_chat(App& app);
    void leave_chat(App& app);
    void scroll_chat(App& app, bool up);
    // Moves between the songs of the conversation, scrolling when the next one is far.
    void move_chat(App& app, bool up);
    void to_field(App& app);
    void toggle_song(App& app, const Said& s);
    void copy_song(App& app, const Said& s);
    const Said* song_of(const App& app, unsigned id) const;
    void draw_song(App& app, Canvas& c, const Rect& r, const Said& s);
    void write();
    void draw_quick(App& app, Canvas& c, const Rect& r);
    void say(App& app, const std::string& text);
    void take_invite(App& app, const Notice& n);
    void answer(App& app, const catui::Friend& who, bool yes);
    std::vector<Hint> hints(App& app) const;
    void draw_inside(App& app, Canvas& c, const Rect& body, int most);
    void draw_rail(App& app, Canvas& c, const Rect& r);
    void draw_me(App& app, Canvas& c, const Rect& r);
    void draw_tools(App& app, Canvas& c, const Rect& r);
    void draw_list(App& app, Canvas& c, const Rect& r);
    int draw_game(App& app, Canvas& c, const std::string& name, int right, int cy, int size);
    void draw_line(App& app, Canvas& c, const Line& l, const Rect& r, bool chosen);
    void draw_chat(App& app, Canvas& c, const Rect& r);
    void draw_said(App& app, Canvas& c, const Rect& r);
    void draw_letter(App& app, Canvas& c, const Rect& r);
    void act_options(App& app, Act a);
    int option_high() const;
    void draw_options(App& app, Canvas& c, const Rect& r);
    void draw_nothing(App& app, Canvas& c, const Rect& r, const char* title, const char* about);

    bool open_ = false;
    // The party code is hidden by default, in case the player is streaming.
    bool shows_code_ = false;
    bool made_ = false;  // We created this party, so copy its code once it arrives.
    float out_ = 0;
    bool wide_ = false;
    float wide_t_ = 0;
    Place place_ = Letters;
    Part part_ = Part::List;
    int at_[kPlaces] = {};  // Selected row in each section, and its Line::key.
    std::string key_[kPlaces];
    int tool_ = 0;
    Tool pressed_ = Tool::Add;
    float pressed_t_ = 9;
    float rail_y_ = 1;
    float scroll_ = 0, lit_y_ = 0, lit_h_ = 0;
    ListRoll roll_;
    int options_most_ = 0;
    int high_ = 200;
    float lit_[3] = {0, 1, 0};
    float since_ = 0;
    float shown_ = 0;
    int way_ = 0;  // Direction of the page transition, 0 for vertical.
    float gone_ = -1;
    float changed_ = 9;
    int option_ = 0;
    static constexpr int kPrivacy = 4;
    float switched_[kPrivacy] = {9, 9, 9, 9};
    std::string greeted_;
    float greeted_t_ = 9;
    int waited_ = 0;
    float waited_t_ = 9;
    int quick_ = -1;  // -1 if the quick messages are closed.
    float quick_x_ = 0, quick_to_ = 0;
    Tune mine_;  // Song of the player, sent as a quick message.
    // Songs of the conversation, newest first. low and high: distance from its end, in pixels.
    struct Song {
        unsigned id;
        int low, high;
    };
    std::vector<Song> songs_;
    unsigned song_ = 0, plays_ = 0;  // Said::id of the focused song and of the one playing, or 0.
    float played_ = 0;  // Steps, without an audio device.
    int seen_ = 0;  // Height of the visible part of the conversation.
struct Row {
        float y = 0, h = 0;
        float in = 0;
    };
    std::map<std::string, Row> rows_;
    std::map<std::string, float> talks_;
    float back_ = 0, back_to_ = 0;
    int most_ = 0;
    std::string with_;
    size_t said_ = 0;
    float said_t_ = 9;
    Typing typing_ = Typing::No;
    std::unique_ptr<TextEntry> entry_;
    float typing_t_ = 0;
    int setup_at_ = 0;
    float set_t_ = 9;
    std::unique_ptr<Menu> menu_;
    std::unique_ptr<HoldAsk> ask_;
    std::string leaving_;
    Rect row_at_;
    std::unique_ptr<FriendPage> page_;
    bool paging_ = false;  // Kept while the content closes, see `visits`.
    std::unique_ptr<GamePicker> picker_;
    bool picking_ = false;
    // Guides the leader through choosing a mode and a game after creating a party.
    bool making_ = false;
    bool stacked_ = false;
    EdgeMelt melt_, chat_melt_;
    std::map<std::pair<std::string, int>, Image> games_;
    unsigned games_of_ = 0;  // Changes to the library since games_ was filled.
    BannerView banner_;
    Image own_;
    Canvas layer_;
};

}  // namespace catui
