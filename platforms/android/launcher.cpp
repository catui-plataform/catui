// Home screen mode on Android. The work is done by Launcher.java, which reports back through the
// native methods below.
#include "core/launcher.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

#include <atomic>
#include <mutex>

namespace catui::launcher {
namespace {

// Unknown until the activity reports it. Child processes have no activity, so there it stays that way.
enum class State { Unknown, Off, On };
std::atomic<State> state{State::Unknown};
std::atomic<bool> home_pressed{false};
std::atomic<unsigned> version{0};
std::mutex lock;
std::vector<DeviceApp> found;

std::string text_of(JNIEnv* env, jobjectArray list, jsize i) {
    const auto text = static_cast<jstring>(env->GetObjectArrayElement(list, i));
    const char* chars = env->GetStringUTFChars(text, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(text, chars);
    env->DeleteLocalRef(text);
    return out;
}

// Calls use(env, launcher, class) with the Launcher of the activity.
template <class Use>
void with_launcher(Use use) {
    if (!supported()) return;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity || env->PushLocalFrame(16) < 0) return;
    const jmethodID get = env->GetMethodID(env->GetObjectClass(activity), "launcher", "()Lxyz/catui/app/Launcher;");
    const jobject launcher = env->CallObjectMethod(activity, get);
    use(env, launcher, env->GetObjectClass(launcher));
    env->PopLocalFrame(nullptr);
    env->DeleteLocalRef(activity);
}

}  // namespace

bool supported() { return state != State::Unknown; }
bool on() { return state == State::On; }

void turn(bool on) {
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) { env->CallVoidMethod(launcher, env->GetMethodID(type, "turn", "(Z)V"), jboolean(on)); });
}

std::vector<DeviceApp> apps() {
    const std::lock_guard hold(lock);
    return found;
}
unsigned changes() { return version; }

bool open(const DeviceApp& app) {
    bool opened = false;
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) {
        opened = env->CallBooleanMethod(launcher, env->GetMethodID(type, "open", "(Ljava/lang/String;)Z"), env->NewStringUTF(app.id.c_str()));
    });
    return opened;
}

void open_details(const DeviceApp& app) {
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) {
        env->CallVoidMethod(launcher, env->GetMethodID(type, "openDetails", "(Ljava/lang/String;)V"), env->NewStringUTF(app.id.c_str()));
    });
}

bool take_home_press() { return home_pressed.exchange(false); }

}  // namespace catui::launcher

using namespace catui::launcher;

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_changed(JNIEnv*, jclass, jboolean on) { state = on ? State::On : State::Off; }

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_homePressed(JNIEnv*, jclass) { home_pressed = true; }

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_found(JNIEnv* env, jclass, jobjectArray ids, jobjectArray names, jobjectArray titles, jobjectArray versions, jobjectArray pictures) {
    std::vector<DeviceApp> all;
    for (jsize i = 0; i < env->GetArrayLength(ids); ++i) all.push_back({text_of(env, ids, i), text_of(env, names, i), text_of(env, titles, i), text_of(env, versions, i), text_of(env, pictures, i)});
    const std::lock_guard hold(lock);
    found = std::move(all), ++version;
}
