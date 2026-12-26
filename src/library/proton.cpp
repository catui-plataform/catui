#include "library/proton.hpp"

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <regex>

#include "core/json.hpp"

namespace catui {

fs::path proton_folder() { return data_dir() / "proton"; }

static fs::path real(const fs::path& p) {
    std::error_code ec;
    const fs::path out = fs::canonical(p, ec);
    return ec ? p : out;
}

// Steam folder and its libraries (libraryfolders.vdf), without duplicates.
static std::vector<fs::path> steam_roots() {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const char* place : {".local/share/Steam", ".steam/root", ".steam/steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        const fs::path p = home_dir() / place;
        if (fs::is_directory(p, ec) && std::find(out.begin(), out.end(), real(p)) == out.end()) out.push_back(real(p));
    }
    return out;
}
static std::vector<fs::path> steam_libraries() {
    std::vector<fs::path> out = steam_roots();
    static const std::regex path_line("\"path\"\\s+\"([^\"]+)\"");
    for (const fs::path& root : steam_roots()) {
        const std::string text = read_text(root / "steamapps/libraryfolders.vdf");
        for (auto it = std::sregex_iterator(text.begin(), text.end(), path_line); it != std::sregex_iterator(); ++it) {
            std::error_code ec;
            const fs::path library = (*it)[1].str();
            if (fs::is_directory(library, ec) && std::find(out.begin(), out.end(), real(library)) == out.end()) out.push_back(real(library));
        }
    }
    return out;
}

fs::path find_lossless([[maybe_unused]] const fs::path& chosen) {
#ifndef _WIN32  // Frame generation only works on Linux for now (gfx/frame_gen).
    std::error_code ec;
    if (!chosen.empty() && fs::is_regular_file(chosen, ec)) return chosen;
    for (const fs::path& library : steam_libraries())
        if (const fs::path dll = library / "steamapps/common/Lossless Scaling/Lossless.dll"; fs::is_regular_file(dll, ec)) return dll;
#endif
    return {};
}

static bool is_package(const fs::path& root) {
    std::error_code ec;
    return fs::is_regular_file(root / "proton", ec) && (fs::exists(root / "files/bin/wine", ec) || fs::exists(root / "dist/bin/wine", ec));
}

// Compares numbers by value, so "GE-Proton10-12" is newer than "GE-Proton10-4".
static bool newer(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (std::isdigit(uint8_t(a[i])) && std::isdigit(uint8_t(b[j]))) {
            size_t ei = i, ej = j;
            while (ei < a.size() && std::isdigit(uint8_t(a[ei]))) ++ei;
            while (ej < b.size() && std::isdigit(uint8_t(b[ej]))) ++ej;
            const long x = std::stol(a.substr(i, ei - i)), y = std::stol(b.substr(j, ej - j));
            if (x != y) return x > y;
            i = ei, j = ej;
        } else {
            const char x = char(std::tolower(uint8_t(a[i++]))), y = char(std::tolower(uint8_t(b[j++])));
            if (x != y) return x > y;
        }
    }
    return a.size() - i > b.size() - j;
}

std::vector<ProtonPackage> proton_packages() {
    std::vector<ProtonPackage> ours, steam;
    std::vector<fs::path> seen;
    auto look = [&](const fs::path& folder, bool mine) {
        std::error_code ec;
        for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            const fs::path root = real(it->path());
            const std::string name = it->path().filename().string();
            if (name.empty() || name[0] == '.' || !is_package(root) || std::find(seen.begin(), seen.end(), root) != seen.end()) continue;
            seen.push_back(root);
            (mine ? ours : steam).push_back({name, root, mine});
        }
    };
    look(proton_folder() / "packages", true);
    for (const fs::path& root : steam_roots()) look(root / "compatibilitytools.d", false);
    for (const fs::path& library : steam_libraries()) look(library / "steamapps/common", false);
    auto by_name = [](const ProtonPackage& a, const ProtonPackage& b) { return newer(a.name, b.name); };
    std::sort(ours.begin(), ours.end(), by_name), std::sort(steam.begin(), steam.end(), by_name);
    ours.insert(ours.end(), steam.begin(), steam.end());
    return ours;
}

