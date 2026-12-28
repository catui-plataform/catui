// Player profiles. Each has its own name, avatar, saves, home and look. Games, cores and covers are
// shared. The list and the last used profile are stored in profiles.json (config_dir).
#pragma once
#include <string>
#include <vector>

#include "core/platform.hpp"

namespace catui {

// Indexes into the lists in ui/avatar, or a custom picture (avatar.png in the profile folder).
struct Avatar {
    // face: cat face or icon. back: background color and pattern.
    int face = 0, fur = 0, marks = 0, color = 0, back = 0;
    bool picture = false;
};

struct Profile {
    std::string id, name;
    Avatar avatar;
    // Created from an install without profiles. Its files stay in the main folders.
    bool root = false;
    int banner = 0;
    int xp = 0;  // Total experience, the level is calculated from it.
};

// Each level needs 50 more experience than the previous one.
struct Level {
    int level = 1, into = 0, need = 100;
};
Level level_of(int xp);

class Profiles {
public:
    static constexpr int kMost = 5;
    void load();  // Converts an install without profiles to a single `root` profile.
    // Only writes the active profile. Others may have been changed by another CATui window.
    void save() const;
    void refresh();  // Reloads the list, another CATui window may have changed it.
    // Name of the lock that keeps a profile from being used in two windows.
    static std::string hold_of(const std::string& id) { return "profile-" + id; }
    const std::vector<Profile>& all() const { return all_; }
    bool empty() const { return all_.empty(); }
    bool can_add() const { return int(all_.size()) < kMost; }
    const Profile* active() const;
    int active_index() const;
    void use(const std::string& id);  // Also changes profile_config_dir and profile_data_dir.
    const Profile& add(const std::string& name, const Avatar& avatar, int banner = 0);
    void update(const Profile& changed);
    // Permanently deletes its saves, home and look. Shared data is kept, including config.json,
    // which a root profile also uses.
    void remove(const std::string& id);
    void gain(int xp);  // Adds experience to the active profile and saves it.

private:
    void write() const;
    void find_lost();
    std::vector<Profile> all_;
    std::string active_;
};

// Contains config.json, home.json, page.json and avatar.png.
fs::path profile_folder(const Profile& p);
fs::path profile_config_dir();  // Same as config_dir if there is no active profile.
fs::path profile_data_dir();  // Same as data_dir if there is no active profile.

}  // namespace catui
