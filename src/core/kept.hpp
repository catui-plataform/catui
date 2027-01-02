// JSON files with what the player chose: profiles, settings, home and profile page. They survive a
// power loss, and the version from the previous session is kept beside them (.bak) in case they are
// damaged anyway.
#pragma once
#include "core/json.hpp"
#include "core/platform.hpp"

namespace catui {

// Returns an empty object if it's missing. A damaged file is replaced by its backup, or moved aside
// (.damaged) if there is none, so it's never overwritten.
Json read_kept(const fs::path& file);
Json read_backup(const fs::path& file);  // The .bak alone, or an empty object.
void write_kept(const fs::path& file, const Json& j);  // Main thread only.
void remove_kept(const fs::path& file);

}  // namespace catui