fs::path proton_package(const std::vector<ProtonPackage>& found, const std::string& chosen) {
    for (const ProtonPackage& p : found)
        if (p.name == chosen) return p.root;
    return found.empty() ? fs::path() : found.front().root;
}

// Prefix name for a game, from the FNV-1a hash of its path.
static fs::path prefix_of(const fs::path& exe) {
    uint64_t h = 1469598103934665603ull;
    for (char c : exe.string()) h = (h ^ uint8_t(c)) * 1099511628211ull;
    char name[17];
    std::snprintf(name, sizeof name, "%016llx", (unsigned long long)h);
    return proton_folder() / "prefixes" / name;
}

static std::string value_of(const std::string& text, const std::string& key) {
    const std::regex pattern("\"" + key + "\"\\s*\"([^\"\\r\\n]+)\"");
    std::smatch m;
    return std::regex_search(text, m, pattern) ? m[1].str() : "";
}
// Finds the Steam manifest of the game that contains this file.
static std::pair<std::string, fs::path> steam_manifest(const fs::path& exe) {
    for (fs::path dir = exe.parent_path(); dir.has_relative_path(); dir = dir.parent_path()) {
        if (dir.filename() != "steamapps") continue;
        std::error_code ec;
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            const std::string file = it->path().filename().string();
            if (file.rfind("appmanifest_", 0) != 0 || it->path().extension() != ".acf") continue;
            const std::string text = read_text(it->path()), install = value_of(text, "installdir"), id = value_of(text, "appid");
            if (install.empty() || install == "." || install == ".." || install.find_first_of("/\\") != std::string::npos) continue;
            if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos || file != "appmanifest_" + id + ".acf") continue;
            const fs::path root = dir / "common" / install;
            if (exe.generic_string().rfind(root.generic_string() + "/", 0) == 0) return {text, root};
        }
        return {};
    }
    return {};
}

std::vector<std::pair<std::string, std::string>> steam_environment(const fs::path& exe) {
    const auto [text, root] = steam_manifest(exe);
    if (text.empty()) return {};
    const std::string id = value_of(text, "appid");
    return {{"SteamAppId", id}, {"SteamGameId", id}, {"STEAM_COMPAT_APP_ID", id}, {"STEAM_COMPAT_INSTALL_PATH", root.string()}};
}
std::string steam_title(const fs::path& exe) { return value_of(steam_manifest(exe).first, "name"); }

// Fullscreen games stop rendering when they lose focus, and ours never have it.
std::vector<std::string> windowed(const fs::path& exe) {
    std::error_code ec;
    const fs::path dir = exe.parent_path();
    if (fs::exists(dir / "UnityPlayer.dll", ec) || fs::is_directory(dir / (exe.stem().string() + "_Data"), ec)) return {"-screen-fullscreen", "0", "-popupwindow"};
    if (exe.filename().string().find("-Shipping") != std::string::npos || fs::is_directory(dir / "Engine", ec)) return {"-windowed", "-noborder"};
    return {};
}

