#include "library/store.hpp"

#include "core/json.hpp"
#include "library/media.hpp"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <utility>

namespace catui {

namespace {

// Platform name used in the catalog. Empty if the store has nothing for this platform.
#if defined(__linux__) && !defined(__ANDROID__) && (defined(__x86_64__) || defined(_M_X64))
constexpr const char* kPlatform = "linux";
#elif defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
constexpr const char* kPlatform = "windows";
#elif defined(__ANDROID__) && (defined(__arm__) || defined(__aarch64__))
constexpr const char* kPlatform = "android";
#else
constexpr const char* kPlatform = "";
#endif
#if defined(__aarch64__)
constexpr const char* kArchitecture = "arm64";
#elif defined(__arm__)
constexpr const char* kArchitecture = "arm32";
#else
constexpr const char* kArchitecture = "x86_64";
#endif

// Only download files hosted next to the catalog.
std::string repository() {
    const std::string catalog = kStoreCatalog;
    return catalog.substr(0, catalog.rfind('/') + 1);
}

bool plain_id(const std::string& s) {
    return !s.empty() && s.size() < 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}
bool plain_name(const std::string& s) {
    return !s.empty() && s.size() < 128 && s.find_first_of("/\\:") == std::string::npos && s != "." && s != "..";
}
bool plain_path(const std::string& s) {
    if (s.empty() || s.size() > 256 || s.front() == '/' || s.find_first_of("\\:") != std::string::npos) return false;
    for (size_t at = 0; at <= s.size();) {
        const size_t end = std::min(s.find('/', at), s.size());
        if (s.compare(at, end - at, "..") == 0 && end - at == 2) return false;
        at = end + 1;
    }
    return true;
}
bool hex64(const std::string& s) { return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }

bool has(const Json& list, const char* word) {
    if (!list.is_array()) return false;
    return std::any_of(list.arr().begin(), list.arr().end(), [&](const Json& j) { return j.str_or("") == word; });
}

fs::path store_dir() { return data_dir() / "store"; }

// Rejects symlinks and paths that would escape the destination. The old version is only replaced once
// everything has been extracted.
const char* kPlace = R"(
import hashlib, os, pathlib, shutil, stat, sys, zipfile
package, expected, kind, destination, entry, staging = sys.argv[1:]
try:
    digest = hashlib.sha256()
    with open(package, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''): digest.update(chunk)
    if digest.hexdigest() != expected: sys.exit(3)
    destination = pathlib.Path(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    if kind == 'file':
        os.chmod(package, 0o755)
        os.replace(package, destination)
    else:
        payload = pathlib.Path(staging) / 'payload'
        payload.mkdir()
        with zipfile.ZipFile(package) as z:
            for info in z.infolist():
                name, mode = info.filename, info.external_attr >> 16
                parts = pathlib.PurePosixPath(name).parts
                if name.startswith('/') or '\\' in name or ':' in name or '..' in parts or stat.S_ISLNK(mode): raise ValueError('layout')
                target = payload / name
                if info.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as source, open(target, 'wb') as out: shutil.copyfileobj(source, out)
                if mode & 0o111: os.chmod(target, 0o755)
        program = payload / entry
        if not program.is_file(): raise ValueError('entry')
        os.chmod(program, 0o755)
        old = destination.with_name(destination.name + '.old')
        shutil.rmtree(old, ignore_errors=True)
        if destination.exists(): os.rename(destination, old)
        os.rename(payload, destination)
        shutil.rmtree(old, ignore_errors=True)
except SystemExit:
    raise
except Exception as e:
    print(e); sys.exit(1)
finally:
    shutil.rmtree(staging, ignore_errors=True)
)";

// There is no Python on Android.
[[maybe_unused]] const char* const kPlaceFile = R"sh(
trap 'rm -rf "$4"' EXIT
[ "$(sha256sum "$1" | cut -d ' ' -f 1)" = "$2" ] || exit 3
mkdir -p "$(dirname "$3")" && chmod 700 "$1" && mv -f "$1" "$3"
)sh";
[[maybe_unused]] const char* const kPlaceZip = R"sh(
zip=$1 sha=$2 to=$3 entry=$4 staging=$5
trap 'rm -rf "$staging"' EXIT
[ "$(sha256sum "$zip" | cut -d ' ' -f 1)" = "$sha" ] || exit 3
mkdir -p "$staging/payload" "$(dirname "$to")" && unzip -oq "$zip" -d "$staging/payload" </dev/null || exit 1
[ -f "$staging/payload/$entry" ] && [ -z "$(find "$staging/payload" -type l)" ] || exit 1
chmod -R u+rwX "$staging/payload" && chmod 700 "$staging/payload/$entry"
rm -rf "$to.old"
[ ! -e "$to" ] || mv "$to" "$to.old"
mv "$staging/payload" "$to" && rm -rf "$to.old"
)sh";

}  // namespace

