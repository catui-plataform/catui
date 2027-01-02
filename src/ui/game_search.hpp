// Page of the game editor to choose the matching iiDB game. Searches by name and lists the results,
// warning if a game has no media. If the player had already chosen one, the last item goes back to
// automatic detection. The editor applies the choice (Library::choose).
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "library/library.hpp"
#include "ui/app.hpp"
#include "ui/entrance.hpp"
#include "ui/widgets.hpp"

namespace catui {

class GameSearch {
public:
    enum class Went { Stay, Back, Chosen };
    // of_app: the texts talk about an app instead of a game.
    void open(App& app, const Game& game, bool of_app = false);
    bool typing() const { return search_.focused; }
    bool on_screen(const App& app) const { return search_.on_screen(app); }
    void draw_typing(App& app, Canvas& c, const Rect& r) { search_.draw_typing(app, c, r, ask_name()); }
    // nullptr if there are no results or the last item is focused.
    const Candidate* focused() const { return pick_ < int(items_.size()) ? &items_[size_t(pick_)] : nullptr; }
    int64_t chosen() const { return focused() ? focused()->id : 0; }  // Value for Library::choose.
    Went act(App& app, Act a);
    void update(App& app, double dt);
    std::vector<Hint> hints(App& app) const;
    // margin: distance to the edge of the panel.
    void draw(App& app, Canvas& c, const Rect& r, int margin);

private:
    void ask(App& app);
    const char* ask_name() const { return app_ ? tr("digite o nome do app", "type the name of the app") : tr("digite o nome do jogo", "type the name of the game"); }
    int count() const { return int(items_.size()) + own_; }

    SearchField search_;
    std::string asked_, file_;
    std::vector<Candidate> items_;  // Previous results, kept while searching.
    int64_t now_ = 0;
    bool own_ = false, taken_ = true, app_ = false;
    int pick_ = 0, pitch_ = 27;
    float scroll_ = 0, lit_ = 0, held_ = 0, typed_ = 0;
    ListRoll roll_;
    Rect rows_;
    Entrance in_;
    EdgeMelt melt_;
};

}  // namespace catui