Launch proton_launch(const fs::path& exe, const fs::path& package, std::vector<std::string> args) {
    Launch l;
    l.game = exe, l.wine = true, l.wait = 180;
    l.program = "/usr/bin/python3";
    l.workdir = exe.parent_path();
    if (args.empty()) args = windowed(exe);
    l.args = {(package / "proton").string(), "waitforexitandrun", exe.string()};
    l.args.insert(l.args.end(), args.begin(), args.end());
    const fs::path prefix = prefix_of(exe);
    std::error_code ec;
    fs::create_directories(prefix, ec);
    const auto roots = steam_roots();
    std::string disabled = std::getenv("VKD3D_DISABLE_EXTENSIONS") ? std::getenv("VKD3D_DISABLE_EXTENSIONS") : "";
    // Off-screen windows are never presented. Waiting for it made vkd3d games run at 1 or 2 fps.
    for (const char* e : {"VK_KHR_present_id", "VK_KHR_present_wait", "VK_KHR_present_id2", "VK_KHR_present_wait2"})
        if (disabled.find(e) == std::string::npos) disabled += (disabled.empty() ? "" : ",") + std::string(e);
    l.env = {{"STEAM_COMPAT_DATA_PATH", prefix.string()},
             {"WINEPREFIX", (prefix / "pfx").string()},
             {"STEAM_COMPAT_CLIENT_INSTALL_PATH", (roots.empty() ? home_dir() : roots.front()).string()},
             {"PROTON_LOG", "1"},
             {"PROTON_LOG_DIR", prefix.string()},
             {"WINEDLLOVERRIDES", "winemenubuilder.exe=d"},
             {"PROTON_ENABLE_WAYLAND", "0"},
             {"PROTON_USE_XALIA", "0"},  // GE's gamepad helper opens its own windows and grabs input.
             {"VKD3D_DISABLE_EXTENSIONS", disabled}};
    for (auto& kv : steam_environment(exe)) l.env.push_back(kv);
    return l;
}

static fs::path find_vcredist(const fs::path& exe) {
    static const char* places[] = {"Engine/Extras/Redist/en-us/vc_redist.x64.exe", "Engine/Extras/Redist/vc_redist.x64.exe", "_CommonRedist/vcredist/2022/VC_redist.x64.exe",
                                   "_CommonRedist/vcredist/2019/VC_redist.x64.exe", "redist/VC_redist.x64.exe", "redist/vcredist_x64.exe"};
    std::error_code ec;
    fs::path dir = exe.parent_path();
    for (int up = 0; up < 4 && dir.has_relative_path(); ++up, dir = dir.parent_path())
        for (const char* p : places)
            if (fs::is_regular_file(dir / p, ec)) return dir / p;
    for (const fs::path& root : steam_roots())
        if (const fs::path shared = root / "steamapps/common/Steamworks Shared/_CommonRedist/vcredist/2022/VC_redist.x64.exe"; fs::is_regular_file(shared, ec)) return shared;
    return {};
}

void prepare_prefix(const Launch& launch) {
    if (!launch.wine) return;
    fs::path prefix;
    for (const auto& [k, v] : launch.env)
        if (k == "STEAM_COMPAT_DATA_PATH") prefix = v;
    std::error_code ec;
    if (prefix.empty() || fs::exists(prefix / ".catui_vcredist_ready", ec)) return;
    if (const fs::path redist = find_vcredist(launch.game); !redist.empty()) {
        SDL_Environment* env = SDL_CreateEnvironment(true);
        for (const auto& [k, v] : launch.env) SDL_SetEnvironmentVariable(env, k.c_str(), v.c_str(), true);
        const std::string python = launch.program.string(), proton = launch.args.front(), file = redist.string();
        const char* args[] = {python.c_str(), proton.c_str(), "run", file.c_str(), "/quiet", "/norestart", nullptr};
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
        if (SDL_Process* p = SDL_CreateProcessWithProperties(props)) {
            int code = 0;
            SDL_WaitProcess(p, true, &code);
            SDL_DestroyProcess(p);
        }
        SDL_DestroyProperties(props);
        SDL_DestroyEnvironment(env);
    }
    // Some launchers check the registry entries of the installer, even if the files are there.
    const fs::path reg = prefix / "pfx/system.reg";
    if (std::string text = read_text(reg); !text.empty() && text.find("VC\\\\Runtimes\\\\x64") == std::string::npos) {
        for (const char* node : {"", "Wow6432Node\\\\"})
            text += std::string("\n[Software\\\\") + node +
                    "Microsoft\\\\VisualStudio\\\\14.0\\\\VC\\\\Runtimes\\\\x64] 1792659964\n\"Bitness\"=\"x64\"\n\"Bld\"=dword:00008686\n\"Installed\"=dword:00000001\n"
                    "\"Major\"=dword:0000000e\n\"Minor\"=dword:0000002a\n\"Rbld\"=dword:00000000\n\"Version\"=\"v14.42.34438.00\"\n";
        write_file(reg, text.data(), text.size());
    }
    write_file(prefix / ".catui_vcredist_ready", "ready", 5);
}