std::vector<std::string> download_command(const std::string& url, const fs::path& to, [[maybe_unused]] bool small) {
#ifndef _WIN32  // Android and many distributions don't come with the curl program.
    return {beside(kMediaProgram).string(), kMediaFile, url, to.string()};
#else
    std::vector<std::string> args{"curl", "-fsSL", "-A", "CATui", "-o", to.string(), url};
    if (small) args.insert(args.end(), {"--max-time", "30"});
    return args;
#endif
}

std::vector<std::string> headers_command(const std::string& url, const fs::path& to) {
#ifndef _WIN32
    return {beside(kMediaProgram).string(), kMediaHeaders, url, to.string()};
#else
    return {"curl", "-fsSI", "-A", "CATui", "--max-time", "30", "-o", to.string(), url};
#endif
}

std::vector<std::string> place_package(const fs::path& package, const std::string& sha256, bool file, const fs::path& to, const std::string& entry, const fs::path& staging) {
#ifdef __ANDROID__
    if (file) return {"/system/bin/sh", "-c", kPlaceFile, "sh", package.string(), sha256, to.string(), staging.string()};
    return {"/system/bin/sh", "-c", kPlaceZip, "sh", package.string(), sha256, to.string(), entry, staging.string()};
#endif
    return {"python3", "-c", kPlace, package.string(), sha256, file ? "file" : "zip", to.string(), entry, staging.string()};
}

Store::~Store() { queue_.clear(), cancel(); }

void Store::read_catalog(const fs::path& file) {
    const std::string text = read_text(file);
    if (text.empty()) return;
    std::vector<StoreItem> found;
    try {
        const Json all = Json::parse(text);
        if (all["schemaVersion"].as_int() != 2) return;
        const std::string from = repository();
        for (const Json& j : all["items"].arr()) {
            if (!*kPlatform || j["platform"].str_or("") != kPlatform || j["architecture"].str_or("") != kArchitecture) continue;
            if (!has(j["platforms"], kPlatform) || !has(j["architectures"], kArchitecture)) continue;
            StoreItem it;
            const std::string category = j["category"].str_or(""), type = j["packageType"].str_or("");
            if (category == "cores" && j["runtime"].str_or("") == "libretro" && (type == "so" || type == "dll")) it.kind = StoreItem::Core;
// TODO: Standalone emulators store their data in different places on Windows.
#ifndef _WIN32
            else if (category == "seamless" && j["runtime"].str_or("") == "seamless" && type == "archive") it.kind = StoreItem::Seamless;
#endif
            else if (category == "tools" && j["runtime"].str_or("") == "tool" && type == "archive") it.kind = StoreItem::Tool;
            else continue;
            it.category = category, it.id = j["id"].str_or("");
            it.title = j["title"].str_or(it.id), it.author = j["author"].str_or(""), it.system = j["system"].str_or("");
            it.description = j["description"].str_or(""), it.version = j["version"].str_or("");
            it.sha256 = j["sha256"].str_or(""), it.url = j["downloadUrl"].str_or("");
            it.file = it.kind == StoreItem::Core ? j["entryFilename"].str_or("") : j["filename"].str_or("");
            it.entry = j["entryFilename"].str_or("");
            it.size = j["sizeBytes"].as_int();
            it.achievements = j["retroachievements"]["supported"].as_bool();
            for (const Json& e : j["extensions"].arr()) it.extensions.push_back(e.str_or(""));
            const std::string suffix = core_suffix(), core = it.kind == StoreItem::Core ? j["coreId"].str_or("") : "";
            // Settings identify cores by file name, so it has to match the core id.
            if (it.kind == StoreItem::Core && (it.file.size() <= suffix.size() || it.file.compare(it.file.size() - suffix.size(), suffix.size(), suffix) != 0 ||
                                               it.file.substr(0, it.file.size() - suffix.size()) != core))
                continue;
            if (!plain_id(it.id) || !plain_name(it.file) || !plain_path(it.entry) || !hex64(it.sha256) || it.url.rfind(from, 0) != 0 || it.size <= 0) continue;
            it.mark = it.id;
            if (const size_t at = it.mark.rfind("_standalone"); at != std::string::npos && at + 11 == it.mark.size()) it.mark.erase(at);
            found.push_back(std::move(it));
        }
    } catch (const std::exception&) {
        return;
    }
    items = std::move(found), read = true;
}

