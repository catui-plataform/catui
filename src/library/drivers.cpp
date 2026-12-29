#include "library/drivers.hpp"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <fstream>
#include <utility>

#include "core/json.hpp"
#include "core/platform.hpp"
#include "library/emulators.hpp"
#include "library/store.hpp"

namespace catui {
namespace {

// The same ones the app of Eden offers.
constexpr struct {
    const char *name, *repository;
    int first, last;  // GPU models it is made for
} kSources[] = {
    {"mr. purple", "MrPurple666/purple-turnip", 600, 799},
    {"whitebelyash", "whitebelyash/AdrenoToolsDrivers", 600, 899},
    {"kimchi", "K11MCH1/AdrenoToolsDrivers", 600, 899},
    {"weab-chan", "Weab-chan/freedreno_turnip-CI", 600, 799},
    {"gamehub", "eden-emulator/GameHub-8Elite-Drivers", 800, 899},
};

fs::path folder() { return core_home(*core_files("eden")) / "gpu_drivers"; }
fs::path package() { return folder() / ".package"; }
fs::path list() { return folder() / ".list"; }

int model() {
    static const int number = [] {
        // Files of the kernel say they are 4096 bytes or empty, so read_text doesn't work.
        std::string text;  // "Adreno640v2"
        std::getline(std::ifstream("/sys/class/kgsl/kgsl-3d0/gpu_model"), text);
        const size_t at = text.find_first_of("0123456789");
        return at == std::string::npos ? 0 : std::atoi(text.c_str() + at);
    }();
    return number;
}

// The folder is only replaced once everything was extracted.
constexpr const char* kPlace = R"sh(
zip=$1 sha=$2 folder=$3 id=$4 new=$folder/.new
[ -n "$id" ] || exit 4
trap 'rm -rf "$new"' EXIT
[ -z "$sha" ] || [ "$(sha256sum "$zip" | cut -d ' ' -f 1)" = "$sha" ] || exit 3
rm -rf "$new" && mkdir -p "$new" && cd "$new" || exit 1
unzip -oq "$zip" -d "$new" </dev/null || exit 2
meta=$(find "$new" -type f -name meta.json | head -n 1)
[ -n "$meta" ] || exit 4
chmod -R u+rwX "$new"
rm -rf "$folder/$id" && mv "$(dirname "$meta")" "$folder/$id"
)sh";

std::string stem_of(std::string name) {
    for (const char* end : {".zip", ".adpkg"})
        if (name.size() > std::string(end).size() && lower(name).ends_with(end)) name.resize(name.size() - std::string(end).size());
    std::replace_if(name.begin(), name.end(), [](char c) { return c == '/' || c == '\\'; }, '-');
    while (!name.empty() && name.front() == '.') name.erase(0, 1);
    return name;
}

}  // namespace

bool Drivers::usable(const std::string& core) { return launcher::kBuilt && (core == "eden" || core == "armsx2") && model() > 0; }
std::string Drivers::gpu() { return model() ? "Adreno " + std::to_string(model()) : ""; }

const std::vector<GpuDriver>& Drivers::installed() {
    if (read_) return installed_;
    read_ = true, installed_.clear();
    std::error_code ec;
    for (const auto& one : fs::directory_iterator(folder(), ec)) {
        if (one.path().filename().string().starts_with(".")) continue;
        try {
            const Json about = Json::parse(read_text(one.path() / "meta.json"));
            if (about["libraryName"].str_or("").empty()) continue;
            installed_.push_back({one.path().filename().string(), about["name"].str_or(""), about["driverVersion"].str_or(""), about["author"].str_or("")});
        } catch (const std::exception&) {
        }
    }
    std::sort(installed_.begin(), installed_.end(), [](const GpuDriver& a, const GpuDriver& b) { return lower(a.id) < lower(b.id); });
    return installed_;
}

bool Drivers::has(const std::string& id) {
    const auto& all = installed();
    return std::any_of(all.begin(), all.end(), [&](const GpuDriver& d) { return d.id == id; });
}

