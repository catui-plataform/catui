// iiDB is accessed through its developer API (iisu.network/wiki/iidb-developers). The key is only
// sent to the API, never to the hosts that serve the files. A game is searched by CRC32 and name,
// then by name only. We then use its parent (the game across all regions and consoles), preferring
// media for our console.
// LaunchBox has no public API, so we parse the search and image pages of its website, one game at a
// time.
#include "library/media.hpp"

#include <curl/curl.h>
#undef near

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <tuple>
#include <utility>

#include "core/certificates.hpp"
#include "core/json.hpp"
#include "core/platform.hpp"
#include "gfx/canvas.hpp"
#include "simplewebp.h"
#include "stb_image.h"

namespace catui {
namespace {

constexpr const char* kApi = "https://iidb-api.iisu.network/api/v1";
constexpr const char* kAssetHosts[] = {"https://assets.iisu.network/", "https://cdn.iisu.network/"};
// iiDB slots we use. We skip iisu_boxart, which is the box with iiSU's own frame.
constexpr const char* kSlots[] = {"icon", "boxart", "logo", "banner", "hero", "screenshot", "soundbite"};
// Number of banners, backgrounds and screenshots to download, since these can be used as wallpapers
// or media tiles. Other slots only get one. iiDB allows up to 6.
constexpr int kMoreOf = 4;
constexpr const char* kScenes[] = {"banner", "hero", "screenshot"};
constexpr size_t kLargest = 48u << 20;
constexpr uintmax_t kHashed = 64u << 20;  // Bigger games are only searched by name.
constexpr int kThumb = 112;
constexpr int kLogoLongest = 512;
// Items per slot in the first gallery request. iiDB allows 100 for all 7 slots.
constexpr int kGalleryPage = 14;
constexpr int kGalleryMost = 60;
constexpr int kFoundMost = 40;
constexpr int kTileLongest = 384;  // For images only shown on tiles (kTilePicture).
constexpr int kThumbLongest = 128;

struct Answer {
    long code = 0;  // 0 if there was no response.
    std::string body;
    long retry_after = 0;
};

size_t keep(char* data, size_t size, size_t count, void* to) {
    auto& body = *static_cast<std::string*>(to);
    // Returning less than the full size makes curl abort.
    if (body.size() + size * count > kLargest) return 0;
    return body.append(data, size * count), size * count;
}

// Sends a request. Retries once if iiDB asks us to wait for a short time.
Answer request(const std::string& url, const std::string& key, const std::string& post) {
    for (int attempt = 0;; ++attempt) {
        Answer a;
        CURL* curl = curl_easy_init();
        if (!curl) return a;
        curl_slist* headers = nullptr;
        if (!key.empty()) {
            headers = curl_slist_append(headers, "Accept: application/json");
            headers = curl_slist_append(headers, ("X-API-Key: " + key).c_str());
        }
        if (!post.empty()) headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        // Never send the key to a redirect.
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, key.empty() ? 1L : 0L);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, keep);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &a.body);
        if (!post.empty()) curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post.c_str());
        if (curl_easy_perform(curl) == CURLE_OK) {
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &a.code);
            curl_off_t wait = 0;
            if (curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &wait) == CURLE_OK) a.retry_after = long(wait);
        }
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        const bool busy = a.code == 429 || a.code >= 500;
        if (!busy || attempt > 0 || a.retry_after > 10) return a;
        std::this_thread::sleep_for(std::chrono::seconds(std::max(1L, a.retry_after)));
    }
}

// Writes to the file as it arrives, since packages are big and the store shows the progress.
Fetched download_file(const std::string& url, const fs::path& out, bool only_headers = false) {
    std::FILE* file = std::fopen(out.string().c_str(), "wb");
    CURL* curl = file ? curl_easy_init() : nullptr;
    if (!curl) return file ? void(std::fclose(file)) : void(), Fetched::Failed;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    // Give up if it stalls, however long the file takes.
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L), curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, only_headers ? 0L : 1L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    if (only_headers) curl_easy_setopt(curl, CURLOPT_NOBODY, 1L), curl_easy_setopt(curl, CURLOPT_HEADERDATA, file);
    else curl_easy_setopt(curl, CURLOPT_WRITEDATA, file);  // The default function writes to it.
    const CURLcode code = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (code != CURLE_OK) log("%s: %s", url.c_str(), curl_easy_strerror(code));
    if (code == CURLE_HTTP_RETURNED_ERROR) return std::fclose(file), Fetched::Refused;
    return std::fclose(file) == 0 && code == CURLE_OK ? Fetched::Done : code == CURLE_OK ? Fetched::Failed : Fetched::Offline;
}

// CRC32 as used by iiDB, without copier headers (NES, SNES). Empty for files that are not plain
// cartridge dumps.
std::string crc32_of(const fs::path& game) {
    std::string ext = game.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    constexpr std::array<const char*, 8> hashed = {".nes", ".sfc", ".smc", ".gb", ".gbc", ".gba", ".md", ".gen"};
    std::error_code ec;
    if (std::find(hashed.begin(), hashed.end(), ext) == hashed.end() || fs::file_size(game, ec) > kHashed || ec) return "";
    const auto data = read_file(game);
    if (!data || data->empty()) return "";
    size_t from = 0;
    if (ext == ".nes" && data->size() > 16 && std::equal(data->begin(), data->begin() + 4, "NES\x1a")) from = 16;
    if ((ext == ".sfc" || ext == ".smc") && data->size() % 1024 == 512) from = 512;
    uint32_t crc = 0xffffffffu;
    for (size_t i = from; i < data->size(); ++i) {
        crc ^= (*data)[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    char hex[9];
    std::snprintf(hex, sizeof hex, "%08x", ~crc);
    return hex;
}

// Switch title ID from the file name, like "Odyssey [0100000000010000][v0].nsp". Empty if there is
// none or it's not a base game (those end in 000).
std::string switch_title_id(const fs::path& game) {
    const std::string n = game.filename().string();
    for (size_t at = n.find('['); at != std::string::npos; at = n.find('[', at + 1)) {
        if (at + 17 >= n.size() || n[at + 17] != ']') continue;
        std::string id = n.substr(at + 1, 16);
        if (!std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c); })) continue;
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        return id.ends_with("000") ? id : "";
    }
    return "";
}

