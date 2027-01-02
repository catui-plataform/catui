// The Discord of an Android device. The work is done by DiscordLink.java, which answers through the native methods
// below, from other threads.
#include "core/discord_link.hpp"

#include <SDL3/SDL_system.h>
#include <SDL3/SDL_timer.h>
#include <jni.h>

#include <mutex>

namespace catui {
namespace {

constexpr uint64_t kAgain = 60'000;  // ms before trying again if Discord refused. Each try can start its app.

std::mutex lock;
std::vector<std::string> heard;
bool there = false, answered = false;
uint64_t again_at = 0;

// Calls use(env, link, class) with the DiscordLink of the activity. Child processes have no activity.
template <class Use>
void with_link(Use use) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity || env->PushLocalFrame(8) < 0) return;
    const jobject link = env->CallObjectMethod(activity, env->GetMethodID(env->GetObjectClass(activity), "discord", "()Lxyz/catui/app/DiscordLink;"));
    if (link) use(env, link, env->GetObjectClass(link));
    env->PopLocalFrame(nullptr);
    env->DeleteLocalRef(activity);
}

}  // namespace

bool DiscordLink::is_open() const { return open_; }

bool DiscordLink::open(const std::string& application) {
    close();
    {
        const std::lock_guard hold(lock);
        if (SDL_GetTicks() < again_at) return false;
        heard.clear(), there = true, answered = false;
    }
    with_link([&](JNIEnv* env, jobject link, jclass type) { open_ = env->CallBooleanMethod(link, env->GetMethodID(type, "open", "(J)Z"), jlong(std::stoll(application))); });
    // open() of Java closes the last one first, which also says so.
    const std::lock_guard hold(lock);
    return there = open_;
}

void DiscordLink::close() {
    if (!open_) return;
    open_ = false;
    with_link([](JNIEnv* env, jobject link, jclass type) { env->CallVoidMethod(link, env->GetMethodID(type, "close", "()V")); });
}

bool DiscordLink::send(const std::string& json) {
    if (!open_) return false;
    with_link([&](JNIEnv* env, jobject link, jclass type) {
        const jbyteArray bytes = env->NewByteArray(jsize(json.size()));
        env->SetByteArrayRegion(bytes, 0, jsize(json.size()), reinterpret_cast<const jbyte*>(json.data()));
        env->CallVoidMethod(link, env->GetMethodID(type, "send", "([B)V"), bytes);
    });
    return true;
}

bool DiscordLink::receive(std::vector<std::string>& into) {
    if (!open_) return false;
    const std::lock_guard hold(lock);
    for (std::string& one : heard) into.push_back(std::move(one));
    heard.clear();
    if (there) return true;
    if (!answered) again_at = SDL_GetTicks() + kAgain;
    return open_ = false;
}

}  // namespace catui

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_DiscordLink_heard(JNIEnv* env, jclass, jbyteArray message) {
    std::string text(size_t(env->GetArrayLength(message)), '\0');
    env->GetByteArrayRegion(message, 0, jsize(text.size()), reinterpret_cast<jbyte*>(text.data()));
    const std::lock_guard hold(catui::lock);
    catui::heard.push_back(std::move(text)), catui::answered = true;
}

extern "C" JNIEXPORT void JNICALL Java_xyz_catui_app_DiscordLink_closed(JNIEnv*, jclass) {
    const std::lock_guard hold(catui::lock);
    catui::there = false;
}