bool Store::run(const std::vector<std::string>& args) {
    if (!job_.start(args)) fail(tr("falta o curl ou o python3 no sistema", "curl or python3 is missing on this system"));
    return job_.busy();
}

void Store::fail(const std::string& why) {
    clean();
    if (step_ == Step::List) wanted.clear();
    step_ = Step::Idle, failed = true, status = trouble = why, progress = -1;
    next();
}

void Store::clean() {
    job_.stop();
    std::error_code ec;
    if (!staging_.empty()) fs::remove_all(staging_, ec), staging_.clear();
}

void Store::cancel() {
    // Let the extraction finish, it only takes a few seconds.
    if (step_ == Step::Place) return;
    clean();
    step_ = Step::Idle, status.clear(), progress = -1, wanted.clear();
    next();
}

void Store::next() {
    if (busy() || queue_.empty()) return;
    const StoreItem first = queue_.front();
    queue_.erase(queue_.begin());
    install(first);
}

void Store::dequeue(const std::string& id) {
    std::erase_if(queue_, [&](const StoreItem& it) { return it.id == id; });
}

bool Store::move_in_queue(const std::string& id, int way) {
    const auto at = std::find_if(queue_.begin(), queue_.end(), [&](const StoreItem& it) { return it.id == id; });
    if (at == queue_.end()) return false;
    const auto to = at + way;
    if (to < queue_.begin() || to >= queue_.end()) return false;
    std::iter_swap(at, to);
    return true;
}

bool Store::queued(const std::string& id) const {
    return std::any_of(queue_.begin(), queue_.end(), [&](const StoreItem& it) { return it.id == id; });
}

void Store::load() {
    if (!read) read_catalog(store_dir() / "catalog.json");
}

void Store::refresh() {
    load();
    if (busy()) return;
    if (!*kPlatform) return wanted.clear(), failed = true, void(status = tr("a loja ainda não tem nada pra este sistema", "the store has nothing for this system yet"));
    std::error_code ec;
    staging_ = store_dir() / ".list";
    fs::create_directories(staging_, ec);
    failed = false, status = tr("abrindo a loja...", "opening the store..."), progress = -1;
    if (run(download_command(kStoreCatalog, staging_ / "catalog.json", true))) step_ = Step::List;
}