void Drivers::remove(const std::string& id) {
    if (!has(id)) return;
    std::error_code ec;
    fs::remove_all(folder() / id, ec);
    read_ = false;
}

void Drivers::look() {
    if (looked_ || step_ != Step::Idle || SDL_GetTicks() < again_) return;
    looked_ = true, source_ = 0, offers.clear();
    list_next();
}

void Drivers::list_next() {
    while (source_ < std::size(kSources) && (model() < kSources[source_].first || model() > kSources[source_].last)) ++source_;
    step_ = Step::Idle;
    if (source_ >= std::size(kSources)) {
        std::stable_sort(offers.begin(), offers.end(), [](const DriverOffer& a, const DriverOffer& b) { return a.date > b.date; });
        return;
    }
    std::error_code ec;
    fs::create_directories(folder(), ec);
    const std::string url = std::string("https://api.github.com/repos/") + kSources[source_].repository + "/releases?per_page=30";
    if (job_.start(download_command(url, list(), true))) step_ = Step::List;
}

void Drivers::download(const DriverOffer& offer) {
    if (step_ != Step::Idle) return;
    std::error_code ec;
    fs::create_directories(folder(), ec);
    offer_ = offer;
    if (job_.start(download_command(offer.url, package()))) step_ = Step::Package;
}

void Drivers::bring(const fs::path& zip) {
    if (step_ != Step::Idle) return void(trouble = tr("espere o que já está vindo", "wait for the one already coming"));
    offer_ = {}, offer_.id = stem_of(zip.filename().string());
    place(zip);
}

void Drivers::place(const fs::path& zip) {
    const bool started = job_.start({"/system/bin/sh", "-c", kPlace, "sh", zip.string(), offer_.sha256, folder().string(), offer_.id});
    step_ = started ? Step::Place : Step::Idle;
}

void Drivers::cancel() {
    if (step_ != Step::Package) return;
    job_.stop(), step_ = Step::Idle;
    std::error_code ec;
    fs::remove(package(), ec);
}

float Drivers::progress() const {
    std::error_code ec;
    const auto here = step_ == Step::Package ? fs::file_size(package(), ec) : 0;
    return step_ == Step::Place ? 1.f : ec || !offer_.size ? 0.f : std::min(1.f, float(here) / float(offer_.size));
}

void Drivers::update() {
    int code = 0;
    if (step_ == Step::Idle || !job_.ended(code)) return;
    std::error_code ec;
    const Step was = std::exchange(step_, Step::Idle);
    if (was == Step::List) {
        if (code) {
            looked_ = false, again_ = SDL_GetTicks() + 30000;
            if (offers.empty()) trouble = tr("não deu pra ver a lista de drivers", "the list of drivers could not be read");
        } else {
            try {
                const Json releases = Json::parse(read_text(list()));
                for (const Json& release : releases.arr())
                    for (const Json& file : release["assets"].arr()) {
                        const std::string name = file["name"].str_or(""), hash = file["digest"].str_or(""), url = file["browser_download_url"].str_or("");
                        if (!lower(name).ends_with(".zip") || !url.starts_with("https://github.com/")) continue;
                        offers.push_back({stem_of(name), kSources[source_].name, release["published_at"].str_or("").substr(0, 10), url,
                                          hash.starts_with("sha256:") ? hash.substr(7) : "", file["size"].as_int()});
                    }
            } catch (const std::exception& e) {
                log("drivers: %s: %s", kSources[source_].repository, e.what());
            }
        }
        fs::remove(list(), ec);
        ++source_;
        return list_next();
    }
    if (was == Step::Package) {
        if (code) return fs::remove(package(), ec), void(trouble = tr("não deu pra baixar: ", "could not download: ") + offer_.id);
        return place(package());
    }
    fs::remove(package(), ec), read_ = false;
    if (code == 0) done = offer_.id;
    else if (code == 3) trouble = tr("o arquivo veio diferente do que foi publicado", "the file is not the one that was published");
    else if (code == 4) trouble = tr("esse zip não é de um driver", "that zip is not a driver");
    else trouble = tr("não deu pra instalar: ", "could not install: ") + offer_.id;
}

}  // namespace catui
