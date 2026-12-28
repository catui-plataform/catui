// Vibration of the device, felt under the finger. Only Android supports it
// (platforms/android/haptics.cpp).
#pragma once

namespace catui::haptics {

enum class Feel { Step, Press };

#ifdef __ANDROID__
bool supported();  // Projectors and TV boxes don't vibrate.
void play(Feel feel, int strength);  // strength: 1 to 3, or 0 for nothing.
#else
constexpr bool supported() { return false; }
inline void play(Feel, int) {}
#endif

}  // namespace catui::haptics
