// calls Main.java
#include "core/device_status.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

namespace catui {

void read_radios(DeviceStatus& status) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    const jclass type = env->GetObjectClass(activity);
    const int dbm = env->CallIntMethod(activity, env->GetMethodID(type, "wifiSignal", "()I"));
    const int bluetooth = env->CallIntMethod(activity, env->GetMethodID(type, "bluetooth", "()I"));
    env->DeleteLocalRef(type), env->DeleteLocalRef(activity);
    status.wifi = dbm > 0 ? -1 : dbm == 0 ? 0 : wifi_bars(dbm);
    status.bluetooth = DeviceStatus::Bluetooth(bluetooth);
}

}  // namespace catui
