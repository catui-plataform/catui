// Folder picker on Android, which SDL doesn't have. The work is done by Chosen.java.
#include "core/platform.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

namespace catui {

void choose_folder(const fs::path&) {
    if (!begin_choosing()) return;
    bool opened = false;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (env && activity && env->PushLocalFrame(8) >= 0) {
        opened = env->CallBooleanMethod(activity, env->GetMethodID(env->GetObjectClass(activity), "chooseFolder", "()Z"));
        env->PopLocalFrame(nullptr);
        env->DeleteLocalRef(activity);
    }
    if (!opened) end_choosing("", tr("este aparelho não tem um seletor de pastas", "this device has no folder picker"));
}

}  // namespace catui

// path is in UTF-8, or null if it can't be used.
extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Chosen_folder(JNIEnv* env, jclass, jboolean chosen, jbyteArray path) {
    std::string text(path ? size_t(env->GetArrayLength(path)) : 0, '\0');
    if (path) env->GetByteArrayRegion(path, 0, jsize(text.size()), reinterpret_cast<jbyte*>(text.data()));
    catui::end_choosing(text, chosen && text.empty() ? catui::tr("não dá pra usar essa pasta", "that folder can't be used") : "");
}
