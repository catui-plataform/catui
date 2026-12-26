#include "gfx/filters.hpp"

#include <algorithm>
#include <cstdlib>

#include "core/platform.hpp"

namespace catui {

// Reads a "// key: value" line from the top of the file.
static std::string header(const std::string& source, const std::string& key) {
    const std::string mark = "// " + key + ":";
    const size_t at = source.find(mark);
    if (at == std::string::npos) return "";
    size_t from = at + mark.size(), to = source.find('\n', from);
    std::string value = source.substr(from, to == std::string::npos ? std::string::npos : to - from);
    value.erase(0, value.find_first_not_of(' '));
    while (!value.empty() && (value.back() == ' ' || value.back() == '\r')) value.pop_back();
    return value;
}

const std::vector<ScreenFilter>& screen_filters() {
    static const std::vector<ScreenFilter> all = [] {
        std::vector<ScreenFilter> out;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(asset_path("filters"), ec)) {
            if (entry.path().extension() != ".glsl") continue;
            ScreenFilter f;
            f.id = entry.path().stem().string(), f.source = read_text(entry.path());
            f.pt = header(f.source, "pt"), f.en = header(f.source, "en");
            if (f.pt.empty()) f.pt = f.id;
            if (f.en.empty()) f.en = f.pt;
            const std::string order = header(f.source, "order");
            f.order = order.empty() ? 99 : std::atoi(order.c_str());
            if (!f.source.empty()) out.push_back(std::move(f));
        }
        std::sort(out.begin(), out.end(), [](const ScreenFilter& a, const ScreenFilter& b) { return a.order != b.order ? a.order < b.order : a.id < b.id; });
        return out;
    }();
    return all;
}

const ScreenFilter* screen_filter(const std::string& id) {
    for (const ScreenFilter& f : screen_filters())
        if (f.id == id) return &f;
    return nullptr;
}

}  // namespace catui
