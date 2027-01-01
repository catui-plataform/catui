// Notifications for events such as invites, updates, messages and achievements. They pop up in a
// corner (Settings::notice_corner), where they can be dragged away, and are then listed on the player
// page. They only last while the app is running. For replies to an action use App::alert instead.
#pragma once
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/party.hpp"
#include "library/achievements.hpp"
#include "gfx/canvas.hpp"

namespace catui {

class App;

// Mastery: all achievements of a game. Download: installed from the store. Cloud: the saves in the account.
enum class NoticeKind { Message, Invite, Update, Alert, Achievement, Mastery, Download, Cloud };
NoticeKind notice_kind(std::string_view name);  // Unknown names return Message.
Color notice_color(NoticeKind kind);
const char* notice_sound(NoticeKind kind);

// Stored by number, so add new ones at the end.
enum class Corner { BottomRight, BottomLeft, TopRight, TopLeft, BottomCenter, TopCenter, Count };
const char* corner_name(int corner);

inline constexpr const char* kAsksFriend = "friend";  // Friend request instead of a party invite.
inline constexpr const char* kNewVersion = "version";  // Opens the updates page when selected.

struct Notice {
    NoticeKind kind = NoticeKind::Message;
    std::string title, text;
    std::optional<Friend> from = {};
    double at = 0;
    int id = 0;
    bool read = false;
    std::string code = "";  // Party code of an invite, kAsksFriend or kNewVersion.
    std::optional<Achievement> won = {};
};

class Notices {
public:
    void push(App& app, NoticeKind kind, std::string title, std::string text, std::optional<Friend> from = {}, std::string code = "");
    void push_won(App& app, const Achievement& what);
    bool popping() const { return !popups_.empty() || !coming_.empty(); }
    const std::vector<Notice>& all() const { return all_; }  // Newest first.
    int unread() const;
    void read(int id);
    void read_all();
    void unread_all();  // Used by the debug panel.
    void take(int id);
    void clear() { all_.clear(), coming_.clear(), popups_.clear(); }
    void update(App& app, double dt);  // Nothing pops up while the player is busy or on their page.
    void draw(App& app, Canvas& c);
    // Presses on the cards, so they never reach what is behind. Call it before anything else uses the mouse.
    // Returns true if the press is on one.
    bool hold(App& app, double dt);

private:
    struct Popup {
        int id;
        double t = 0;
        float slot = 0;  // Position in the stack, animated.
        float drag = 0;  // Moved to the side, in pixels.
        int thrown = 0;  // Side it's leaving by, -1 or 1.
        Rect at = {};
    };
    const Notice* find(int id) const;
    static bool opens_updates(App& app, const Notice& n);
    void choose(App& app, int id);
    float stay(const Notice& n, const App& app) const;
    void draw_card(App& app, Canvas& c, const Notice& n, const Rect& r, float t, float life);
    std::vector<Notice> all_;
    std::deque<int> coming_;
    std::vector<Popup> popups_;  // Newest last.
    double popped_ = -10;
    int held_ = -1;  // Card being pressed.
    bool pulled_ = false;
    float held_from_ = 0, last_x_ = 0, speed_ = 0;
    int next_id_ = 0;
};

// Particle burst. Deterministic, so screenshots are reproducible.
void draw_sparks(Canvas& c, int cx, int cy, float time, int count, float reach, const Color* colors, int ncolors);
void draw_notice_sign(App& app, Canvas& c, const Rect& r, NoticeKind kind);
void draw_envelope(Canvas& c, int x, int y, Color seal, bool open);

}  // namespace catui