void Store::install(const StoreItem& it) {
    if (it.id == bringing() || queued(it.id)) return;
    if (busy() && !listing()) return queue_.push_back(it);
    // Installing takes priority over refreshing the catalog.
    if (listing()) clean(), step_ = Step::Idle;
    std::error_code ec;
    item_ = it, updating_ = on_disk(it);
    staging_ = store_dir() / (".download-" + std::to_string(SDL_GetTicksNS()));
    fs::create_directories(staging_, ec);
    failed = false, status = tr("baixando ", "downloading ") + it.title + "...", progress = 0;
    received = 0, speed = peak = 0, sampled_at_ = SDL_GetTicksNS(), sampled_bytes_ = 0;
    if (run(download_command(it.url, staging_ / "package"))) step_ = Step::Package;
}

void Store::update() {
    if (!job_.busy()) {
        if (wanted.empty() || busy()) return;
        load();
        const StoreItem* w = find(wanted);
        if (!w) {
            refresh();
            if (!busy()) wanted.clear();
            return;
        }
        const StoreItem item = *w;
        return wanted.clear(), install(item);
    }
    if (step_ == Step::Package && item_.size > 0) {
        std::error_code ec;
        const auto got = fs::file_size(staging_ / "package", ec);
        if (!ec) progress = std::min(1.f, float(double(got) / double(item_.size))), received = int64_t(got);
        if (const uint64_t now = SDL_GetTicksNS(); now - sampled_at_ >= 250'000'000) {
            const float rate = float(double(received - sampled_bytes_) / (double(now - sampled_at_) / 1e9));
            speed = sampled_bytes_ == 0 ? rate : speed * 0.55f + rate * 0.45f, peak = std::max(peak, speed);
            sampled_at_ = now, sampled_bytes_ = received;
        }
    }
    int code = 0;
    if (!job_.ended(code)) return;
    if (code != 0) {
        // We are offline, keep the cached catalog.
        if (step_ == Step::List && read) {
            if (!std::exchange(wanted, "").empty()) trouble = tr("sem conexão com a loja: tente mais tarde", "no connection to the store: try later");
            return clean(), void(step_ = Step::Idle), void(status.clear());
        }
        if (step_ == Step::Place) {
            // Already deleted by the script.
            staging_.clear();
            return fail(code == 3 ? tr("o arquivo baixado veio errado: tente de novo", "the download came wrong: try again")
                                  : tr("não deu pra instalar", "could not install"));
        }
        return fail(tr("sem conexão com a loja: tente mais tarde", "no connection to the store: try later"));
    }
    switch (step_) {
        case Step::List: {
            std::error_code ec;
            fs::rename(staging_ / "catalog.json", store_dir() / "catalog.json", ec);
            const bool had = read;
            read = false;
            read_catalog(store_dir() / "catalog.json");
            if (!read) read = had;
            clean();
            step_ = Step::Idle, progress = -1;
            failed = !read, status = read ? "" : tr("a loja não respondeu direito", "the store gave a wrong answer");
            // Otherwise update() installs it.
            if (!wanted.empty() && !find(wanted)) wanted.clear(), trouble = tr("a loja ainda não tem isso", "the store doesn't have it yet");
            break;
        }
        case Step::Package: {
            const bool core = item_.kind == StoreItem::Core;
            const fs::path to = core ? data_dir() / "cores" / item_.file : item_.kind == StoreItem::Tool ? tool_folder(item_.id) : seamless_folder(item_.id);
            status = tr("conferindo e instalando ", "checking and installing ") + item_.title + "...", progress = -1;
            if (run(place_package(staging_ / "package", item_.sha256, core, to, item_.entry, staging_))) step_ = Step::Place;
            break;
        }
        case Step::Place:
            // Already deleted by the script.
            staging_.clear();
            remember(item_, true);
            step_ = Step::Idle, status.clear(), progress = -1, installed = item_, updated = updating_;
            next();
            break;
        case Step::Idle: break;
    }
}

bool Store::remove(const StoreItem& it) {
    if (bringing() == it.id) return false;
    dequeue(it.id);
    std::error_code ec;
    if (it.kind == StoreItem::Core) fs::remove(data_dir() / "cores" / it.file, ec);
    else fs::remove_all(it.kind == StoreItem::Tool ? tool_folder(it.id) : seamless_folder(it.id), ec);
    remember(it, false);
    return !ec;
}

