#pragma once
#include <filesystem>

#include "gfx/canvas.hpp"

namespace catui {

// Icon inside a Windows program, about 128 pixels or the largest one there is. Empty if it has none.
// Read from the file itself, so it's the same on Linux.
Image program_icon(const std::filesystem::path& program);

}  // namespace catui
