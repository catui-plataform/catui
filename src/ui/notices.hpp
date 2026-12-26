// Notifications for events such as invites, updates, messages and achievements. They pop up in a
// corner (Settings::notice_corner) and are then listed on the player page. They only last while the
// app is running. For replies to an action use App::alert instead.
#pragma once
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/party.hpp"
#include "gfx/canvas.hpp"

namespace catui {

class App;

// Mastery: all achievements of a game. Download: installed from the store.
enum class NoticeKind { Message, Invite, Update, Alert, Achievement, Mastery, Download };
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
};

class Notices {
public:
    void push(App& app, NoticeKind kind, std::string title, std::string text, std::optional<Friend> from = {}, std::string code = "");
    const std::vector<Notice>& all() const { return all_; }  // Newest first.
    int unread() const;
    void read(int id);
    void read_all();
    void unread_all();  // Used by the debug panel.
    void take(int id);
    void clear() { all_.clear(), coming_.clear(), popups_.clear(); }
    void update(App& app, double dt);  // Nothing pops up while the player is busy or on their page.
    void draw(App& app, Canvas& c);

private:
    struct Popup {
        int id;
        double t = 0;
        float slot = 0;  // Position in the stack, animated.
    };
    const Notice* find(int id) const;
    float stay(const Notice& n, const App& app) const;
    void draw_card(App& app, Canvas& c, const Notice& n, const Rect& r, float t, float life);
    std::vector<Notice> all_;
    std::deque<int> coming_;
    std::vector<Popup> popups_;  // Newest last.
    double popped_ = -10;
    int next_id_ = 0;
};

// Particle burst. Deterministic, so screenshots are reproducible.
void draw_sparks(Canvas& c, int cx, int cy, float time, int count, float reach, const Color* colors, int ncolors);
void draw_notice_sign(App& app, Canvas& c, const Rect& r, NoticeKind kind);
void draw_envelope(Canvas& c, int x, int y, Color seal, bool open);

}  // namespace catui
