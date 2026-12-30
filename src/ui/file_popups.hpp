// Popups of the file manager: what can be done with a file, a question with its buttons, and a picture or a
// text opened.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "ui/app.hpp"
#include "ui/widgets.hpp"

namespace catui {

class FileActions {
public:
    struct Item {
        const char* const* icon;  // 9 x 7
        std::string text;
        std::function<void()> run;
        std::function<std::string()> value = nullptr;  // For settings, which stay open when changed.
        bool danger = false;  // In a row of its own.
    };
    // The files they are for. picture draws them in a 44 x 44 square.
    std::string name, about;
    std::function<void(Canvas&, const Rect&)> picture;
    std::vector<Item> items;
    void open(App& app);
    bool is_open() const { return open_; }
    void act(App& app, Act a);
    void update(double dt);
    void draw(App& app, Canvas& c);

private:
    struct Cell {
        int row, column;  // column: -1 for the whole row.
    };
    std::vector<Cell> cells() const;
    int at_ = 0, columns_ = 2, seen_ = 1;
    bool open_ = false;
    float out_ = 0, scroll_ = 0;
    Canvas layer_;
    EdgeMelt melt_;
    ListRoll roll_;
};

class FileAsk {
public:
    struct Button {
        std::string text;
        std::function<void()> run;  // Null only closes it.
        bool danger = false;
    };
    std::string title, text;
    std::vector<std::string> files;  // Only the first ones are shown.
    std::vector<std::pair<std::string, std::string>> facts;
    std::function<void(Canvas&, const Rect&)> picture;  // 56 x 56, beside the facts. May be empty.
    void open(App& app, std::string title, std::string text, std::vector<Button> buttons, int at = 0);
    bool is_open() const { return open_; }
    void act(App& app, Act a);
    void update(double dt);
    void draw(App& app, Canvas& c);

private:
    std::vector<Button> buttons_;
    int at_ = 0;
    bool open_ = false;
    float out_ = 0;
    Canvas layer_;
};

class FileView {
public:
    static bool opens(const fs::path& file);
    // all: the other files of the folder, to go from one to the next.
    void open(App& app, std::vector<fs::path> all, const fs::path& file);
    bool is_open() const { return open_; }
    void act(App& app, Act a);
    void update(double dt);
    void draw(App& app, Canvas& c);
    const fs::path& file() const { return all_[size_t(at_)]; }

private:
    void read(App& app);
    void wrap_lines(int width);
    std::vector<fs::path> all_;
    int at_ = 0, line_ = 0, most_ = 0, wrapped_ = 0;
    std::string text_;
    std::vector<std::string> lines_;
    bool open_ = false, picture_ = false;
    float out_ = 0, scroll_ = 0;
    Image small_;
    std::shared_ptr<const Image> small_of_;
    Canvas layer_;
};

bool is_text(const fs::path& file);

}  // namespace catui