Json json_of(const fs::path& file) {  // Returns null if it's missing or invalid.
    try {
        return Json::parse(read_text(file));
    } catch (const std::exception&) {
        return {};
    }
}

bool save_json(const fs::path& file, const Json& j) {
    const std::string text = j.dump(2) + "\n";
    return write_file(file, text.data(), text.size());
}

// Marks the files of a previous match in kMediaLeft (library/art). They are kept because the player
// may be using them. own: files of the current match.
void leave(const fs::path& out, std::vector<std::string> files, const std::vector<std::string>& own) {
    const Json before = json_of(out / kMediaLeft);
    if (!before.is_array() && files.empty()) return;
    for (const Json& f : before.arr()) files.push_back(f.str_or(""));
    std::sort(files.begin(), files.end()), files.erase(std::unique(files.begin(), files.end()), files.end());
    Json left = Json::array();
    for (const std::string& f : files)
        if (!f.empty() && std::find(own.begin(), own.end(), f) == own.end()) left.push(f);
    save_json(out / kMediaLeft, left);
}

// Platform name used in iiDB's search, for consoles with remakes. Empty for the rest.
std::string iidb_platform(const std::string& console) {
    static const std::pair<const char*, const char*> kNames[] = {{"ps2", "PlayStation 2"}, {"ps3", "PlayStation 3"}, {"ps4", "PlayStation 4"},
                                                                 {"switch", "Nintendo Switch"}, {"switch2", "Switch 2"}, {"wiiu", "Wii U"}};
    for (const auto& [id, platform] : kNames)
        if (console == id) return platform;
    return "";
}

// Letters and digits only, without accents. Two names match if their keys are equal.
std::string title_key(const std::string& s) {
    // Base letters for U+00C0..U+00FF.
    static const char kLatin[] = "aaaaaa?ceeeeiiii?nooooo??uuuuy??aaaaaa?ceeeeiiii?nooooo??uuuuy?y";
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = uint8_t(s[i]);
        if (std::isalnum(c)) out += char(std::tolower(c));
        else if (c == 0xc3 && i + 1 < s.size() && uint8_t(s[i + 1]) >= 0x80 && uint8_t(s[i + 1]) < 0xc0) {
            if (const char base = kLatin[uint8_t(s[++i]) - 0x80]; base != '?') out += base;
        }
    }
    return out;
}

bool is_asset(const std::string& url) {
    return std::any_of(std::begin(kAssetHosts), std::end(kAssetHosts), [&](const char* host) { return url.rfind(host, 0) == 0; });
}

std::string extension_of(const std::string& url, const std::string& mime) {
    std::string path = url.substr(0, url.find('?'));
    std::string ext = fs::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (ext == ".jpeg") ext = ".jpg";
    for (const char* known : {".png", ".jpg", ".webp", ".gif", ".mp3", ".wav", ".ogg"})
        if (ext == known) return ext;
    if (mime.find("jpeg") != std::string::npos) return ".jpg";
    if (mime.find("mpeg") != std::string::npos) return ".mp3";
    if (mime.find("wav") != std::string::npos) return ".wav";
    return ".png";
}

std::string escaped(const std::string& s);

// Decodes WebP and everything stb supports. Returns an empty image on failure.
Image picture_of(const std::string& bytes) {
    Image out;
    if (bytes.size() > 12 && bytes.compare(0, 4, "RIFF") == 0 && bytes.compare(8, 4, "WEBP") == 0) {
        simplewebp* webp = nullptr;
        if (simplewebp_load_from_memory(const_cast<char*>(bytes.data()), bytes.size(), nullptr, &webp) != SIMPLEWEBP_NO_ERROR) return {};
        size_t w = 0, h = 0;
        simplewebp_get_dimensions(webp, &w, &h);
        if (w && h && w * h <= (64u << 20)) {
            out = Image(int(w), int(h));
            if (simplewebp_decode(webp, out.px.data(), nullptr) != SIMPLEWEBP_NO_ERROR) out = {};
        }
        simplewebp_unload(webp);
        return out;
    }
    int w, h, n;
    uint8_t* data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), int(bytes.size()), &w, &h, &n, 4);
    if (!data) return {};
    out = Image(w, h);
    std::copy_n(data, out.px.size() * 4, reinterpret_cast<uint8_t*>(out.px.data()));
    stbi_image_free(data);
    return out;
}

Image shrunk(const Image& p, int most) {
    const int longest = std::max(p.w, p.h);
    return longest > most ? fit_inside(p, std::max(1, p.w * most / longest), std::max(1, p.h * most / longest)) : p;
}

// Saves a downloaded file, converting WebP to PNG. Returns the file name with its extension, or an
// empty string on failure.
std::string keep_asset(const fs::path& out, const std::string& name, const std::string& url, const std::string& mime, const std::string& body) {
    std::string file = name + extension_of(url, mime);
    if (mime.find("webp") != std::string::npos || file.ends_with(".webp")) {
        const Image picture = picture_of(body);
        file = name + ".png";
        return !picture.empty() && save_png((out / file).string(), picture) ? file : "";
    }
    return write_file(out / file, body.data(), body.size()) ? file : "";
}

bool is_sound_slot(std::string_view slot) { return slot == "soundbite"; }

