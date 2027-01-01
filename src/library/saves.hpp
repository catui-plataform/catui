// Saves of the active profile: battery saves and save states of libretro cores, and saves of
// standalone emulators. The save folder of each emulator is a symlink to the profile's folder
// (settle_saves), so profiles never share saves and the emulators don't need any configuration.
//
// Save locations inside emulator_home:
//   PCSX2    config/PCSX2/memcards (memory cards with several games each)
//   RPCS3    config/rpcs3/dev_hdd0/home/00000001/savedata (PARAM.SFO and ICON0.PNG)
//   shadPS4  data/shadPS4/home/1000/savedata/<title>/<save> (sce_sys/param.sfo and icon0.png)
//   Eden     data/<name>/nand/user/save/<space>/<user>/<title>, also for its forks
//   Cemu     data/Cemu/mlc01/usr/save/00050000/<title> (meta/meta.xml)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "library/library.hpp"

namespace catui {

struct Save {
    enum Kind { Battery, State, Own } kind = Own;
    std::string name;  // Name stored in the save, may be empty.
    std::vector<fs::path> paths;
    int slot = 0;  // Save states only, from 1 to kSlots.
    std::string on_card;  // PS2 only: folder inside the memory card.
    uint64_t bytes = 0;
    int64_t time = 0;
    fs::path picture;  // Screenshot of a state, or the icon of a PS3 or PS4 save. May be empty.
};

struct GameSaves {
    std::string name;
    const System* system = nullptr;
    fs::path game;  // Empty if the game is not in the library.
    std::vector<Save> saves;
    uint64_t bytes = 0;
    int64_t time = 0;
};

// Points the save folder of an emulator to the active profile. Call it before launching the
// emulator or listing its saves. Existing saves from before profiles are moved to the first one
// that uses the emulator. Nothing is ever deleted.
// Only call this while holding the emulator's lock (hold_of), or a running one would write to the
// wrong profile.
void settle_saves(const Emulator& e);
std::string hold_of(const Emulator& e);
// Every game in an EBOOT.PBP used to share the same save. One that has none of its own starts with a copy of it.
void keep_shared_save(const Launch& launch);
// Settles the emulators that are not in use, and copies what find_saves needs from the library, without
// images.
std::vector<Game> ready_saves(const Library& library);
// All saves of the active profile, sorted by game. Reads many files, so run it in a thread with a
// copy of the library.
std::vector<GameSaves> find_saves(const std::vector<Game>& games);
// Save state slots. The first one uses the path in Launch::state. Each has a screenshot next to it.
inline constexpr int kSlots = 3;
fs::path state_slot(const fs::path& state, int slot);
fs::path state_picture(const fs::path& slot);
fs::path state_achievements(const fs::path& slot);  // Achievements::state, next to it too.
// Modification time of a file (Unix time), or 0 if it doesn't exist.
int64_t written(const fs::path& file);
// Can't be undone. On PS2 memory cards only that save is removed.
bool delete_save(const Save& save);
// Title from a PS3 or PS4 PARAM.SFO. Empty if there is none.
std::string sfo_text(const std::vector<uint8_t>& sfo, const std::string& key);

}  // namespace catui
