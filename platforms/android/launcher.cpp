// Home screen mode on Android. The work is done by Launcher.java, which reports back through the
// native methods below.
#include "core/launcher.hpp"

#include <SDL3/SDL_system.h>
#include <jni.h>

#include <atomic>
#include <map>
#include <mutex>

namespace catui::launcher {
namespace {

// Unknown until the activity reports it. Child processes have no activity, so there it stays that way.
enum class State { Unknown, Off, On };
std::atomic<State> state{State::Unknown};
std::atomic<bool> home_pressed{false};
std::atomic<unsigned> version{0}, returned{0};
std::mutex lock;
std::vector<DeviceApp> found;
std::map<std::string, bool> there;  // Answers of installed(), until the player comes back.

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

unsigned returns() { return returned; }

bool installed(const std::string& activity) {
    {
        const std::lock_guard hold(lock);
        if (const auto it = there.find(activity); it != there.end()) return it->second;
    }
    bool is = false;
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) {
        is = env->CallBooleanMethod(launcher, env->GetMethodID(type, "installed", "(Ljava/lang/String;)Z"), env->NewStringUTF(activity.c_str()));
    });
    const std::lock_guard hold(lock);
    return there[activity] = is;
}

bool play(const std::string& activity, const Handover& how, const std::filesystem::path& game) {
    bool opened = false;
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) {
        // NewStringUTF expects Java's own variant of UTF-8, which differs for some file names.
        const std::string file = game.string();
        const jbyteArray bytes = env->NewByteArray(jsize(file.size()));
        env->SetByteArrayRegion(bytes, 0, jsize(file.size()), reinterpret_cast<const jbyte*>(file.data()));
        const jclass text = env->FindClass("java/lang/String");
        const jobject path = env->NewObject(text, env->GetMethodID(text, "<init>", "([BLjava/lang/String;)V"), bytes, env->NewStringUTF("UTF-8"));
        const jmethodID play = env->GetMethodID(type, "play", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ZLjava/lang/String;)Z");
        opened = env->CallBooleanMethod(launcher, play, env->NewStringUTF(activity.c_str()), env->NewStringUTF(how.action), env->NewStringUTF(how.category), env->NewStringUTF(how.extra),
                                        jboolean(how.fresh), path);
    });
    return opened;
}

bool open_app(const std::string& activity) {
    bool opened = false;
    with_launcher([&](JNIEnv* env, jobject launcher, jclass type) {
        opened = env->CallBooleanMethod(launcher, env->GetMethodID(type, "openApp", "(Ljava/lang/String;)Z"), env->NewStringUTF(activity.c_str()));
    });
    return opened;
}

bool take_home_press() { return home_pressed.exchange(false); }

}  // namespace catui::launcher

using namespace catui::launcher;

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_changed(JNIEnv*, jclass, jboolean on) {
    state = on ? State::On : State::Off;
    const std::lock_guard hold(lock);
    there.clear(), ++returned;
}

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_homePressed(JNIEnv*, jclass) { home_pressed = true; }

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_Launcher_found(JNIEnv* env, jclass, jobjectArray ids, jobjectArray names, jobjectArray titles, jobjectArray versions, jobjectArray pictures) {
    std::vector<DeviceApp> all;
    for (jsize i = 0; i < env->GetArrayLength(ids); ++i) all.push_back({text_of(env, ids, i), text_of(env, names, i), text_of(env, titles, i), text_of(env, versions, i), text_of(env, pictures, i)});
    const std::lock_guard hold(lock);
    found = std::move(all), ++version;
}
