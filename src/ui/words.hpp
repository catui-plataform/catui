// Text tile for the home and the profile page, and the popup where a short text is typed.
#pragma once
#include <functional>
#include <string>

#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {

constexpr int kMostWords = 160;

void draw_words(App& app, Canvas& c, const Rect& r, const std::string& words, int radius, bool focused);

class WordsEdit {
public:
    using Done = std::function<void(const std::string& words)>;
    void open(App& app, const std::string& now, Done done, std::string title = {}, std::string empty = {}, int most = kMostWords);
    bool is_open() const { return open_; }
    bool is_seen() const { return open_ || out_ > 0; }
    void act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c);

private:
    TextEntry entry_;
    Done done_;
    std::string title_, empty_;
    bool open_ = false;
    float out_ = 0, since_ = 0;
    Canvas layer_;
};

}  // namespace catui
