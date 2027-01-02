#include "core/kept.hpp"

#include <chrono>
#include <optional>
#include <set>
#include <thread>

namespace catui {

static fs::path beside(const fs::path& file, const char* what) {
    fs::path out = file;
    return out += what;
}

static std::optional<Json> valid(const fs::path& file, const std::string& text) {
    try {
        if (Json j = Json::parse(text); j.is_object()) return j;
    } catch (const std::exception& e) {
        log("%s: %s", file.string().c_str(), e.what());
    }
    return {};
}

Json read_kept(const fs::path& file) {
    std::error_code ec;
    auto data = read_file(file);
    if (!data && !fs::exists(file, ec)) return Json::object();
    // antivirus may lock the file for a moment, usually right after an update
    for (int i = 0; !data && i < 10; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100)), data = read_file(file);
    if (data)
        if (auto j = valid(file, {data->begin(), data->end()})) return *j;
    if (const std::string text = read_text(beside(file, ".bak")); !text.empty())
        if (auto j = valid(file, text)) return log("%s: using the backup", file.string().c_str()), *j;
    if (data && !data->empty()) fs::rename(file, beside(file, ".damaged"), ec);
    return Json::object();
}

Json read_backup(const fs::path& file) {
    if (const std::string text = read_text(beside(file, ".bak")); !text.empty())
        if (auto j = valid(file, text)) return *j;
    return Json::object();
}

void write_kept(const fs::path& file, const Json& j) {
    // only the first write of a session, or the backup would soon be the same as the file
    static std::set<fs::path> backed_up;
    if (backed_up.insert(file).second)
        if (std::string text = read_text(file); !text.empty() && valid(file, text)) write_later(beside(file, ".bak"), std::move(text));
    write_later(file, j.dump(2) + "\n");
}

void remove_kept(const fs::path& file) {
    std::error_code ec;
    for (const char* what : {"", ".bak", ".damaged"}) fs::remove(beside(file, what), ec);
}

}  // namespace catui
