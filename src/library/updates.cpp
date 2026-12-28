#include "library/updates.hpp"

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <array>
#include <charconv>

#include "core/json.hpp"
#include "library/media.hpp"
#include "library/store.hpp"

namespace catui {

namespace {

// Platform name used in release packages, e.g. CATui-1.1.0-windows.zip
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
constexpr const char* kPackage = "windows";
#elif defined(__linux__) && !defined(__ANDROID__) && defined(__x86_64__)
constexpr const char* kPackage = "linux";
#else
constexpr const char* kPackage = "";
#endif

using Version = std::array<int, 3>;
std::optional<Version> version_of(const std::string& text) {
    Version v{};
    const char *at = text.data(), *end = at + text.size();
    for (size_t i = 0; i < v.size(); ++i) {
        const auto [next, error] = std::from_chars(at, end, v[i]);
        if (error != std::errc() || v[i] < 0) return std::nullopt;
        if (i + 1 == v.size()) return next == end ? std::optional(v) : std::nullopt;
        if (next == end || *next != '.') return std::nullopt;
        at = next + 1;
    }
    return std::nullopt;
}
bool newer_than(const std::string& a, const std::string& b) {
    const auto x = version_of(a), y = version_of(b);
    return x && y && *x > *y;
}

fs::path folder() { return data_dir() / "update"; }
// Use the pid, another window may be downloading too.
fs::path staging() { return folder() / (".download-" + std::to_string(process_id())); }
fs::path opened() { return folder() / "new"; }
fs::path marker() { return folder() / "ready.json"; }
fs::path failure() { return folder() / "failed"; }
fs::path home() { return self_path().parent_path(); }
std::string program_inside() { return "CATui/" + self_path().filename().string(); }

// Source builds read their assets from the source tree. We don't want to touch those.
bool from_package() {
    std::error_code ec;
    if (!*kPackage || !fs::is_directory(home() / "assets", ec)) return false;
#ifdef _WIN32
    return fs::is_directory(home() / "python", ec);
#else
    return true;
#endif
}

}  // namespace

void Updates::load() {
    std::error_code ec;
    Json kept;
    try {
        kept = Json::parse(read_text(marker()));
    } catch (const std::exception&) {
    }
    const std::string version = std::as_const(kept)["version"].str_or("");
    if (newer_than(version, CATUI_VERSION) && fs::is_regular_file(opened() / program_inside(), ec)) {
        newer = Release{version, std::as_const(kept)["page"].str_or(kReleasePages), "", "", 0};
        ready = true, news = version;
        if (fs::remove(failure(), ec)) said = tr("não deu pra trocar os arquivos do catui: tente de novo", "the files of catui could not be changed: try again");
        return;
    }
    if (version == CATUI_VERSION) arrived = version;
    fs::remove(marker(), ec), fs::remove(failure(), ec);
    stale_ = fs::exists(opened(), ec);
}

void Updates::run(Step step, const std::vector<std::string>& args) {
    if (job_.start(args)) step_ = step;
    else fail(tr("falta o curl ou o python3 no sistema", "curl or python3 is missing on this system"));
}

void Updates::fail(const std::string& why) {
    // Don't bother the user if a background check fails.
    const bool told = asked_ || step_ != Step::Look;
    cancel();
    if (told) said = why;
}

void Updates::cancel() {
    // Let the extraction finish, it only takes a few seconds.
    if (placing()) return;
    job_.stop();
    step_ = Step::Idle, asked_ = false, progress = 0;
    std::error_code ec;
    fs::remove_all(staging(), ec);
}

void Updates::look(bool asked) {
    if (step_ == Step::Look) return void(asked_ |= asked);
    if (coming()) return;
    cancel();
    std::error_code ec;
    fs::create_directories(staging(), ec);
    asked_ = asked;
    run(Step::Look, download_command(kReleases, staging() / "releases.json", true));
}

void Updates::peek() {
    if (step_ != Step::Idle) return;
    std::error_code ec;
    fs::create_directories(staging(), ec);
    if (job_.start(headers_command(kLatestRelease, staging() / "latest"))) step_ = Step::Peek;
}

void Updates::read_releases(const std::string& text) {
    // Releases are sorted by date, so look for the highest version.
    Release found;
    try {
        const Json all = Json::parse(text);
        for (const Json& r : all.arr()) {
            const std::string tag = r["tag_name"].str_or("");
            if (tag.empty() || tag.front() != 'v' || !version_of(tag.substr(1)) || r["draft"].as_bool() || r["prerelease"].as_bool()) continue;
            if (!found.version.empty() && !newer_than(tag.substr(1), found.version)) continue;
            found = Release{tag.substr(1), kReleasePages + ("tag/" + tag), "", "", 0};
            const std::string name = "CATui-" + found.version + "-" + kPackage, from = kReleasePages + ("download/" + tag + "/");
            if (from_package() && r["assets"].is_array())
                // Prefer the signed package if both exist.
                for (const std::string& file : {name + "-unsigned.zip", name + ".zip"})
                    for (const Json& a : r["assets"].arr()) {
                        const std::string sum = a["digest"].str_or("");
                        if (a["name"].str_or("") != file || a["browser_download_url"].str_or("") != from + file || sum.size() != 7 + 64 || sum.rfind("sha256:", 0) != 0) continue;
                        found.url = from + file, found.sha256 = sum.substr(7), found.size = a["size"].as_int();
                    }
        }
    } catch (const std::exception&) {
        return fail(tr("o github não respondeu direito: tente mais tarde", "github gave a wrong answer: try later"));
    }
    const bool asked = asked_;
    cancel();
    if (!newer_than(found.version, CATUI_VERSION)) {
        if (asked) said = tr("você já tem a versão mais nova", "you have the newest version already");
        return;
    }
    // Already known, but the package may have been uploaded after our last check.
    if (newer && !newer_than(found.version, newer->version)) {
        if (!ready) newer = found;
        return;
    }
    newer = found, ready = false;
    // No need for a notification if the user is already on the updates page.
    if (!asked) news = found.version;
}

void Updates::bring() {
    if (!newer || newer->url.empty() || ready || coming()) return;
    cancel();
    std::error_code ec;
    // Check for write access before downloading anything.
    const fs::path probe = home() / ".catui-new";
    fs::create_directories(probe, ec);
    if (ec) return void(said = tr("o catui não pode escrever na pasta onde ele está", "catui cannot write in the folder it is in"));
    fs::remove_all(probe, ec);
    fs::create_directories(staging(), ec);
    run(Step::Package, download_command(newer->url, staging() / "package"));
}

void Updates::update() {
    if (step_ == Step::Idle && stale_) {
        // The installer may still be running from that folder, so give it some time to exit.
        stale_ = false;
        run(Step::Clean, {"python3", "-I", "-c", "import shutil, sys, time; time.sleep(5); shutil.rmtree(sys.argv[1], ignore_errors=True)", opened().string()});
    }
    if (!job_.busy()) return;
    if (step_ == Step::Package && newer->size > 0) {
        std::error_code ec;
        const auto got = fs::file_size(staging() / "package", ec);
        if (!ec) progress = std::min(1.f, float(double(got) / double(newer->size)));
    }
    int code = 0;
    if (!job_.ended(code)) return;
    switch (step_) {
        case Step::Peek: {
            const std::string text = code == 0 ? read_text(staging() / "latest") : "", page = "/releases/tag/v";
            cancel();
            const size_t at = text.find(page);
            if (at == std::string::npos) return;
            const size_t from = at + page.size();
            if (newer_than(text.substr(from, text.find_first_of("\r\n", from) - from), newer ? newer->version : CATUI_VERSION)) look(false);
            return;
        }
        case Step::Look:
            // Most likely the API rate limit.
            if (code == 22 || code == int(Fetched::Refused)) return fail(tr("o github recusou o pedido: tente mais tarde", "github refused the request: try later"));
            if (code != 0) return fail(tr("sem conexão com o github: tente mais tarde", "no connection to github: try later"));
            return read_releases(read_text(staging() / "releases.json"));
        case Step::Package: {
            if (code != 0) return fail(tr("o download parou: tente de novo", "the download stopped: try again"));
            progress = 1;
            std::error_code ec;
            fs::remove(marker(), ec);
            return run(Step::Place, place_package(staging() / "package", newer->sha256, false, opened(), program_inside(), staging()));
        }
        case Step::Place: {
            step_ = Step::Idle;
            if (code != 0) return fail(code == 3 ? tr("o arquivo baixado veio errado: tente de novo", "the download came wrong: try again") : tr("não deu pra abrir o pacote", "could not open the package"));
#ifdef _WIN32
            return keep();
#else
            // Releases need a recent glibc, which the system of a source build may not have.
            return run(Step::Try, {"/bin/sh", "-c", "exec \"$0\" help 2>/dev/null", (opened() / program_inside()).string()});
#endif
        }
        case Step::Try: step_ = Step::Idle; return code == kHelpExit ? keep() : refuse();
        case Step::Clean:
        case Step::Idle: step_ = Step::Idle; return;
    }
}

void Updates::keep() {
    Json kept = Json::object();
    kept["version"] = newer->version, kept["page"] = newer->page;
    const std::string text = kept.dump(2);
    if (!write_file(marker(), text.data(), text.size())) return fail(tr("não deu pra guardar o download", "the download could not be kept"));
    ready = true, news = newer->version;
}

void Updates::refuse() {
    // The page offers the release on GitHub when there is no package.
    newer->url.clear(), newer->size = 0, stale_ = true;
    fail(tr("a versão nova não roda neste sistema", "the new version does not run on this system"));
}

bool Updates::restart() {
    const std::string program = (opened() / program_inside()).string(), into = home().string(), me = std::to_string(process_id());
    const char* args[] = {program.c_str(), "update-into", into.c_str(), me.c_str(), nullptr};
    SDL_Process* process = ready ? SDL_CreateProcess(args, false) : nullptr;
    if (!process) {
        newer.reset(), ready = false;
        return said = tr("a versão nova não abriu: procure de novo", "the new version did not open: look for it again"), false;
    }
    // This only frees the handle, the process keeps running.
    SDL_DestroyProcess(process);
    return true;
}

// Antivirus software may keep new files locked for a moment, so retry.
static bool move(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    for (int i = 0; i < 20; ++i) {
        if (i) SDL_Delay(250);
        fs::rename(from, to, ec);
        if (!ec) return true;
    }
    log("%s: %s", from.string().c_str(), ec.message().c_str());
    return false;
}

// Copy everything next to the old files first, then swap each entry with a rename. This keeps the
// window where the install is incomplete short, and lets us roll back if a rename fails.
// Files that are not part of the package are left alone.
static bool swap_in(const fs::path& from, const fs::path& into) {
    const fs::path coming = into / ".catui-new", old = into / ".catui-old";
    std::error_code ec, gone;
    fs::remove_all(coming, ec), fs::remove_all(old, ec);
    fs::create_directories(old, ec);
    if (!ec) fs::copy(from, coming, fs::copy_options::recursive, ec);
    std::vector<fs::path> names, placed;
    if (!ec)
        for (const fs::directory_entry& e : fs::directory_iterator(coming, ec)) names.push_back(e.path().filename());
    bool good = !ec && !names.empty();
    if (!good) log("%s: %s", into.string().c_str(), ec.message().c_str());
    for (const fs::path& name : names) {
        if (!good) break;
        good = !fs::exists(into / name, gone) || move(into / name, old / name);
        if (good && (good = move(coming / name, into / name))) placed.push_back(name);
    }
    bool whole = true;
    if (!good) {
        for (const fs::path& name : placed) whole &= move(into / name, coming / name);
        for (const fs::path& name : names)
            if (fs::exists(old / name, gone)) whole &= move(old / name, into / name);
    }
    fs::remove_all(coming, ec);
    // If the rollback failed, this is the only copy left of the old version.
    if (whole) fs::remove_all(old, ec);
    return good;
}

int update_into(const fs::path& into, int process) {
    const bool good = wait_for_end(process) && swap_in(home(), into);
    // The old version will report this when it starts.
    if (!good) write_file(failure(), "", 0);
    const std::string program = (into / self_path().filename()).string();
    const char* args[] = {program.c_str(), nullptr};
    if (SDL_Process* p = SDL_CreateProcess(args, false)) SDL_DestroyProcess(p);
    else log("%s: %s", program.c_str(), SDL_GetError());
    return !good;
}

}  // namespace catui