// Lists all gallery items by slot, with a thumbnail for images that are not downloaded yet. Returns
// null if there was no response.
Json list_gallery(int64_t parent, const std::string& key, const fs::path& out, const Json& media, Fetched& failed) {
    const std::string base = std::string(kApi) + "/assets/parents/" + std::to_string(parent) + "/gallery";
    Json body = Json::object();
    body["pages"] = Json::array();
    for (const char* slot : kSlots) {  // Everything except iisu_boxart.
        Json page = Json::object();
        page["asset_type"] = slot, page["limit"] = kGalleryPage;
        body["pages"].push(page);
    }
    auto answer = [&](const Answer& a) -> Json {
        if (a.code == 0 || a.code == 429 || a.code >= 500) failed = Fetched::Offline;
        else if (a.code == 401 || a.code == 403) failed = Fetched::Refused;
        if (a.code != 200) return {};
        try {
            return Json::parse(a.body);
        } catch (const std::exception&) {
            return {};
        }
    };
    const Json first = answer(request(base, key, body.dump()));
    if (!first["groups"].is_object()) return {};
    std::vector<int64_t> here;  // Already downloaded, so no thumbnail is needed.
    for (const auto& [name, kept] : media.obj()) here.push_back(kept["id"].as_int());
    Json gallery = Json::object();
    struct Thumb {
        std::string url;
        fs::path file;
    };
    std::vector<Thumb> thumbs;
    for (const char* slot : kSlots) {
        Json items = first["groups"][slot]["items"].is_array() ? first["groups"][slot]["items"] : Json::array();
        for (std::string cursor = first["groups"][slot]["page"]["next_cursor"].str_or(""); !cursor.empty() && items.size() < size_t(kGalleryMost);) {
            const Json more = answer(request(base + "?asset_type=" + slot + "&limit=100&cursor=" + escaped(cursor), key, ""));
            if (!more["items"].is_array()) break;
            for (const Json& item : more["items"].arr()) items.push(item);
            cursor = more["page"]["has_more"].as_bool(false) ? more["page"]["next_cursor"].str_or("") : "";
        }
        Json list = Json::array();
        for (const Json& item : items.arr()) {
            if (list.size() >= size_t(kGalleryMost)) break;
            const std::string url = item["url"].str_or(""), mime = item["mime_type"].str_or("");
            const std::string ext = extension_of(url, mime);
            // GIF is the only animated format we support.
            if (!is_asset(url) || (item["is_animated"].as_bool(false) && ext != ".gif")) continue;
            const bool sound = ext == ".mp3" || ext == ".ogg" || ext == ".wav";
            if (sound != is_sound_slot(slot)) continue;
            Json one = Json::object();
            one["id"] = item["id"].as_int(), one["url"] = url, one["revision"] = item["revision"].str_or("");
            if (!mime.empty()) one["mime_type"] = mime;
            for (const char* fact : {"display_name", "region", "platform_name", "resolution"})
                if (item[fact].is_string()) one[fact] = item[fact].str_or("");
            if (item["duration_ms"].is_number()) one["duration_ms"] = item["duration_ms"].as_int();
            const int64_t id = item["id"].as_int();
            if (const std::string thumb = item["thumbnail_url"].str_or(""); !sound && is_asset(thumb) && std::find(here.begin(), here.end(), id) == here.end()) {
                const std::string file = std::string(kMediaThumbs) + "/" + std::to_string(id) + ".png";
                one["thumb"] = file;
                std::error_code ec;
                if (!fs::exists(out / file, ec)) thumbs.push_back({thumb, out / file});
            }
            list.push(one);
        }
        gallery[slot] = list;
    }
    std::atomic<size_t> next = 0;
    auto work = [&] {
        for (size_t i; (i = next++) < thumbs.size();) {
            const Answer a = request(thumbs[i].url, "", "");
            const Image p = a.code == 200 ? picture_of(a.body) : Image();
            if (!p.empty()) save_png(thumbs[i].file.string(), shrunk(p, kThumbLongest));
        }
    };
    std::vector<std::thread> workers;
    for (int k = 0; k < 4; ++k) workers.emplace_back(work);
    for (std::thread& w : workers) w.join();
    return gallery;
}

