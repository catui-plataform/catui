// Opening the games of Steam that need it, and Steam itself. See library/steam.hpp.
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <fstream>

#include "library/steam.hpp"

namespace catui {

namespace {

// The game talks to Steam: it has its library, or its protection (a section of its program).
bool needs_steam(const fs::path& root, const fs::path& program) {
    std::string head(4096, '\0');
    std::ifstream(program, std::ios::binary).read(head.data(), std::streamsize(head.size()));
    if (head.starts_with("MZ") && head.find(".bind") != std::string::npos) return true;
    std::error_code ec;
    int left = 20'000;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator() && left-- > 0; it.increment(ec))
        if (const std::string name = lower(it->path().filename().string()); name == "steam_api.dll" || name == "steam_api64.dll" || name == "libsteam_api.so") return true;
    return false;
}

enum class Client { Closed, Opening, In };
// Steam of the folder. log_from: size of its log of connections before we opened it, or negative.
Client client_of(const fs::path& steam, [[maybe_unused]] int64_t log_from) {
#ifdef _WIN32
    static constexpr const char* kKey = "Software\\Valve\\Steam\\ActiveProcess";
    // Windows only knows one Steam. Another folder can't be asked, so it's taken as open.
    if (const auto roots = steam_roots(); std::find(roots.begin(), roots.end(), real_path(steam)) == roots.end()) return Client::In;
    if (!is_running(registry_number(kKey, "pid"), "steam")) return Client::Closed;
    return registry_number(kKey, "ActiveUser") ? Client::In : Client::Opening;
#else
    // Its own steam.pid is of another namespace in the Flatpak.
    if (log_from < 0) return is_running("steam") ? Client::In : Client::Closed;
    const std::string said = read_text(steam / "logs/connection_log.txt");
    return said.find("[Logged On", int64_t(said.size()) >= log_from ? size_t(log_from) : 0) == std::string::npos ? Client::Opening : Client::In;
#endif
}
bool open_client([[maybe_unused]] const fs::path& steam) {
#ifdef _WIN32
    const std::vector<std::string> args = {(steam / "steam.exe").string(), "-silent"};
#else
    std::vector<std::string> args = {"steam", "-silent"};
    if (steam.string().find("com.valvesoftware.Steam") != std::string::npos) args = {"flatpak", "run", "com.valvesoftware.Steam", "-silent"};
#endif
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // It stays open after us.
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) return log("steam: could not open it: %s", SDL_GetError()), false;
    return SDL_DestroyProcess(p), true;
}
}  // namespace

void start_steam(Launch& launch, const SteamStart& how, const std::atomic<bool>& abandoned, std::atomic<bool>& waiting) {
    if (!how.id || !launch.seamless()) return;
    const bool needs = needs_steam(how.root, launch.game);
#ifdef _WIN32
    const bool through = how.allowed && (needs || how.cloud) && launch.game == how.main;
#else
    const bool through = false;  // It would open outside of our session, with another Proton.
#endif
    if (!needs && !through) return;
    if (client_of(how.steam, -1) != Client::In) {
        std::error_code ec;
        const auto size = fs::file_size(how.steam / "logs/connection_log.txt", ec);
        const int64_t log_from = ec ? 0 : int64_t(size);
        // It may ask for a password or update itself. Then the game is opened anyway, and says what it needs.
        constexpr uint64_t kMost = 60'000;
        const uint64_t until = SDL_GetTicks() + kMost;
        waiting = true;
        if (client_of(how.steam, -1) == Client::Opening || open_client(how.steam))
            while (!abandoned && SDL_GetTicks() < until && client_of(how.steam, log_from) != Client::In) SDL_Delay(200);
        waiting = false;
    }
#ifdef _WIN32
    launch.within = how.root;
    if (!through) return;
    launch.args.insert(launch.args.begin(), {"-applaunch", std::to_string(how.id)});
    launch.program = how.steam / "steam.exe", launch.workdir = how.steam, launch.through = true;
#endif
}

}  // namespace catui
