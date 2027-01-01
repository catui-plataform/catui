// Account form (core/account): sign in, register, recover or change the password, link Discord,
// change the account name and delete the account. In the first-time setup nothing is saved until the end, and the result is
// returned by `took`. In the settings each action opens its own form.
#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "core/account.hpp"
#include "ui/own_page.hpp"
#include "ui/spots.hpp"

namespace catui {

std::string rename_wait_text(const Account& of);  // Like "in 6 days". Empty if the name can be changed.

class AccountPage final : public OwnPage {
public:
    enum class Of { FirstSteps, Guest, Password, Discord, Delete, Rename };
    explicit AccountPage(Of of) : of_(of), first_(of == Of::FirstSteps) {}
    void start(App& app) override;
    Went act(App& app, Act a) override;
    void update(App& app, double dt) override;
    void draw(App& app, Canvas& c, const Rect& r) override;
    void draw_over(App& app, Canvas& c) override;
    std::vector<Hint> hints(App& app) const override;
    bool typing() const override { return bound_ != None; }
    bool captures() const override { return true; }
    bool done() override { return !first_ && std::exchange(finished_, false); }
    bool takes_edit() const override { return true; }
    bool takes_pages() const override { return true; }
    int above() const override { return scrolls() ? std::min(int(scroll_), most_) : 0; }
    int below() const override { return scrolls() ? std::max(0, most_ - int(scroll_)) : 0; }

    bool on_keyboard() const { return keys_ && bound_ != None; }  // The on-screen keyboard is open.
    bool shows_code() const { return at_ == At::Recovery; }
    // First-time setup only. Returns true once when the user signs in or continues as a guest.
    bool finished() { return std::exchange(finished_, false); }
    const std::optional<AccountLink::Answer>& took() const { return took_; }

private:
    // Browser: waiting for the Discord page. Tied: Discord is linked. Recovery: shows the recovery
    // code once.
    enum class At { Form, Browser, Tied, Recovery };
    // Name: choose a name for a Discord account. Tie: confirm the password before linking Discord.
    enum class Want { Enter, Make, Recover, Name, Change, Tie, Delete, Rename };
    enum Field { Name, Code, Old, Password, Again, kFields, None = -1 };
    enum class Item { Tabs, Field, Submit, Forgot, Discord, Guest };
    struct Row {
        Item item;
        Field field = None;
    };
    std::vector<Row> rows(const App& app) const;
    Row chosen(const App& app) const;
    bool root() const { return want_ != Want::Recover && want_ != Want::Name; }
    void form(App& app, Want want);
    void focus(App& app, int row);
    void bind(App& app);
    void let_go();
    void next(App& app);
    void turn(App& app, Want to);
    void choose(App& app, Item item);
    void submit(App& app);
    void wrong(App& app, const char* why, Field field = None);
    void hear(App& app, const AccountLink::Answer& a);
    Went back(App& app);
    void finish(App& app);
    bool spot(App& app, const Canvas& c, const Rect& r, Item item, Field field = None);
    void draw_form(App& app, Canvas& c, const Rect& r);
    bool scrolls() const { return at_ == At::Form && !on_keyboard(); }
    void draw_field(App& app, Canvas& c, const Rect& r, Field field, bool on);
    void draw_discord(App& app, Canvas& c, const Rect& r);
    void draw_recovery(App& app, Canvas& c, const Rect& r);

    const Of of_;
    const bool first_;
    At at_ = At::Form;
    Want want_ = Want::Enter;
    int row_ = 0;
    float since_ = 0, wrong_t_ = 9, tab_ = 0;
    float turned_ = 9;
    ListRoll roll_;
    float scroll_ = 0;
    int most_ = 0, seen_h_ = 0, top_ = 0, focus_y_ = 0;  // Set while drawing. focus_y_ is from the top of the form.
    int way_ = 0;  // Direction of the page transition: 1 forward, -1 back.
    float made(const App& app) const;
    std::array<std::string, kFields> values_;
    TextEntry entry_;
    Field bound_ = None;
    bool keys_ = false;
    bool seen_ = false, eye_ = false;  // eye_: the button that reveals the password is focused.
    std::string error_, recovery_;
    Field error_of_ = None;
    HoldAsk ask_;
    AccountLink link_;
    std::optional<AccountLink::Answer> took_;  // Kept until the recovery code has been shown.
    bool finished_ = false, paged_ = false;
};

}  // namespace catui
