// The saves of the active profile, in the parts that are kept in the cloud. Each set has all the files of one
// game, or of a memory card, and the same name on every device. Quick saves are not included, since they may
// not work with another version of the core.
//
// Names, from the folder `saves` of the profile:
//   <console>/<file>                one file per game, with its clock (.srm, .rtc), or a shared card
//   <console>/title-<16 digits>     3DS and Wii. extdata-<8 digits>: more data of the 3DS
//   psp/<9 letters of the disc>     gamecube/<file of the card>
//   emulators/<name>/<title>        PS3, PS4, Switch and Wii U, and each card of the PS2
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/platform.hpp"

namespace catui {

struct SaveSet {
    std::string name;
    std::vector<fs::path> files;  // Inside saves_folder(), sorted.
    uint64_t bytes = 0;
    int64_t time = 0;  // Of the newest file.
    std::string stamp;  // Changes with the size or the time of any file.
};

fs::path saves_folder();
// Set of a file inside saves_folder(), or empty if it isn't a save, like the caches and settings some cores
// keep in the same place.
std::string save_set_of(const fs::path& inside);
// Largest size of all the files of a set. Larger ones only stay on this device. 0 if it isn't a set.
uint64_t save_set_most(const std::string& name);
std::string save_set_console(const std::string& name);  // System::id
// One that holds the saves of several games: a memory card.
bool save_set_shared(const std::string& name);
// The name has the file or the serial number of the game. On the other consoles nothing says which one it is.
bool save_set_tells_game(const std::string& name);
// Number of the game it's of, as in console_number but in lower case. Empty if the name doesn't have it.
std::string save_set_number(const std::string& name);
// These read the disk, so run them in a thread.
std::vector<SaveSet> save_sets();
// Hash of the contents, the same on every device. Empty if a file can't be read.
std::string save_mark(const SaveSet& set);
// The same files always make the same zip.
bool pack_save(const SaveSet& set, const fs::path& zip);
std::string file_hash(const fs::path& file);
// Replaces a set with the one in the zip. What was there is moved to saves_before(), never deleted here.
// Nothing changes if it fails. Not while a game of that console is open.
// time: when it was saved (Unix), for the files.
// only_copy: what was there is nowhere else, so trim_saves_before() leaves it.
enum class Unpacked {
    Done,
    Bad,  // Damaged, or with files that don't belong to the set.
    Waits,  // The emulator has to be opened once on this device first.
    Failed,
};
Unpacked unpack_save(const std::string& name, const fs::path& zip, bool only_copy = false, int64_t time = 0);
fs::path saves_before();
// Deletes what was replaced over a month ago and was also in the cloud, except for the last ones.
void trim_saves_before();

}  // namespace catui
