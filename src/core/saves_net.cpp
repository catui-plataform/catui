// Implements `catui_party <server> saves`: the saves kept in the account (src/saves.js of catui-server),
// for ui/cloud_saves. Reads requests as one JSON object per line and prints one reply for each, in order.
// The first line is the session key. Exits when stdin is closed.
//
//   {"do":"list"}                                    {"did":"list","saves":[...],"used","most"}
//   {"do":"put","name","file","hash","base","time","device"}  {"did":"put","name","save"}
//   {"do":"get","name","hash","file"}                {"did":"get","name"}, written to the file
//
// All of them have "error" instead if it failed: one of the server, or offline, damaged.
#include <curl/curl.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#ifndef _WIN32
#include <csignal>
#endif

#include "core/hash.hpp"
#include "core/json.hpp"
#include "core/spent.hpp"

namespace {

using catui::Json;
namespace fs = std::filesystem;

std::string base64url(const std::string& data) {
    static constexpr char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    uint32_t held = 0;
    int bits = 0;
    for (const char c : data)
        for (held = held << 8 | uint8_t(c), bits += 8; bits >= 6;) bits -= 6, out += k[held >> bits & 63];
    if (bits) out += k[held << (6 - bits) & 63];
    return out;
}

fs::path path_of(const Json& j) {
    const std::string text = j.str_or("");
    return fs::path(std::u8string(text.begin(), text.end()));
}

struct Reply {
    long status = 0;
    std::string body;  // Unless it went to a file.
    std::string hash;
};

class Request {
public:
    Request(const std::string& url, const std::string& key) : curl_(curl_easy_init()) {
        header("X-Key: " + key);
        set(CURLOPT_URL, url.c_str()), set(CURLOPT_PROTOCOLS_STR, "http,https"), set(CURLOPT_USERAGENT, "CATui");
        // Files may take minutes, so only one that stopped is given up on.
        set(CURLOPT_CONNECTTIMEOUT, 8L), set(CURLOPT_LOW_SPEED_LIMIT, 200L), set(CURLOPT_LOW_SPEED_TIME, 20L);
    }
    ~Request() { curl_slist_free_all(headers_), curl_easy_cleanup(curl_); }
    template <class T>
    void set(CURLoption option, T value) { curl_easy_setopt(curl_, option, value); }
    void header(const std::string& line) { headers_ = curl_slist_append(headers_, line.c_str()); }
    // Returns false if the server wasn't reached. An answer that isn't 200 never goes to the file.
    bool run(Reply& reply, std::ofstream* file = nullptr) {
        struct To {
            CURL* curl;
            Reply& reply;
            std::ofstream* file;
            catui::Sha256 hash;
        } to{curl_, reply, file, {}};
        set(CURLOPT_HTTPHEADER, headers_), set(CURLOPT_WRITEDATA, &to);
        set(CURLOPT_WRITEFUNCTION, +[](char* data, size_t one, size_t n, void* user) -> size_t {
            To& to = *static_cast<To*>(user);
            const size_t size = one * n;
            long status = 0;
            curl_easy_getinfo(to.curl, CURLINFO_RESPONSE_CODE, &status);
            if (to.file && status == 200) return to.hash.add(data, size), to.file->write(data, std::streamsize(size)) ? size : 0;
            return to.reply.body.size() + size > 8 << 20 ? 0 : (to.reply.body.append(data, size), size);
        });
        const bool there = curl_easy_perform(curl_) == CURLE_OK;
        curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &reply.status), reply.hash = catui::hex(to.hash.end());
        return there;
    }

private:
    CURL* curl_;
    curl_slist* headers_ = nullptr;
};

Json failed(const char* error) {
    Json j = Json::object();
    return j["error"] = error, j;
}
Json answer_of(const Reply& reply) {
    if (catui::says_spent(reply.status, reply.body)) return failed("spent");
    try {
        const Json j = Json::parse(reply.body);
        if (j.is_object() && (reply.status == 200 || j["error"].is_string())) return j;
    } catch (const std::exception&) {}
    return failed("offline");
}

Json list(const std::string& base, const std::string& key) {
    Request one(base + "/v1/saves", key);
    one.set(CURLOPT_TIMEOUT, 20L);
    Reply reply;
    return one.run(reply) ? answer_of(reply) : failed("offline");
}

std::string address_of(const std::string& base, const std::string& name) { return base + "/v1/save/" + catui::hex(catui::sha256(name)).substr(0, 32); }

Json put(const std::string& base, const std::string& key, const Json& asked) {
    const fs::path file = path_of(asked["file"]);
    std::ifstream in(file, std::ios::binary);
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (!in || ec) return failed("damaged");
    Json told = Json::object();
    for (const char* what : {"name", "base", "hash", "time", "device"}) told[what] = asked[what];
    Request one(address_of(base, asked["name"].str_or("")), key);
    one.header("X-Save: " + base64url(told.dump())), one.header("Content-Type: application/octet-stream"), one.header("Expect:");
    one.set(CURLOPT_UPLOAD, 1L), one.set(CURLOPT_INFILESIZE_LARGE, curl_off_t(size)), one.set(CURLOPT_READDATA, &in);
    one.set(CURLOPT_READFUNCTION, +[](char* to, size_t each, size_t n, void* from) -> size_t {
        auto& in = *static_cast<std::ifstream*>(from);
        return in.read(to, std::streamsize(each * n)), size_t(in.gcount());
    });
    Reply reply;
    return one.run(reply) ? answer_of(reply) : failed("offline");
}

Json get(const std::string& base, const std::string& key, const Json& asked) {
    const fs::path file = path_of(asked["file"]);
    std::ofstream out(file, std::ios::binary);
    if (!out) return failed("damaged");
    Request one(address_of(base, asked["name"].str_or("")), key);
    Reply reply;
    if (!one.run(reply, &out)) return failed("offline");
    if (reply.status != 200) return answer_of(reply);
    return !out.flush() || reply.hash != asked["hash"].str_or("") ? failed("damaged") : Json::object();
}

}  // namespace

int saves_main(const std::string& server) {
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
    const std::string base = server.rfind("ws", 0) == 0 ? "http" + server.substr(2) : server;
    std::string key;
    for (std::string line; std::getline(std::cin, line);) try {
            const Json asked = Json::parse(line);
            if (key.empty()) {
                key = asked["key"].str_or("-");
                continue;
            }
            const std::string what = asked["do"].str_or("");
            Json answer = what == "list" ? list(base, key) : what == "put" ? put(base, key, asked) : what == "get" ? get(base, key, asked) : failed("damaged");
            answer["did"] = what, answer["name"] = asked["name"];
            std::fputs((answer.dump() + "\n").c_str(), stdout), std::fflush(stdout);
        } catch (const std::exception&) {}
    return 0;
}