std::string Store::installed_version(const std::string& id) const {
    if (!versions_read_) {
        auto& self = const_cast<Store&>(*this);
        self.versions_read_ = true;
        try {
            const Json all = Json::parse(read_text(store_dir() / "installed.json"));
            if (all.is_object())
                for (const auto& [key, v] : all.obj()) self.versions_[key] = v["sha256"].str_or(""), self.cleared_[key] = v["cleared"].as_bool();
        } catch (const std::exception&) {
        }
    }
    const auto at = versions_.find(id);
    return at == versions_.end() ? "" : at->second;
}

bool Store::included([[maybe_unused]] const StoreItem& it) {
#ifdef __ANDROID__
    std::error_code ec;
    return it.kind == StoreItem::Core && fs::is_regular_file(self_path().parent_path() / ("lib" + it.file), ec);
#else
    return false;
#endif
}

bool Store::on_disk(const StoreItem& it) const {
    std::error_code ec;
    if (it.kind == StoreItem::Core) return included(it) || fs::is_regular_file(data_dir() / "cores" / it.file, ec);
    return fs::is_regular_file((it.kind == StoreItem::Tool ? tool_folder(it.id) : seamless_folder(it.id)) / it.entry, ec);
}

const StoreItem* Store::find(const std::string& id) const {
    const auto it = std::find_if(items.begin(), items.end(), [&](const StoreItem& i) { return i.id == id; });
    return it == items.end() ? nullptr : &*it;
}

fs::path seamless_folder(const std::string& id) { return store_dir() / "seamless" / id; }
fs::path tool_folder(const std::string& id) { return store_dir() / "tools" / id; }

fs::path tool_program(const std::string& id) {
    const std::string entry = installed_entry(id);
    std::error_code ec;
    return !entry.empty() && fs::is_regular_file(tool_folder(id) / entry, ec) ? tool_folder(id) / entry : fs::path();
}

std::string installed_entry(const std::string& id) {
    try {
        const Json all = Json::parse(read_text(store_dir() / "installed.json"));
        if (all.is_object() && all.has(id)) return all[id]["entry"].str_or("");
    } catch (const std::exception&) {
    }
    return "";
}

void Store::remember(const StoreItem& it, bool kept) {
    // Make sure installed.json has been read.
    installed_version(it.id);
    Json all = Json::object();
    try {
        if (Json old = Json::parse(read_text(store_dir() / "installed.json")); old.is_object()) all = old;
    } catch (const std::exception&) {
    }
    if (kept) {
        Json one = Json::object();
        one["sha256"] = it.sha256, one["version"] = it.version, one["kind"] = it.kind == StoreItem::Core ? "core" : it.kind == StoreItem::Tool ? "tool" : "seamless";
        if (it.kind != StoreItem::Core) one["entry"] = it.entry;
        all[it.id] = one, versions_[it.id] = it.sha256, cleared_.erase(it.id);
    } else {
        all.obj().erase(it.id), versions_.erase(it.id), cleared_.erase(it.id);
    }
    const std::string text = all.dump(2);
    write_file(store_dir() / "installed.json", text.data(), text.size());
}

bool Store::cleared(const std::string& id) const {
    // Make sure installed.json has been read.
    installed_version(id);
    const auto at = cleared_.find(id);
    return at != cleared_.end() && at->second;
}

void Store::clear_history() {
    Json all = Json::object();
    try {
        if (Json old = Json::parse(read_text(store_dir() / "installed.json")); old.is_object()) all = old;
    } catch (const std::exception&) {
    }
    if (!all.is_object()) return;
    for (auto& [key, v] : all.obj())
        if (v.is_object()) v["cleared"] = true, cleared_[key] = true;
    const std::string text = all.dump(2);
    write_file(store_dir() / "installed.json", text.data(), text.size());
}

}  // namespace catui
