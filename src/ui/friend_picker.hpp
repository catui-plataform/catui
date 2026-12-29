// Searchable list of friends, used everywhere something is sent to a friend or one has to be
// chosen, like GamePicker for games. Follows the friends as they come and go, and keeps the focus
// on the same person.
#pragma once
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/widgets.hpp"

namespace catui {

class FriendPicker {
public:
    enum class Went { Stay, Back, Chosen };
    // Row above the friends for something else that can be done, like copying a code.
    struct Extra {
        const char* const* icon;  // 9 x 7 (`mask`).
        std::string text;
    };
    using Only = std::function<bool(const Friend&)>;
    struct Options {
        std::vector<Extra> extras = {};
        bool party = false;  // Also offers the whole party as one row, while in one.
        Only only = {};  // Filters the friends. Empty to show all of them.
    };
    void open(App& app, Options options);
    // What Went::Chosen is about: an extra (its index), the party, or a friend.
    int extra() const;  // -1 if it isn't one.
    bool party() const;
    const Friend* chosen(const App& app) const;  // nullptr if it isn't a friend.
    // Puts a tag on the chosen row, like "sent", until the list is opened again.
    void mark(std::string text);
    bool marked() const;
    bool typing() const { return search_.focused; }
    Went act(App& app, Act a);
    void update(App& app, double dt);
    std::vector<Hint> hints(App& app, const char* choose) const;
    // margin: distance to the edge of the panel.
    void draw(App& app, Canvas& c, const Rect& r, const char* title, int margin = 10);

private:
    struct Row {
        enum Kind { Another, Party, Person } kind;
        std::string key;  // Friend::key, or the index of the extra.
        bool here = true;
        bool operator==(const Row&) const = default;
    };
    void refresh(App& app);
    const Row* at() const { return pick_ < int(rows_.size()) ? &rows_[size_t(pick_)] : nullptr; }
    void draw_row(App& app, Canvas& c, const Rect& r, const Row& row, bool lit);

    Options options_;
    SearchField search_;
    std::vector<Row> rows_;
    std::string tag_;
    std::set<std::string> marks_;  // Keys of the rows with the tag.
    int pick_ = 0;
    float scroll_ = 0, lit_ = 0, held_ = 0, put_ = 9;
    ListRoll roll_;
    Rect list_;
    Entrance in_;
    EdgeMelt melt_;
};

}  // namespace catui
