// How often the screen of the device is redrawn. Phones keep it low to save power, and an app has to
// ask for more. Only Android (platforms/android/screen_rate.cpp).
#pragma once

namespace catui {

#ifdef __ANDROID__
// In Hz, 0 if unknown. SDL only knows the one from when the window was made. Call it every frame.
float screen_rate(bool fastest);
#else
constexpr float screen_rate(bool) { return 0; }
#endif

}  // namespace catui