static const char* kReleases = "https://api.github.com/repos/GloriousEggroll/proton-ge-custom/releases?per_page=100";
static const std::string kReleaseBase = "https://github.com/GloriousEggroll/proton-ge-custom/releases/download/";
// Verifies the SHA-512 and extracts the archive with tarfile's data filter, which rejects devices
// and paths outside of the destination. Prints the error and returns 1 on failure.
static const char* kUnpack = R"(
import hashlib, os, pathlib, shutil, sys, tarfile
archive, sums, staging, destination = sys.argv[1:]
try:
    expected = open(sums).read().split()[0].lower()
    if len(expected) != 128 or any(c not in '0123456789abcdef' for c in expected): raise ValueError('bad checksum file')
    digest = hashlib.sha512()
    with open(archive, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''): digest.update(chunk)
    if digest.hexdigest() != expected: raise ValueError('checksum')
    if not hasattr(tarfile, 'data_filter'): raise ValueError('python')
    payload = pathlib.Path(staging) / 'payload'
    payload.mkdir()
    with tarfile.open(archive, 'r:gz') as package: package.extractall(payload, filter='data')
    roots = list(payload.iterdir())
    if len(roots) != 1 or not roots[0].is_dir() or roots[0].is_symlink(): raise ValueError('layout')
    for part in ('proton', 'files/bin/wine'):
        if not os.access(roots[0] / part, os.X_OK): raise ValueError('layout')
    if os.path.lexists(destination): raise ValueError('exists')
    os.rename(roots[0], destination)
except Exception as e:
    print(e); sys.exit(1)
finally:
    shutil.rmtree(staging, ignore_errors=True)
)";

ProtonStore::~ProtonStore() { cancel(); }

bool ProtonStore::run(std::vector<std::string> args) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    process_ = SDL_CreateProcess(argv.data(), true);
    if (!process_) fail(tr("falta o curl ou o python3 no sistema", "curl or python3 is missing on this system"));
    return process_;
}

void ProtonStore::fail(const std::string& why) {
    clean();
    step_ = Step::Idle, failed = true, status = why, progress = -1;
}

void ProtonStore::clean() {
    if (process_) {
        SDL_KillProcess(process_, true);
        SDL_WaitProcess(process_, true, nullptr);
        SDL_DestroyProcess(process_);
        process_ = nullptr;
    }
    std::error_code ec;
    if (!staging_.empty()) fs::remove_all(staging_, ec), staging_.clear();
}

void ProtonStore::cancel() {
    if (step_ == Step::Unpack) return;  // Let the extraction finish, it only takes a few seconds.
    clean();
    step_ = Step::Idle, status.clear(), progress = -1;
}

void ProtonStore::refresh() {
    if (busy()) return;
    std::error_code ec;
    staging_ = proton_folder() / ".list";
    fs::create_directories(staging_, ec);
    failed = false, status = tr("procurando as versões...", "looking for versions..."), progress = -1;
    if (run({"curl", "-fsSL", "--max-time", "30", "-A", "CATui", "-H", "Accept: application/vnd.github+json", "-o", (staging_ / "list.json").string(), kReleases}))
        step_ = Step::List;
}

void ProtonStore::install(const Release& r) {
    if (busy()) return;
    std::error_code ec;
    if (r.name.rfind("GE-Proton", 0) != 0 || r.name.find_first_of("/\\") != std::string::npos || r.url.rfind(kReleaseBase + r.name + "/", 0) != 0 ||
        r.checksum.rfind(kReleaseBase + r.name + "/", 0) != 0)
        return fail("?");
    if (fs::exists(proton_folder() / "packages" / r.name, ec)) return fail(tr("essa versão já está instalada", "that version is already installed"));
    release_ = r;
    staging_ = proton_folder() / "packages" / (".download-" + std::to_string(SDL_GetTicksNS()));
    fs::create_directories(staging_, ec);
    failed = false, status = tr("baixando ", "downloading ") + r.name + "...", progress = 0;
    if (run({"curl", "-fsSL", "--max-time", "30", "-A", "CATui", "-o", (staging_ / "sum").string(), r.checksum})) step_ = Step::Checksum;
}

