// SPDX-License-Identifier: GPL-3.0-or-later
// What CATui adds to Libretro for cores that show their pictures by themselves. The same file is in the Eden
// core (catui-eden, shared/catui.h).
#pragma once
#include "libretro.h"

// Called in every retro_run.
#define CATUI_ENVIRONMENT_UNDERLAY (RETRO_ENVIRONMENT_PRIVATE | 0xC0)
struct catui_underlay {
    // From the core: the time in ms between the pictures shown there since the last call.
    const float* times;
    unsigned count;
    // From the frontend: the ASurfaceControl to give the pictures to, or null to draw them with OpenGL.
    void* surface;
};

// Called when it changes, from any thread: the shaders being built.
#define CATUI_ENVIRONMENT_SHADERS (RETRO_ENVIRONMENT_PRIVATE | 0xC1)
struct catui_shaders {
    unsigned count;
    unsigned total;  // While a game opens, count of them are ready. 0 if unknown, and count is how many there are to build.
};

// Called once the game is loaded, by cores that emulate in threads of their own (ARMSX2, core/frames.cpp there). The
// frontend gives frame, and the core calls it from the emulation after each frame of the game, which waits for it, so
// the memory of SET_MEMORY_MAPS can be read.
#define CATUI_ENVIRONMENT_FRAMES (RETRO_ENVIRONMENT_PRIVATE | 0xC2)
struct catui_frames {
    void (*frame)(void);
};
