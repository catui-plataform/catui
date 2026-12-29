// The refresh rate of the screen, asked of CATui.java.
#include "core/screen_rate.hpp"

#include <SDL3/SDL_system.h>
#include <SDL3/SDL_timer.h>
#include <jni.h>

namespace catui {

float screen_rate(bool fastest) {
    constexpr uint64_t kEach = 250;  // in ms, it changes a moment after it is asked for
    static uint64_t next = 0;
    static float rate = 0;
    static bool asked = false;
    if (SDL_GetTicks() < next && asked == fastest) return rate;
    next = SDL_GetTicks() + kEach, asked = fastest;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return rate;
    static const jmethodID method = [&] {
        const jclass type = env->GetObjectClass(activity);
        const jmethodID found = env->GetMethodID(type, "screenRate", "(Z)F");
        return env->DeleteLocalRef(type), found;
    }();
    rate = env->CallFloatMethod(activity, method, jboolean(fastest));
    env->DeleteLocalRef(activity);
    return rate;
}

}  // namespace catui