void ProtonStore::update() {
    if (!process_) return;
    if (step_ == Step::Package && release_.size > 0) {
        std::error_code ec;
        const auto got = fs::file_size(staging_ / "package.tar.gz", ec);
        if (!ec) progress = std::min(1.f, float(double(got) / double(release_.size)));
    }
    int code = 0;
    if (!SDL_WaitProcess(process_, false, &code)) return;
    size_t size = 0;
    void* said = SDL_ReadProcess(process_, &size, nullptr);
    const std::string output = said ? std::string(static_cast<char*>(said), size) : "";
    SDL_free(said);
    SDL_DestroyProcess(process_);
    process_ = nullptr;
    if (code != 0) {
        if (step_ == Step::Unpack) return fail(output.find("checksum") != std::string::npos ? tr("o arquivo baixado veio errado: tente de novo", "the download came wrong: try again")
                                                                                         : tr("não deu pra abrir o pacote", "could not open the package"));
        return fail(tr("sem conexão com o GitHub (ou limite de pedidos): tente mais tarde", "no connection to GitHub (or too many requests): try later"));
    }
    switch (step_) {
        case Step::List: {
            releases.clear();
            try {
                const Json all = Json::parse(read_text(staging_ / "list.json"));
                if (all.is_array())
                    for (const Json& r : all.arr()) {
                        const std::string tag = r["tag_name"].str_or("");
                        if (r["draft"].as_bool() || r["prerelease"].as_bool() || tag.rfind("GE-Proton", 0) != 0 || tag.find_first_of("/\\") != std::string::npos) continue;
                        Release one{tag, "", "", 0};
                        // Older releases don't have the architecture in the file name. Skip the ARM
                        // ones.
                        for (const Json& a : r["assets"].arr())
                            if (const std::string name = a["name"].str_or(""); name == tag + ".tar.gz" || name == tag + "-x86_64.tar.gz")
                                one.url = a["browser_download_url"].str_or(""), one.size = a["size"].as_int();
                        const std::string sum = one.url.empty() ? "" : one.url.substr(one.url.rfind('/') + 1, one.url.size() - one.url.rfind('/') - 8) + ".sha512sum";
                        for (const Json& a : r["assets"].arr())
                            if (a["name"].str_or("") == sum) one.checksum = a["browser_download_url"].str_or("");
                        if (one.url.rfind(kReleaseBase + tag + "/", 0) == 0 && one.checksum.rfind(kReleaseBase + tag + "/", 0) == 0) releases.push_back(one);
                    }
            } catch (const std::exception&) {
            }
            clean();
            step_ = Step::Idle, progress = -1;
            status = releases.empty() ? tr("nenhuma versão encontrada", "no version found") : "";
            failed = releases.empty();
            break;
        }
        case Step::Checksum:
            if (run({"curl", "-fsSL", "-A", "CATui", "-o", (staging_ / "package.tar.gz").string(), release_.url})) step_ = Step::Package;
            break;
        case Step::Package:
            status = tr("conferindo e abrindo ", "checking and opening ") + release_.name + "...", progress = -1;
            if (run({"python3", "-c", kUnpack, (staging_ / "package.tar.gz").string(), (staging_ / "sum").string(), staging_.string(),
                     (proton_folder() / "packages" / release_.name).string()}))
                step_ = Step::Unpack;
            break;
        case Step::Unpack:
            staging_.clear();
            step_ = Step::Idle, status.clear(), progress = -1, installed = release_.name;
            break;
        case Step::Idle: break;
    }
}

}  // namespace catui
