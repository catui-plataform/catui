// Moves the folders of CATui 1.0.0 (catui2) to their current name, with the paths saved inside them.
#pragma once

namespace catui {

// Call before anything opens a file in the data folder. Does nothing while another CATui is open.
// If it fails, the old folders stay in use and the next start tries again.
void move_old_folders();

}  // namespace catui
