#include "core/shared_page.hpp"

#include <algorithm>

namespace catui {

Json page_json(const SharedPage& page) {
    Json j = Json::object();
    j["phrase"] = page.phrase, j["color"] = page.color, j["cover"] = page.cover, j["tiles"] = Json::array();
    if (!page.song.empty()) j["song"] = page.song.code();
    for (const SharedTile& t : page.tiles) {
        Json o = Json::object();
        o["kind"] = t.kind, o["x"] = t.x, o["y"] = t.y, o["w"] = t.w, o["h"] = t.h;
        if (!t.title.empty()) o["title"] = t.title, o["detail"] = t.detail;
        if (!t.words.empty()) o["words"] = t.words;
        if (t.upright) o["upright"] = true;
        if (!t.picture.empty()) o["picture"] = t.picture;
        if (!t.film.empty()) o["film"] = t.film;
        j["tiles"].push(std::move(o));
    }
    return j;
}

SharedPage page_from(const Json& j) {
    SharedPage page;
    page.phrase = j["phrase"].str_or(""), page.color = j["color"].str_or(""), page.cover = j["cover"].str_or("");
    page.song = Tune::from(j["song"].str_or(""));
    if (!j["tiles"].is_array()) return page;
    for (const Json& o : j["tiles"].arr()) {
        SharedTile t{o["kind"].str_or(""), int(o["x"].as_int()), int(o["y"].as_int()), int(o["w"].as_int(1)), int(o["h"].as_int(1)), o["title"].str_or(""), o["words"].str_or(""),
                     o["upright"].as_bool(), int(o["detail"].as_int()), o["picture"].str_or(""), o["film"].str_or("")};
        if (t.x >= 0 && t.y >= 0 && t.w > 0 && t.h > 0 && t.w <= 9 && t.h <= 3 && t.x <= 9 - t.w && t.y <= 3 - t.h) page.tiles.push_back(std::move(t));
    }
    return page;
}

}  // namespace catui