// chosen: iiDB id selected by the player, 0 to detect the game again, or -1 to keep the current
// state.
Fetched fetch_iidb(const std::string& console, const fs::path& game, const std::string& name, const fs::path& out, const std::string& key, int64_t chosen) {
    if (key.empty()) return Fetched::Refused;
    const Json last = json_of(out / "iidb.json"), none;
    if (chosen < 0 && last["by"].str_or("") == kByPlayer) chosen = last["parent"]["id"].as_int();
    Fetched failed = Fetched::Failed;
    auto resolve = [&](const Json& body) -> Json {
        const Answer a = request(std::string(kApi) + "/resolve", key, body.dump());
        if (a.code == 200) {
            try {
                return Json::parse(a.body);
            } catch (const std::exception&) {
                log("iidb: an answer that is not json");
            }
        } else if (a.code == 401 || a.code == 403) failed = Fetched::Refused;
        else if (a.code == 0 || a.code == 429 || a.code >= 500) failed = Fetched::Offline;
        else log("iidb: %s refused (%ld)", name.c_str(), a.code);  // 404 or 422, try the next search method.
        return {};
    };
    auto stop = [&] { return failed == Fetched::Refused || failed == Fetched::Offline; };

    // Search by file and name, then by name only. If there are several results, use an exact match.
    Json found = Json::object();
    found["service"] = "iidb";
    found["version"] = kMediaVersion;
    int64_t parent = 0;
    std::string status = "not_found", by;
    Json candidates = Json::array();
    const std::string crc = crc32_of(game), title_id = console == "switch" ? switch_title_id(game) : "";
    if (chosen > 0) parent = chosen, status = "matched", by = kByPlayer;
    for (const bool hashed : {true, false}) {
        if (parent > 0 || (hashed && crc.empty() && title_id.empty())) continue;
        Json body = Json::object();
        body["title"] = name;
        if (!console.empty()) body["preferred_console"] = console;
        if (hashed && !crc.empty()) body["identity"]["kind"] = "crc32", body["identity"]["value"] = crc;
        else if (hashed) body["identity"]["kind"] = "title_id", body["identity"]["value"] = title_id, body["identity"]["namespace"] = "nintendo-switch.title-id";
        const Json r = resolve(body);
        if (stop()) return failed;
        const std::string s = r["match"]["status"].str_or("");
        if (s == "matched") {
            parent = r["match"]["parent"]["id"].as_int(), status = s, by = !hashed ? "title" : crc.empty() ? "title_id" : "crc32";
            continue;
        }
        if (s != "needs_choice" || candidates.size()) continue;
        const Json& list = r["candidates"].is_array() ? r["candidates"] : r["match"]["candidates"];
        // Exact match, or the only result that starts or ends with our name ("Code: Veronica"
        // matches "Code - Veronica X").
        int64_t same = 0, near = 0;
        int sames = 0, nears = 0;
        const std::string key = title_key(name);
        for (const Json& c : list.is_array() ? list.arr() : Json::Array{}) {
            Json one = Json::object();
            one["id"] = c["id"].as_int(), one["name"] = c["name"].str_or("");
            candidates.push(one);
            const std::string k = title_key(c["name"].str_or(""));
            if (k == key) same = c["id"].as_int(), ++sames;
            else if (!k.empty() && !key.empty() && (k.starts_with(key) || key.starts_with(k) || k.ends_with(key) || key.ends_with(k))) near = c["id"].as_int(), ++nears;
        }
        status = s;
        if (sames == 1) parent = same, status = "matched", by = "title";
        else if (!sames && nears == 1) parent = near, status = "matched", by = "title";
    }
    // Remakes share their name with the original ("Ocarina of Time (2026)"), so the result may be
    // for another console. Search again and prefer an exact match on our platform.
    if (const std::string platform = iidb_platform(console); !platform.empty() && (by == "title" || parent <= 0)) {
        const Answer a = request(std::string(kApi) + "/search/parents?q=" + escaped(name), key, "");
        if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
        try {
            const Json results = Json::parse(a.body)["results"];
            auto ours = [&](const Json& r) {
                const std::string list = r["platform_list"].str_or("");
                for (size_t from = 0; from <= list.size();) {
                    const size_t comma = std::min(list.find(", ", from), list.size());
                    if (list.compare(from, comma - from, platform) == 0) return true;
                    from = comma + 2;
                }
                return false;
            };
            auto same = [&](const Json& r) {
                std::string n = r["name"].str_or("");
                if (n.size() > 7 && n.ends_with(")") && n[n.size() - 7] == ' ' && n[n.size() - 6] == '(' &&
                    std::all_of(n.end() - 5, n.end() - 1, [](unsigned char c) { return std::isdigit(c); }))
                    n.resize(n.size() - 7);
                return title_key(n) == title_key(name);
            };
            bool there = false;
            int64_t other = 0;
            int others = 0;
            for (const Json& r : results.arr()) {
                if (r["parent_id"].as_int() == parent) there = ours(r);
                else if (ours(r) && same(r)) other = r["parent_id"].as_int(), ++others;
            }
            if (!there && others == 1) parent = other, status = "matched", by = "title";
        } catch (const std::exception&) {
        }
    }
    found["status"] = status;
    if (!crc.empty()) found["crc32"] = crc;
    // The player selected a different game. Download to a separate folder first, and only drop the
    // old media once everything is there. File names are unique, so images in use are never
    // replaced.
    const bool other = chosen >= 0 && last["parent"]["id"].as_int() != parent;
    const Json& before = other ? none : last;
    std::vector<std::string> old_files;
    std::error_code gone;
    if (other)
        for (const auto& [slot, kept] : last["media"].obj()) old_files.push_back(kept["file"].str_or(""));
    if (parent <= 0) {  // Not found or ambiguous. Save the result so we don't search again.
        if (status == "needs_choice") found["candidates"] = candidates;
        if (!save_json(out / "iidb.json", found)) return Fetched::Failed;
        return leave(out, old_files, {}), fs::remove(out / kMediaThumb, gone), Fetched::Done;
    }
    const fs::path to = other ? out / "coming" : out;
    if (other) fs::remove_all(to, gone);

    // Prefer media for our console. If iiDB doesn't have it, use any.
    Json r;
    for (const bool ours : {true, false}) {
        if (!ours && console.empty()) break;
        Json body = Json::object();
        body["parent_id"] = parent, body["artwork"] = "recommended", body["candidates_per_slot"] = kMoreOf;
        body["slots"] = Json::array(), body["include"] = Json::array();
        for (const char* s : kSlots) body["slots"].push(s);
        body["include"].push("asset_metadata");
        if (ours && !console.empty()) body["preferred_artwork_console"] = console;
        r = resolve(body);
        if (stop()) return failed;
        if (r["match"]["status"].str_or("") == "matched") break;
    }
    if (chosen > 0 && r["match"]["parent"]["name"].str_or("").empty()) return Fetched::Failed;
    found["by"] = by;
    found["parent"]["id"] = parent;
    found["parent"]["name"] = r["match"]["parent"]["name"].str_or("");
    if (r["match"]["parent"]["year"].is_number()) found["parent"]["year"] = r["match"]["parent"]["year"].as_int();

    // Files with the same id and revision are not downloaded again.
    found["media"] = Json::object();
    for (const char* slot : kSlots) {
        const Json& items = r["artwork"][slot];
        if (!items.is_array()) continue;
        const bool scene = std::find_if(std::begin(kScenes), std::end(kScenes), [&](const char* s) { return std::string_view(s) == slot; }) != std::end(kScenes);
        int taken = 0;
        for (const Json& item : items.arr()) {
            if (taken >= (scene ? kMoreOf : 1)) break;
            const std::string url = item["url"].str_or("");
            if (!is_asset(url) || item["is_animated"].as_bool(false)) continue;
            const std::string name = taken ? std::string(slot) + "-" + std::to_string(taken + 1) : std::string(slot);
            const std::string mime = item["mime_type"].str_or("");
            const bool webp = mime.find("webp") != std::string::npos || extension_of(url, mime) == ".webp";
            const std::string stem = chosen >= 0 ? std::string(slot) + "-id" + std::to_string(item["id"].as_int()) : name;
            std::string file = stem + (webp ? ".png" : extension_of(url, mime));
            Json kept = Json::object();
            kept["id"] = item["id"].as_int(), kept["revision"] = item["revision"].str_or(""), kept["file"] = file, kept["url"] = url;
            for (const char* fact : {"type", "region", "console_id", "resolution", "display_name"})
                if (item[fact].is_string()) kept[fact] = item[fact].str_or("");
            if (item["duration_ms"].is_number()) kept["duration_ms"] = item["duration_ms"].as_int();
            const Json& old = before["media"][name];
            std::error_code ec;
            const bool same = old["id"].as_int() == kept["id"].as_int() && old["revision"].str_or("") == kept["revision"].str_or("") &&
                              fs::exists(out / old["file"].str_or("-"), ec) && !old["file"].str_or("").ends_with(".webp");
            if (same) kept["file"] = old["file"].str_or("");
            else {
                const Answer a = request(url, "", "");
                if (a.code != 200 || a.body.empty()) {
                    if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
                    continue;
                }
                if (const std::string kept_as = keep_asset(to, stem, url, mime, a.body); kept_as.empty()) {
                    if (webp) continue;  // Could not be decoded.
                    return Fetched::Failed;
                }
                if (old["file"].is_string() && old["file"].str_or("") != file) fs::remove(out / old["file"].str_or(""), ec);
            }
            found["media"][name] = kept, ++taken;
        }
    }
    // Keep items the player picked from the gallery.
    for (const auto& [name, kept] : before["media"].obj()) {
        std::error_code ec;
        if (name.find("-id") != std::string::npos && fs::exists(out / kept["file"].str_or("-"), ec)) found["media"][name] = kept;
    }
    if (before["gallery"].is_object()) found["gallery"] = before["gallery"];
    std::vector<std::string> own;
    for (const auto& [slot, kept] : std::as_const(found)["media"].obj()) own.push_back(kept["file"].str_or(""));
    if (other) {  // Everything was downloaded, so replace the old media.
        for (const std::string& f : own)
            if (fs::rename(to / f, out / f, gone); gone) return Fetched::Failed;
        fs::remove_all(to, gone), fs::remove_all(out / kMediaThumbs, gone), fs::remove(out / kMediaThumb, gone);
    }
    leave(out, old_files, own);
    for (const char* slot : {"boxart"}) {
        const Image box = load_image((out / std::as_const(found)["media"][slot]["file"].str_or("-")).string());
        if (box.empty()) continue;
        if (save_png((out / kMediaThumb).string(), cover_fit(box, kThumb, kThumb))) found["thumb"] = kMediaThumb;
        break;
    }
    return save_json(out / "iidb.json", found) ? (stop() ? failed : Fetched::Done) : Fetched::Failed;
}

