// Vibration on Android, played by CATui.java.
#include "core/haptics.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

#include <algorithm>

namespace catui::haptics {
namespace {

// Calls use(env, activity, class). Child processes have no activity.
template <class Use>
void with_activity(Use use) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity || env->PushLocalFrame(8) < 0) return;
    use(env, activity, env->GetObjectClass(activity));
    env->PopLocalFrame(nullptr);
    env->DeleteLocalRef(activity);
}

}  // namespace

bool supported() {
    static const bool can = [] {
        bool vibrates = false;
        with_activity([&](JNIEnv* env, jobject activity, jclass type) { vibrates = env->CallBooleanMethod(activity, env->GetMethodID(type, "vibrates", "()Z")); });
        return vibrates;
    }();
    return can;
}

void play(Feel feel, int strength) {
    if (strength <= 0 || !supported()) return;
    // A press is one level above a step, except with light, where both are the weakest.
    const int level = std::clamp(strength - (feel == Feel::Step ? 2 : 1), 0, 2);
    with_activity([&](JNIEnv* env, jobject activity, jclass type) { env->CallVoidMethod(activity, env->GetMethodID(type, "vibrate", "(I)V"), jint(level)); });
}

}  // namespace catui::haptics
