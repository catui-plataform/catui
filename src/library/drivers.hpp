// GPU drivers of the player for the cores that can use them (Eden, ARMSX2), like Turnip. Android only, on Adreno.
// They are packages of adrenotools, a zip with the library and its meta.json. The core lists the installed
// ones as an option. Downloads and extraction run in child processes. Call update() every frame.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "library/library.hpp"

namespace catui {

struct GpuDriver {
    std::string id;  // Folder name, and the value of the option of the core.
    std::string name, version, author;
};
struct DriverOffer {
    std::string id, from, date, url, sha256;
    int64_t size = 0;
};

class Drivers {
public:
    static bool usable(const std::string& core);
    static std::string gpu();  // Like "Adreno 640". Empty if unknown.

    const std::vector<GpuDriver>& installed();
    bool has(const std::string& id);
    void remove(const std::string& id);

    // Lists the releases of the known sources, once per run.
    void look();
    bool looking() const { return step_ == Step::List; }
    std::vector<DriverOffer> offers;  // newest first
    std::string search;

    void download(const DriverOffer& offer);
    void bring(const fs::path& zip);
    void cancel();
    std::string coming() const { return step_ == Step::Package || step_ == Step::Place ? offer_.id : ""; }
    float progress() const;
    void update();

    // Cleared by the UI.
    std::string done, trouble;

private:
    enum class Step { Idle, List, Package, Place } step_ = Step::Idle;
    void list_next();
    void place(const fs::path& zip);
    Job job_;
    DriverOffer offer_;
    size_t source_ = 0;
    uint64_t again_ = 0;  // When a failed list can be asked for again, in ms.
    bool looked_ = false, read_ = false;
    std::vector<GpuDriver> installed_;
};

}  // namespace catui