constexpr const char* kLaunchBox = "https://gamesdb.launchbox-app.com";
constexpr const char* kLaunchBoxImages = "https://images.launchbox-app.com/";

std::string escaped(const std::string& s) {
    std::string out;
    for (unsigned char c : s)
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
    return out;
}

// Decodes HTML entities (&amp; &#39; &#x27;...).
std::string unescaped(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const size_t end = s[i] == '&' ? s.find(';', i) : std::string::npos;
        if (end == std::string::npos || end - i > 10) {
            out += s[i];
            continue;
        }
        const std::string name = s.substr(i + 1, end - i - 1);
        uint32_t code = 0;
        if (name == "amp") code = '&';
        else if (name == "quot") code = '"';
        else if (name == "apos") code = '\'';
        else if (name == "lt") code = '<';
        else if (name == "gt") code = '>';
        else if (name.size() > 1 && name[0] == '#') code = uint32_t(std::strtoul(name.c_str() + (name[1] == 'x' ? 2 : 1), nullptr, name[1] == 'x' ? 16 : 10));
        if (!code) {
            out += s[i];
            continue;
        }
        if (code < 0x80) out += char(code);  // UTF-8
        else if (code < 0x800) out += char(0xc0 | code >> 6), out += char(0x80 | (code & 63));
        else out += char(0xe0 | code >> 12), out += char(0x80 | (code >> 6 & 63)), out += char(0x80 | (code & 63));
        i = end;
    }
    return out;
}

struct Candidate {
    int64_t id = 0;
    std::string name, platform;
};

// Parses the search page. Up to 100 results with name and platform.
std::vector<Candidate> launchbox_results(const std::string& page) {
    std::vector<Candidate> out;
    const std::string mark = "href=\"/games/details/";
    for (size_t at = page.find(mark); at != std::string::npos;) {
        const size_t next = page.find(mark, at + mark.size());
        const std::string card = page.substr(at, (next == std::string::npos ? page.size() : next) - at);
        Candidate c;
        c.id = std::strtoll(card.c_str() + mark.size(), nullptr, 10);
        std::vector<std::string> words;
        size_t i = card.find('>');
        while (i != std::string::npos && words.size() < 2) {
            const size_t open = card.find('<', i + 1);
            if (open == std::string::npos) break;
            std::string w = card.substr(i + 1, open - i - 1);
            const size_t from = w.find_first_not_of(" \t\r\n"), to = w.find_last_not_of(" \t\r\n");
            if (from != std::string::npos) words.push_back(unescaped(w.substr(from, to - from + 1)));
            i = card.find('>', open);
        }
        if (c.id > 0 && words.size() == 2) c.name = words[0], c.platform = words[1], out.push_back(c);
        at = next;
    }
    return out;
}

// Picks the exact match on one of the platforms, or the only result where one name ends with the
// other ("Disney's Aladdin" matches "Aladdin", but "Aladdin 2000" doesn't).
int64_t launchbox_match(const std::vector<Candidate>& list, const std::vector<std::string>& platforms, const std::string& name) {
    const std::string key = title_key(name);
    auto ours = [&](const Candidate& c) { return std::find(platforms.begin(), platforms.end(), c.platform) != platforms.end(); };
    // In order of preference, so a .gb file is a Game Boy game before a Game Boy Color one.
    for (const std::string& p : platforms)
        for (const Candidate& c : list)
            if (c.platform == p && title_key(c.name) == key) return c.id;
    int64_t found = 0;
    int count = 0;
    for (const Candidate& c : list) {
        const std::string k = title_key(c.name);
        if (!ours(c) || k.empty() || key.empty()) continue;
        if (k.ends_with(key) || key.ends_with(k)) found = c.id, ++count;
    }
    return count == 1 ? found : 0;
}

