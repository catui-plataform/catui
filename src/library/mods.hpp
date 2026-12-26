// Custom button images, interface sounds and music (docs/mods.md). They can be installed as packs
// (inputs/<id>, sounds/<id> in the data folder), shared by all profiles, or as single files in the
// profile folder (mods/inputs, mods/sounds), which take priority over the pack. A few button packs
// are included (assets/inputs). Files are named after what they replace: xbox_a.png,
// key_return.png, nav.ogg, home.mp3. Anything missing uses the default.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "library/library.hpp"

namespace catui {

enum class Mod { Buttons, Sounds };

struct ModPack {
    std::string id, name, by;
    int pieces = 0;  // Number of files that replace something, or of tiles in a sprite sheet.
    bool ours = false;  // Included with CATui, can't be deleted.
};

// Sounds that can be replaced (Mixer::sfx, Mixer::music) and what they are for. Only for the
// interface, the boot and mascot animations can't be changed.
struct SoundName {
    const char *id, *pt, *en, *about_pt, *about_en;
    enum Group { Buttons, News, Moments, Music, kGroups } group;
};
const std::vector<SoundName>& sound_names();

inline constexpr const char* kModPictures = "png;jpg;jpeg;bmp";
inline constexpr const char* kModSounds = "wav;ogg;mp3";

std::string piece_file(const std::string& piece);  // "xbox:a" becomes "xbox_a".
fs::path mod_folder(Mod kind, const std::string& id);
fs::path own_mods(Mod kind);
// Tries all supported formats. Empty if there is none.
fs::path piece_in(const fs::path& folder, Mod kind, const std::string& piece);
std::map<std::string, fs::path> pieces_in(const fs::path& folder, Mod kind);

class Mods {
public:
    // Called every frame by the settings. Only reads the folder again if it changed, so packs
    // copied by hand show up too.
    const std::vector<ModPack>& packs(Mod kind);
    bool has_own(Mod kind, const std::string& piece);
    // Replaces the previous file. Returns false if it couldn't be written.
    bool keep_own(Mod kind, const std::string& piece, const fs::path& file);
    void drop_own(Mod kind, const std::string& piece);
    void remove(Mod kind, const std::string& id);

    // Imports a pack from a zip or folder in a separate process. Recognizes the packs by Kenney and
    // Xelu, and common names for sounds, and renames the files.
    void bring(Mod kind, const fs::path& source);
    bool busy(Mod kind) const { return job_.busy() && kind_ == kind; }
    void update();
    std::string brought;
    std::string trouble;
    Mod kind() const { return kind_; }

private:
    struct Seen {
        fs::path folder;
        fs::file_time_type when{};
        bool known = false;
        bool changed(const fs::path& now);
    };
    void read_packs(Mod kind, const fs::path& folder, bool ours);
    Seen packs_seen_[2], own_seen_[2];
    std::vector<ModPack> packs_[2];
    std::map<std::string, fs::path> own_[2];
    Job job_;
    Mod kind_ = Mod::Buttons;
    std::string id_;
};

}  // namespace catui
