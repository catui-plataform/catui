#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/avatar.hpp"
#include "ui/menu.hpp"

namespace catui {

// Disables animations. Every ease and follow function then returns its final value
// (App::wear_look).
void set_still(bool still);
bool still();
float ease_out(float t);
float ease_back(float t, float bounce);  // Overshoots 1 depending on the bounce.
// Exponential smoothing, independent of the frame rate.
float follow(float from, float to, double dt, float speed);

// Small preview of the home with a theme. `colors` is the seed for the simulated games.
void draw_small_home(App& app, Canvas& c, const Rect& r, const Theme& th, const int colors[7]);
void draw_small_wall(App& app, Canvas& c, const Rect& r, const Theme& th);
// Leaves the canvas transparent, so the backdrop is visible.
void draw_pattern(App& app, Canvas& c);
// Cache key for a screen shown behind a list or the dock. Changes every now and then to refresh it.
Still::Key rest_key(App& app, const Canvas& c);
void draw_head(Canvas& c, int x, int y, Color fur);
// Icons defined as functions in -1..1 coordinates, so they are sharp at any size.
using Shape = bool (*)(float x, float y);
namespace icon {
bool house(float x, float y);
bool pad(float x, float y);
bool cup(float x, float y);
bool person(float x, float y);
bool gears(float x, float y);
bool head(float x, float y);
bool bag(float x, float y);
bool card(float x, float y);
bool robot(float x, float y);
}  // namespace icon
// 9 x 7 icons, where '#' is a filled pixel.
namespace mask {
extern const char* const trash[7];
extern const char* const leave[7];
extern const char* const warning[8];  // 9 x 8
extern const char* const pencil[7];
extern const char* const plug[7];
extern const char* const move[7];
extern const char* const resize[7];
extern const char* const sliders[7];
extern const char* const save[7];
extern const char* const picture[7];
extern const char* const info[7];
extern const char* const chip[7];
extern const char* const icons[7];
extern const char* const monitor[7];
extern const char* const layers[7];
extern const char* const import[7];
extern const char* const pad[7];
extern const char* const people[7];
extern const char* const person_off[7];
extern const char* const key[7];
extern const char* const at[7];
extern const char* const discord[7];
extern const char* const chat[7];
extern const char* const eye[7];  // Show or hide a password.
extern const char* const no_eye[7];
extern const char* const bell[7];
extern const char* const folder[7];
extern const char* const trophy[7];
extern const char* const store[7];
extern const char* const wrench[7];
extern const char* const speaker[7];
extern const char* const mute[7];
extern const char* const play[7];  // 7 x 7
extern const char* const palette[7];
extern const char* const note[7];
extern const char* const drum[7];
extern const char* const wave[7];
extern const char* const guitar[7];
extern const char* const fast[7];
extern const char* const undo[7];
extern const char* const sync[7];
extern const char* const copy[7];
extern const char* const paste[7];
extern const char* const send[7];
extern const char* const stop[7];  // 7 x 7
extern const char* const clock[7];  // 7 x 7
extern const char* const calendar[7];  // 7 x 7
extern const char* const arrow_down[5];  // 5 x 5
extern const char* const wifi[3][11];  // 15 x 11, from the dot to the outer arc
extern const char* const bluetooth[12];  // 8 x 12
extern const char* const bolt[8];  // 6 x 8
}  // namespace mask
inline constexpr Color kDiscord = rgb(0x5865f2);
// Draws a mask centered at (cx, cy), scaled by `times`.
void draw_mask(Canvas& c, const char* const* icon, int cx, int cy, int times, Color ink);
// Emulator icon from assets/cores. Empty if there is none.
enum class IconCut { Small, Big, Disc };  // 16 x 16, 32 x 32, and 96 x 96 for a full disc label.
const Image& emulator_icon(const std::string& id, IconCut cut = IconCut::Small);
constexpr Color kSettingsColor = rgb(0x8080ff), kAppsColor = rgb(0x2fbf8a);
void draw_place_icon(App& app, Canvas& c, const Rect& r, Color color, Shape shape);
// Background of every box in the interface.
// solid: drawn on top of other content. radius: overrides the default one.
void draw_panel(App& app, Canvas& c, const Rect& r, bool solid = false, int radius = -1);
// For panels with an animated width. Uses a single image generated for `widest`, instead of one for
// each width.
void draw_growing_panel(App& app, Canvas& c, const Rect& r, int widest, bool solid = false);
void draw_accent(App& app, Canvas& c, const Image& mask, int x, int y, float alpha = 1);
const Image& picture_of(const char* const* mask);
// Highlight around the focused item.
void draw_focus(App& app, Canvas& c, const Rect& r, int radius, float alpha = 1);
// For a moving highlight. Generates the image for `to` and scales it, instead of one for every size
// in between.
void draw_focus_gliding(App& app, Canvas& c, Canvas& layer, const Rect& now, const Rect& to, int radius, float alpha = 1);
// Horizontal gradient from a solid color to transparent, cached in `kept`.
void draw_veil(Canvas& c, Image& kept, const Rect& r, Color color);
void draw_loading(App& app, Canvas& c, int cx, int cy, int radius);
// Fades from the placeholder of a tile to its image once the media of a game have been downloaded.
// Call `keep` while waiting.
class Arrival {
public:
    void keep(const Canvas& c, const fs::path& game, const Rect& r, int radius);
    void update(App& app, double dt);
    bool fading(const fs::path& game) const { return t_ < 1 && game == game_; }
    void draw(Canvas& c, const Rect& r) const;

private:
    Image waiting_, was_;
    fs::path waits_, game_;
    float t_ = 1;
};
// Same highlight in other colors. Only for special events, never for the focus.
void draw_light(App& app, Canvas& c, const Rect& r, int radius, Color from, Color to, float alpha = 1);
// Warning message in a single line.
constexpr int kNoteHeight = 15;
void draw_note(App& app, Canvas& c, const Rect& box, std::string_view text);


std::string when_text(int64_t at);  // "hoje 14:30", "21/11/2026"
std::string day_text(int64_t at);  // "ontem", "há 5 dias", "12 de nov"
std::string time_text(int64_t seconds);  // "38 h 20 min"
std::string size_text(uint64_t bytes);  // "812 KB", "1.4 GB"
// Confirmation popup for permanent actions, where Ok has to be held.
class HoldAsk {
public:
    void open(App& app);
    bool is_open() const { return open_; }
    bool act(App& app, Act a);  // Returns true if the popup handled the action.
    bool update(App& app, double dt);  // Returns true once when it's confirmed.
    // face draws the 44 x 44 image of the item. gone is what will be deleted, stays is what won't.
    // word: on the button, "hold to delete" by default.
    void draw(App& app, Canvas& c, const std::string& ask, const std::string& gone, const std::string& stays, const std::function<void(Canvas&, const Rect&)>& face, const char* word = nullptr);

private:
    // let_go_: Ok was released after opening the popup, so holding it now counts.
    bool open_ = false, let_go_ = false;
    float out_ = 0, hold_ = 0;
    Canvas layer_;
};

// Controls of the settings rows, centered at `mid`. since: seconds since the value changed, for the
// animation. way: direction of the last change. quiet: disabled.
// high: taller ones are easier to touch.
void draw_switch(App& app, Canvas& c, int right, int mid, bool on, float since, bool quiet = false, int high = 12);
// Download icon for items that aren't downloaded yet, or a ring while downloading.
void draw_download(App& app, Canvas& c, const Rect& r, bool coming);
// Page shown when something needs ffmpeg (Animations::NoTool). bring_ffmpeg installs it, or
// returns false if it's already coming. The caller should continue once Animations::has_tool is true.
void draw_ffmpeg(App& app, Canvas& c, const Rect& r);
bool bring_ffmpeg(App& app);

// Animated arrow that shows a list has more items in that direction. hidden is the number of hidden
// pixels. Always draw it next to the list, not on top.
class ListRoll;
enum class Toward { Left, Right, Up, Down };
void draw_more(App& app, Canvas& c, int tip_x, int tip_y, Toward way, int hidden);
// Scroll arrows between `from` (end of the rows) and `to` (edge of the panel). Narrow panels should
// leave kMoreRoom free while the list can scroll.
constexpr int kMoreRoom = 8;
// roll: a press on an arrow scrolls it, for lists where up and down change a value.
void draw_more_beside(App& app, Canvas& c, int from, int to, const Rect& seen, int above, int below, ListRoll* roll = nullptr);
// high: above 16 its arrows are buttons, easy to touch.
void draw_choice(App& app, Canvas& c, int right, int mid, int w, std::string_view text, bool focused, float since, int way, bool quiet = false, float held = -1, int high = 16);
void draw_slider(App& app, Canvas& c, int right, int mid, float value, std::string_view text, bool quiet = false);

// Text that scrolls horizontally if it doesn't fit. held is the time since it was focused, or
// negative to cut it with "...".
void draw_fitted(App& app, Canvas& c, int x, int y, int width, std::string_view s, Color color, float held = -1, Font font = Font::Small);
// For items with several texts, so only one scrolls at a time. overs has the excess width of each.
// Returns `held` for the active one and -1 for the others.
float fitted_turn(float held, std::initializer_list<int> overs, size_t which);

struct Hint {
    Act act;  // Left stands for both directions (draw_sides).
    const char* text;
    const char* key = nullptr;  // Key to show instead of the default one, like "key:escape".
};
void draw_button(App& app, Canvas& c, const Rect& r, std::string_view text, bool chosen = false, Color tint = 0);
// Button at the right of a row, for what happens right there. Only the icon (7 x 7) when text is empty.
constexpr int kRowButton = 17;
int row_button_width(std::string_view text);
void draw_row_button(App& app, Canvas& c, const Rect& r, const char* const* icon, std::string_view text, bool chosen, bool pressed);
// Draws the button for an action on the current device and returns its width. It can be clicked.
// With a finger it's a mark to touch, or an arrow if it turns pages (upright: up and down).
int draw_key(App& app, Canvas& c, Act act, int x, int y, bool upright = false);
int draw_prompt(App& app, Canvas& c, const std::string& name, int x, int y, bool down = false);
// Button hints in a panel. Back is always the last one, at the right end and a little apart from the others, so
// it's found in the same place everywhere. width makes the panel wider.
void draw_hints(App& app, Canvas& c, std::vector<Hint> hints, int right, int bottom, int width = 0);
Rect hints_place(App& app, const Canvas& c, std::vector<Hint>& hints, int right, int bottom, int width = 0);
// Removes hints from the front until the rest fits, since Ok is the most obvious one. Back stays.
void fit_hints(App& app, std::vector<Hint>& hints, int room);
void draw_hint_row(App& app, Canvas& c, const std::vector<Hint>& hints, int x, int y, int high);
// The hints of a screen in its foot, r: the button that opens the dock alone at the left, always there so the
// player knows where it is, and the others at the right.
void draw_foot(App& app, Canvas& c, std::vector<Hint> hints, const Rect& r, bool menu = true);
int menu_width(App& app);
int key_width(App& app, Act act);
// Tabs across the top of a page, with the shoulder buttons at both ends. lit: animated position of
// the line. news: number of unread items. keys: whether the shoulder buttons are active.
struct PageTab {
    const char* const* icon;
    std::string name;
    int news = 0;
};
constexpr int kPageTabs = 20;
void draw_page_tabs(App& app, Canvas& c, const Rect& r, const std::vector<PageTab>& tabs, int chosen, float lit, bool keys = true);
// Picture of an achievement with its rim: gold in hardcore, silver in casual, and grey if it wasn't earned.
void draw_badge(App& app, Canvas& c, const Rect& r, const Achievement& what);
Color trophy_color(const App& app);  // Gold that can also be read on the light theme.
// Thin bar, from 0 to 1.
void draw_bar(App& app, Canvas& c, const Rect& r, float full, Color ink);
// Pill with a short text, 9 pixels tall. Returns its width.
int tag_width(std::string_view text);
int draw_tag(Canvas& c, int x, int y, std::string_view text, Color color);
// Value under its label, 14 pixels tall, with a 7 x 7 icon at the left.
int stat_width(std::string_view label, std::string_view value);
void draw_stat(App& app, Canvas& c, int x, int y, const char* const* icon, std::string_view label, std::string_view value, Color ink);
// Whether the saves of a game are in the cloud. 13 x 8.
constexpr int kCloudW = 13, kCloudH = 8;
void draw_cloud(Canvas& c, int x, int y, CloudSave state);
// Buttons to change a value: the d-pad on a gamepad, or two arrow keys.
int sides_width(App& app, bool upright = false);
void draw_sides(App& app, Canvas& c, int x, int cy, bool upright = false);
// Height of the hints panel, which depends on the button images in use. Always use this for layout
// instead of a fixed number.
int hints_height(App& app);
Rect clock_rect(App& app, int right);
void draw_clock(App& app, Canvas& c, int right);
Color player_color(int seat);
// The place of a player in a party, with its number. back, ink: colors of a free one.
void draw_seat(Canvas& c, int x, int y, int side, int seat, bool taken, Color back, Color ink);
int hints_width(App& app, const std::vector<Hint>& hints);

// Popup window with its hints at the bottom. out: opening animation, from 0 to 1. inside: draws the
// content (`popup_body`, or all of r without hints).
int popup_foot(App& app);
Rect popup_body(App& app, const Rect& r);
// widest: maximum width, if it's animated (draw_growing_panel). firm: opacity of the glass, for
// popups with a lot of text. behind: change it when the content below the popup changes, to update
// the blur.
void draw_popup(App& app, Canvas& c, Canvas& layer, const Rect& r, float out, bool open, std::vector<Hint> hints,
                const std::function<void(Canvas&, const Rect&)>& inside, int behind = 0, int widest = 0, float firm = 0);

// Normalizes a name for searching: lowercase letters and digits, without accents.
std::string search_key(const std::string& s);
int letters(const std::string& s);  // Number of UTF-8 characters, not bytes.
std::string first_letters(const std::string& s, int n);
std::string upper(std::string s);

// Draws text being typed, animating the last letter and the one that was just erased. y is the top
// of the capital letters. Returns the cursor position.
int draw_typed(App& app, Canvas& c, int x, int y, const std::string& text, float typed, const std::string& gone, float erased, Color ink, Color back,
               Font font = Font::Small);

class TextEntry {
public:
    enum class Went { Stay, Done, Back };
    std::string text;
    // Password input. The characters are hidden unless `seen` is set. Call hide() after start().
    bool secret = false, seen = false;
    // longest: maximum length. spaces: allow spaces. quick: chat mode, which hides the on-screen
    // keyboard when typing on a real one.
    void start(std::string now, int longest, bool spaces = true, bool quick = false);
    bool on_screen(const App& app) const;
    Went act(App& app, Act a);
    void update(App& app, double dt);
    void refuse() { refused_ = 0; }
    void hide(bool shown) { secret = true, seen = shown; }
    // Shows a fixed @ before the text and ignores any that is typed. Call it after start().
    void of_account() { handle_ = true; }
    std::vector<Hint> hints(const App& app, const char* back) const;
    void draw(App& app, Canvas& c, const Rect& r, const char* title, const char* empty, float since);
    // Time since the last letter was typed or erased, for fields that draw their own text
    // (draw_typed).
    float typed() const { return typed_; }
    float erased() const { return erased_; }
    const std::string& gone() const { return gone_; }

private:
    // Middle: space, show the password or clear, depending on the field.
    enum class Does { Type, Shift, Erase, Signs, Accents, Paste, Middle, Ready };
    // The keyboard is 10 units wide.
    struct Key {
        Does does;
        std::string letter;
        float at, wide;
    };
    using Keys = std::vector<std::vector<Key>>;
    Keys keys() const;
    void point(const Keys& all, int row, int column);
    void to_ready();
    bool on_ready() const;
    bool type(const std::string& letter);
    void press_key(App& app);
    void turn_shift(App& app);
    void turn_page(App& app, int to);
    void press_middle(App& app);
    void emptied();
    void erase(App& app, bool quiet = false);
    // Erases, and goes on while the button of this action is held.
    void hold_erase(App& app, Act by);
    Act erases_ = Act::None;
    bool touched_ = false;  // Erasing with the mouse or a finger on the key.
    float erase_in_ = 0;
    int erased_letters_ = 0;
    void clear(App& app);
    int row_ = 0, column_ = 0, longest_ = 14;
    float aim_ = 0;  // Where up and down go, in units.
    bool spaces_ = true, quick_ = false;
    float pressed_ = 1, typed_ = 1, refused_ = 1, erased_ = 1;
    std::string gone_;
    enum Page { Letters, Signs, Accents };
    enum Shift { Off, Once, Lock };
    int page_ = Letters, shift_ = Off;
    bool capital_ = false, handle_ = false;  // capital_: the first letter is a capital.
};
// Size of a popup with only a TextEntry inside.
constexpr int kTypingW = 440, kTypingH = 250;
// Draws the lines of a message being typed, with its cursor. pitch: distance between lines. back:
// color behind the text.
void draw_written(App& app, Canvas& c, int x, int y, int pitch, const std::vector<std::string>& lines, const TextEntry& entry, Color ink, Color back);
// Draws a password field. entry is the active input, or nullptr. Returns the cursor position.
int draw_password(App& app, Canvas& c, int x, int y, int room, const std::string& text, bool seen, const TextEntry* entry, Color ink, Color back);

// Search field above a list. Edit focuses it (Notices in the library) and the list updates while
// typing. Without the on-screen keyboard, text is typed directly in the field.
struct SearchField {
    std::string query;
    bool focused = false;
    void focus(App& app);
    void clear() { query.clear(), focused = false; }
    bool act(App& app, Act a);  // Handles input while focused. Returns true if the text changed.
    bool update(App& app, double dt);
    std::vector<Hint> hints(App& app) const;
    // key: button that focuses it. count: number of results.
    void draw(App& app, Canvas& c, const Rect& button, const Rect& field, size_t found, Act key = Act::Edit);
    // Draws the field and the on-screen keyboard over the list. hint: placeholder text.
    void draw_typing(App& app, Canvas& c, const Rect& r, const char* hint = nullptr);
    // Spots::pick for the items of the list. While typing it only reacts to clicks, which also
    // close the search.
    bool pick(App& app, const Canvas& c, const Rect& r, int& at, int i, Spots::Do changed = nullptr);
    bool on_screen(const App& app) const { return focused && app.settings.screen_keyboard; }

private:
    TextEntry entry_;
    float since_ = 0;
};

const Image& flag(std::string_view code);  // 13 x 9 flag for a language code.

}  // namespace catui