Fetched fetch_launchbox(const std::string& platforms_joined, const std::string& name, const fs::path& out) {
    std::vector<std::string> platforms;
    for (size_t from = 0; from <= platforms_joined.size();) {
        const size_t bar = std::min(platforms_joined.find('|', from), platforms_joined.size());
        if (bar > from) platforms.push_back(platforms_joined.substr(from, bar - from));
        from = bar + 1;
    }
    auto offline = [](const Answer& a) { return a.code == 0 || a.code == 403 || a.code == 429 || a.code >= 500; };
    Json found = Json::object();
    found["service"] = "launchbox", found["version"] = kLaunchBoxVersion, found["asked"] = name;
    // A different name may mean a different game, so drop the old media like we do for iiDB.
    const Json before = json_of(out / "launchbox.json");
    std::vector<std::string> old_files;
    auto leaves = [&](int64_t id) {
        if (before["asked"].is_string() && before["asked"].str_or("") == name) return false;
        if (before["id"].as_int() == 0 || before["id"].as_int() == id) return false;
        old_files.push_back(before["logo"].str_or(""));
        for (const auto& [kind, file] : before["pictures"].obj()) old_files.push_back(file.str_or(""));
        return true;
    };
    auto done = [&](const std::string& status) {
        found["status"] = status;
        if (!save_json(out / "launchbox.json", found)) return Fetched::Failed;
        std::vector<std::string> own{std::as_const(found)["logo"].str_or("")};
        for (const auto& [kind, file] : std::as_const(found)["pictures"].obj()) own.push_back(file.str_or(""));
        return leave(out, old_files, own), Fetched::Done;
    };
    // Uses the website's search, then the one from the LaunchBox app (only 5 results, but filtered
    // by platform). Returns -1 if there was no response.
    auto search = [&](const std::string& query) -> int64_t {
        const Answer results = request(std::string(kLaunchBox) + "/games/results/" + escaped(query), "", "");
        if (offline(results)) return -1;
        int64_t id = results.code == 200 ? launchbox_match(launchbox_results(results.body), platforms, name) : 0;
        for (size_t i = 0; !id && i < platforms.size(); ++i) {
            const Answer a = request("https://gamesdb-api.launchbox-app.com/api/search/" + escaped(query) + "?platform=" + escaped(platforms[i]), "", "");
            if (offline(a)) return -1;
            std::vector<Candidate> list;
            try {
                const Json answer = Json::parse(a.body);
                for (const Json& g : answer["data"].arr())
                    list.push_back({g["gameKey"].as_int(), g["name"].str_or(""), g["platformName"].str_or("")});
            } catch (const std::exception&) {
            }
            id = launchbox_match(list, platforms, name);
        }
        return id;
    };
    // Search with the original name first, then with letters and digits only. Neither search can
    // find "Resident Evil - Code - Veronica X".
    std::string plain;
    for (unsigned char c : name)
        if (std::isalnum(c) || c >= 0x80) plain += char(c);
        else if (!plain.empty() && plain.back() != ' ') plain += ' ';
    while (!plain.empty() && plain.back() == ' ') plain.pop_back();
    int64_t id = search(name);
    if (!id && !plain.empty() && plain != name) id = search(plain);
    if (id < 0) return Fetched::Offline;
    const bool other = leaves(id);
    if (!id) return done("not_found");
    found["id"] = id;

    // The images page has a link for each one, titled "<game> - <kind> Image (<region>)". Prefer
    // the most common regions.
    const Answer page = request(std::string(kLaunchBox) + "/games/images/" + std::to_string(id), "", "");
    if (offline(page)) return Fetched::Offline;
    if (page.code != 200) return Fetched::Failed;
    static const char* const kRegions[] = {"North America", "World", "United States", "Europe", "United Kingdom"};
    struct Kind {
        const char* title;
        const char* file;  // Saved as .png, extra ones are numbered (launchbox_hero-2.png).
        int longest;  // Maximum size, the originals can be several thousand pixels wide.
        int most;
    };
    // Sizes match how they are used: logo on the loading screen, box and square on tiles (at up to
    // 2x), the rest as wallpapers (kScreenPicture).
    static const Kind kKinds[] = {{" - Clear Logo Image", kLaunchBoxLogo, kLogoLongest, 1}, {" - Box - Front Image", kLaunchBoxArt[0], 768, 1},
                                  {" - Square Image", kLaunchBoxArt[1], 768, 1}, {" - Fanart - Background Image", kLaunchBoxArt[2], 1920, 3},
                                  {" - Screenshot - Gameplay Image", kLaunchBoxArt[3], 1920, 4}, {" - Banner Image", kLaunchBoxArt[4], 1920, 1}};
    const std::string& t = page.body;
    // URLs, see Game::web_address.
    found["pictures"] = Json::object(), found["urls"] = Json::object();
    for (const Kind& k : kKinds) {
        // Sorted by region first, then by the order on the page.
        std::vector<std::tuple<int, size_t, std::string, std::string>> all;
        for (size_t at = t.find("data-title=\""); at != std::string::npos; at = t.find("data-title=\"", at + 1)) {
            const size_t end = t.find('"', at + 12);
            const std::string title = unescaped(t.substr(at + 12, end - at - 12));
            const size_t kind = title.find(k.title);
            const size_t tag = t.rfind('<', at), href = t.rfind("href=\"" + std::string(kLaunchBoxImages), at);
            if (kind == std::string::npos || href == std::string::npos || href < tag) continue;
            const std::string url = t.substr(href + 6, t.find('"', href + 6) - href - 6);
            const size_t open = title.find('(', kind);
            const std::string there = open == std::string::npos ? "" : title.substr(open + 1, title.find(')', open) - open - 1);
            int rank = 100;
            for (int i = 0; i < int(std::size(kRegions)); ++i)
                if (there == kRegions[i]) rank = i;
            if (std::none_of(all.begin(), all.end(), [&](const auto& a) { return std::get<2>(a) == url; })) all.emplace_back(rank, all.size(), url, there);
        }
        std::sort(all.begin(), all.end());
        int taken = 0;
        for (const auto& [rank, order, best, region] : all) {
            if (taken >= k.most) break;
            const std::string name = taken ? std::string(k.file) + "-" + std::to_string(taken + 1) : std::string(k.file);
            const Answer a = request(best, "", "");
            if (offline(a)) return Fetched::Offline;
            if (a.code != 200 || a.body.empty()) return Fetched::Failed;
            const fs::path whole = out / (name + ".part" + extension_of(best, ""));
            if (!write_file(whole, a.body.data(), a.body.size())) return Fetched::Failed;
            Image picture = load_image(whole.string());
            std::error_code ec;
            fs::remove(whole, ec);
            if (picture.empty()) continue;
            if (const int longest = std::max(picture.w, picture.h); longest > k.longest)
                picture = fit_inside(picture, picture.w * k.longest / longest, picture.h * k.longest / longest);
            // Never overwrite images from the previous match.
            const std::string mark = other ? "-id" + std::to_string(id) : "";
            const std::string file = std::string(k.file) + mark + name.substr(std::string(k.file).size()) + ".png";
            if (!save_png((out / file).string(), picture)) return Fetched::Failed;
            if (k.file == kLaunchBoxLogo) found["logo"] = file, found["region"] = region;
            else found["pictures"][name] = file, found["urls"][name] = best;
            ++taken;
        }
    }
    return done(found["logo"].is_string() || !found["pictures"].obj().empty() ? "matched" : "no_pictures");
}

