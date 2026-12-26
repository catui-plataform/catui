// Avatar editor used by the first-time setup and the profile editor. Up, down, left and right move
// between the choices of the open part and apply them immediately. Ok goes to the next part, Back
// to the previous one, and Edit picks a random cat. Parts that don't apply are skipped. Custom
// images can be chosen with the file picker or dropped on the window.
#pragma once
#include <string>
#include <vector>

#include "ui/app.hpp"
#include "ui/avatar.hpp"

namespace catui {

struct Hint;

class AvatarPicker {
public:
    enum Part { Face, Fur, Marks, Behind, Print, kParts };
    enum class Went { Stay, Done, Back };  // Done after the last part, Back before the first one.
    Avatar avatar;
    Image picture;
    void start(const Avatar& now, const Image& own);
    void start();
    Went act(App& app, Act a);
    void update(App& app, double dt);
    void draw(App& app, Canvas& c, const Rect& r, const std::string& name_of);
    std::vector<Hint> hints(const char* done) const;
    int part() const { return row_; }
    int changes() const { return changes_; }  // part_changes is reset when switching parts.
    int part_changes() const { return part_changes_; }
    static Avatar lucky(uint32_t seed);

private:
    bool open_part(int part) const;
    int count(int part) const;
    int slot(int part) const;
    int last_part() const;
    void choose(int part, int k);
    void take(App& app, const std::string& file);
    Avatar shown() const;
    std::string value_name(int row, int k) const;
    void draw_choice(App& app, Canvas& c, const Rect& r, int row, int k);

    int row_ = 0, was_part_ = 0;
    int columns_ = 8;
    float since_[kParts] = {0, 9, 9, 9, 9};
    bool on_picture_ = false;  // The custom image option is focused, even if there is no image yet.
    uint32_t rolls_ = 0;
    float roll_ = 1, changed_ = 1;
    int changes_ = 0, part_changes_ = 0;
};

}  // namespace catui