Fetched list_one(const fs::path& out, const std::string& key) {
    if (key.empty()) return Fetched::Refused;
    Json found;
    try {
        found = Json::parse(read_text(out / "iidb.json"));
    } catch (const std::exception&) {
        return Fetched::Failed;
    }
    const int64_t parent = found["parent"]["id"].as_int();
    if (parent <= 0) return Fetched::Done;
    Fetched failed = Fetched::Failed;
    Json gallery = list_gallery(parent, key, out, found["media"], failed);
    if (!gallery.is_object()) return failed;
    found["gallery"] = std::move(gallery);
    const std::string text = found.dump(2) + "\n";
    return write_file(out / "iidb.json", text.data(), text.size()) ? Fetched::Done : Fetched::Failed;
}

Fetched get_one(const fs::path& out, int64_t id) {
    Json found;
    try {
        found = Json::parse(read_text(out / "iidb.json"));
    } catch (const std::exception&) {
        return Fetched::Failed;
    }
    for (const auto& [slot, items] : found["gallery"].obj())
        for (const Json& item : items.arr()) {
            if (item["id"].as_int() != id) continue;
            const std::string url = item["url"].str_or(""), name = slot + "-id" + std::to_string(id);
            if (!is_asset(url)) return Fetched::Failed;
            std::error_code ec;
            if (found["media"][name]["file"].is_string() && fs::exists(out / found["media"][name]["file"].str_or("-"), ec)) return Fetched::Done;
            const Answer a = request(url, "", "");
            if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
            if (a.code != 200 || a.body.empty()) return Fetched::Failed;
            const std::string file = keep_asset(out, name, url, item["mime_type"].str_or(""), a.body);
            if (file.empty()) return Fetched::Failed;
            Json kept = Json::object();
            kept["id"] = id, kept["revision"] = item["revision"].str_or(""), kept["file"] = file, kept["url"] = url, kept["type"] = slot;
            for (const char* fact : {"display_name", "region", "resolution"})
                if (item[fact].is_string()) kept[fact] = item[fact].str_or("");
            if (item["duration_ms"].is_number()) kept["duration_ms"] = item["duration_ms"].as_int();
            found["media"][name] = kept;
            fs::remove(out / item["thumb"].str_or("-"), ec);
            const std::string text = found.dump(2) + "\n";
            return write_file(out / "iidb.json", text.data(), text.size()) ? Fetched::Done : Fetched::Failed;
        }
    return Fetched::Failed;
}

// Search results don't include thumbnails, those are requested one by one (box_one).
Fetched find_games(const std::string& name, const fs::path& out, const std::string& key) {
    if (key.empty()) return Fetched::Refused;
    const Answer a = request(std::string(kApi) + "/search/parents?limit=" + std::to_string(kFoundMost) + "&q=" + escaped(name), key, "");
    if (a.code == 401 || a.code == 403) return Fetched::Refused;
    if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
    Json found = Json::object();
    found["query"] = name, found["games"] = Json::array();
    std::vector<std::string> boxes;
    if (a.code == 200) try {
            const Json answer = Json::parse(a.body);
            for (const Json& r : answer["results"].is_array() ? answer["results"].arr() : Json::Array{}) {
                Json one = Json::object();
                one["id"] = r["parent_id"].as_int(), one["name"] = r["name"].str_or(""), one["platform"] = r["primary_platform"].str_or("");
                one["more"] = r["extra_platforms"].as_int(), one["year"] = r["initial_release_year"].as_int();
                one["media"] = r["asset_count"].as_int(-1);
                if (const std::string box = r["boxart_url"].str_or(""); is_asset(box)) one["box"] = box;
                if (one["id"].as_int() <= 0 || one["name"].str_or("").empty()) continue;
                boxes.push_back(std::to_string(one["id"].as_int()) + ".png");
                found["games"].push(one);
            }
        } catch (const std::exception&) {
            return Fetched::Failed;
        }
    // Only keep the box art of the last search.
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator it(out, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".png" && std::find(boxes.begin(), boxes.end(), it->path().filename().string()) == boxes.end()) old.push_back(it->path());
    for (const fs::path& p : old) fs::remove(p, ec);
    return save_json(out / kMediaFoundFile, found) ? Fetched::Done : Fetched::Failed;
}

Fetched box_one(const fs::path& out, int64_t id) {
    const Json found = json_of(out / kMediaFoundFile);
    for (const Json& g : found["games"].is_array() ? found["games"].arr() : Json::Array{}) {
        if (g["id"].as_int() != id) continue;
        const std::string url = g["box"].str_or("");
        if (!is_asset(url)) return Fetched::Failed;
        const Answer a = request(url, "", "");
        if (a.code != 200) return a.code == 0 || a.code == 429 || a.code >= 500 ? Fetched::Offline : Fetched::Failed;
        const Image p = picture_of(a.body);
        return !p.empty() && save_png((out / (std::to_string(id) + ".png")).string(), shrunk(p, kTileLongest)) ? Fetched::Done : Fetched::Failed;
    }
    return Fetched::Failed;
}

// iiDB lists apps together with games, so only accept the same name on a platform that has apps.
// "Play Store" also matches "Google Play Store", but only if it's the only one.
int64_t app_in(const Json& results, const std::string& title) {
    constexpr size_t kLeastPartial = 9;
    const std::string key = title_key(title);
    int64_t partial = 0;
    int partials = 0;
    for (const Json& r : results.is_array() ? results.arr() : Json::Array{}) {
        const std::string platforms = r["platform_list"].str_or(""), name = title_key(r["name"].str_or(""));
        if (key.empty() || !r["asset_count"].as_int() || (platforms.find("Android") == std::string::npos && platforms.find("iOS") == std::string::npos)) continue;
        if (name == key) return r["parent_id"].as_int();
        if (key.size() >= kLeastPartial && name.ends_with(key)) partial = r["parent_id"].as_int(), ++partials;
    }
    return partials == 1 ? partial : 0;
}

// chosen: see fetch_iidb.
Fetched fetch_app(const std::string& title, const fs::path& out, const std::string& key, int64_t chosen) {
    if (key.empty()) return Fetched::Refused;
    Fetched failed = Fetched::Done;
    auto answer = [&](const Answer& a) -> Json {
        if (a.code == 401 || a.code == 403) failed = Fetched::Refused;
        else if (a.code == 0 || a.code == 429 || a.code >= 500) failed = Fetched::Offline;
        if (a.code != 200) return {};
        try {
            return Json::parse(a.body);
        } catch (const std::exception&) {
            return failed = Fetched::Failed, Json();
        }
    };
    const Json last = json_of(out / "iidb.json");
    if (chosen < 0 && last["by"].str_or("") == kByPlayer) chosen = last["parent"]["id"].as_int();
    Json found = Json::object();
    found["service"] = "iidb", found["version"] = kMediaVersion, found["app_version"] = kMediaAppVersion, found["title"] = title;
    found["media"] = Json::object();
    int64_t parent = std::max<int64_t>(0, chosen);
    if (!parent) parent = app_in(answer(request(std::string(kApi) + "/search/parents?limit=20&q=" + escaped(title), key, ""))["results"], title);
    if (failed != Fetched::Done) return failed;
    found["status"] = parent ? "matched" : "not_found";
    std::vector<std::string> own, old;
    if (parent) {
        Json body = Json::object();
        body["parent_id"] = parent, body["artwork"] = "recommended", body["candidates_per_slot"] = 1, body["preferred_artwork_console"] = "android";
        body["slots"] = Json::array(), body["include"] = Json::array();
        for (const char* slot : {"banner", "hero", "logo", "icon"}) body["slots"].push(slot);
        body["include"].push("asset_metadata");
        const Json r = answer(request(std::string(kApi) + "/resolve", key, body.dump()));
        if (failed != Fetched::Done) return failed;
        found["by"] = chosen > 0 ? kByPlayer : "title";
        found["parent"]["id"] = parent, found["parent"]["name"] = r["match"]["parent"]["name"].str_or("");
        for (const char* slot : {"banner", "hero", "logo", "icon"}) {
            const Json& items = r["artwork"][slot];
            if (!items.is_array() || !items.size() || (slot == std::string_view("hero") && std::as_const(found)["media"]["banner"].is_object())) continue;
            const Json& item = items.arr().front();
            const std::string url = item["url"].str_or(""), file = std::string(slot) + "-id" + std::to_string(item["id"].as_int()) + ".png";
            if (!is_asset(url)) continue;
            std::error_code ec;
            if (!fs::exists(out / file, ec)) {
                const Answer a = request(url, "", "");
                if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
                const Image p = a.code == 200 ? picture_of(a.body) : Image();
                if (p.empty() || !save_png((out / file).string(), shrunk(p, kTileLongest))) continue;
            }
            Json kept = Json::object();
            kept["id"] = item["id"].as_int(), kept["revision"] = item["revision"].str_or(""), kept["file"] = file, kept["url"] = url;
            found["media"][slot] = kept, own.push_back(file);
        }
    }
    // The gallery belongs to the match. Another one leaves its files, the player may be using them.
    const bool same = last["parent"]["id"].as_int() == parent;
    for (const auto& [name, kept] : last["media"].obj())
        if (!same) old.push_back(kept["file"].str_or(""));
        else if (name.find("-id") != std::string::npos) found["media"][name] = kept, own.push_back(kept["file"].str_or(""));
    if (same && last["gallery"].is_object()) found["gallery"] = last["gallery"];
    leave(out, old, own);
    return save_json(out / "iidb.json", found) ? Fetched::Done : Fetched::Failed;
}

Fetched fetch_picture(const std::string& url, const fs::path& out) {
    if (!is_asset(url) && url.rfind(std::string(kLaunchBoxImages), 0) != 0) return Fetched::Refused;
    const Answer a = request(url, "", "");
    if (a.code == 0 || a.code == 429 || a.code >= 500) return Fetched::Offline;
    if (a.code != 200 || a.body.empty()) return Fetched::Failed;
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    if (picture_extension(url) == ".gif") return write_file(out, a.body.data(), a.body.size()) ? Fetched::Done : Fetched::Failed;
    const Image picture = picture_of(a.body);
    if (picture.empty()) return Fetched::Failed;
    // stb reads the format from the contents, so the extension doesn't have to match
    const bool webp = a.body.compare(0, 4, "RIFF") == 0;
    return (webp ? save_png(out.string(), picture) : write_file(out, a.body.data(), a.body.size())) ? Fetched::Done : Fetched::Failed;
}

}  // namespace
}  // namespace catui

int main(int argc, char** argv) {
    using namespace catui;
    const char* key = std::getenv(kMediaKeyVariable);
    find_certificates();
    curl_global_init(CURL_GLOBAL_DEFAULT);
    if (argc == 4 && std::string(argv[1]) == kMediaGet) return int(get_one(argv[2], std::strtoll(argv[3], nullptr, 10)));
    if (argc == 3 && std::string(argv[1]) == kMediaGallery) return int(list_one(argv[2], key ? key : ""));
    if (argc == 4 && std::string(argv[1]) == kMediaFind) return int(find_games(argv[2], argv[3], key ? key : ""));
    if ((argc == 4 || argc == 5) && std::string(argv[1]) == kMediaApp) return int(fetch_app(argv[2], argv[3], key ? key : "", argc == 5 ? std::strtoll(argv[4], nullptr, 10) : -1));
    if (argc == 4 && std::string(argv[1]) == kMediaFile) return int(download_file(argv[2], argv[3]));
    if (argc == 4 && std::string(argv[1]) == kMediaPicture) return int(fetch_picture(argv[2], argv[3]));
    if (argc == 4 && std::string(argv[1]) == kMediaHeaders) return int(download_file(argv[2], argv[3], true));
    if (argc == 4 && std::string(argv[1]) == kMediaBox) return int(box_one(argv[2], std::strtoll(argv[3], nullptr, 10)));
    const std::string service = argc == 6 || (argc == 7 && std::string(argv[1]) == "iidb") ? argv[1] : "";
    if (service != "iidb" && service != "launchbox")
        return std::fprintf(stderr, "catui_media iidb|launchbox console game name folder [id]   (the key of iiDB in %s)\n"
                                    "catui_media gallery folder   (the key as above)\ncatui_media get folder id\n"
                                    "catui_media find name folder   (the key as above)\ncatui_media box folder id\n"
                                    "catui_media app title folder [id]   (the key as above)\ncatui_media file url out\ncatui_media picture url out\ncatui_media headers url out\n", kMediaKeyVariable), int(Fetched::Failed);
    if (service == "launchbox") return int(fetch_launchbox(argv[2], argv[4], argv[5]));
    return int(fetch_iidb(argv[2], argv[3], argv[4], argv[5], key ? key : "", argc == 7 ? std::strtoll(argv[6], nullptr, 10) : -1));
}
