// Implements `catui_party <server> achievements`, the requests of library/achievements. Each line is a
// JSON object with "id", "url", "agent" and "post" or "file" (where to save the response). Prints
// "<id> <status> <body>" as they finish, with status -2 if there was no response.
// When stdin is closed it still sends what it was asked, so an achievement isn't lost by quitting.
#include <curl/curl.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/json.hpp"

namespace {

constexpr int kThreads = 4;
constexpr size_t kLargest = 32u << 20;
constexpr int kNoResponse = -2;  // RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR, rc_client tries again.

struct Request {
    int id = 0;
    std::string url, post, agent, file;
};

std::mutex lock;
std::condition_variable came;
std::deque<Request> waiting;
bool closed = false;

size_t keep(char* data, size_t one, size_t n, void* to) {
    auto& body = *static_cast<std::string*>(to);
    return body.size() + one * n > kLargest ? 0 : (body.append(data, one * n), one * n);
}

bool save(const std::string& body, const std::string& file) {
    const std::filesystem::path to(std::u8string(file.begin(), file.end())), part(std::u8string(file.begin(), file.end()) + u8".part");
    std::error_code ec;
    std::filesystem::create_directories(to.parent_path(), ec);
#ifdef _WIN32
    FILE* f = _wfopen(part.c_str(), L"wb");
#else
    FILE* f = std::fopen(part.c_str(), "wb");
#endif
    if (!f) return false;
    const bool whole = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0 || !whole) return std::filesystem::remove(part, ec), false;
    std::filesystem::rename(part, to, ec);
    return !ec;
}

void answer(const Request& r) {
    std::string body;
    CURL* curl = curl_easy_init();
    curl_easy_setopt(curl, CURLOPT_URL, r.url.c_str());
    if (!r.post.empty()) curl_easy_setopt(curl, CURLOPT_POSTFIELDS, r.post.c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, r.agent.c_str());
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, keep);
    long status = 0;
    if (curl_easy_perform(curl) == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    else status = kNoResponse, body.clear();
    curl_easy_cleanup(curl);
    if (!r.file.empty()) {
        if (status == 200 && !save(body, r.file)) status = kNoResponse;
        body.clear();
    }
    // line breaks never mean anything in JSON outside of a string, where they are escaped
    std::replace_if(body.begin(), body.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');
    const std::string line = std::to_string(r.id) + " " + std::to_string(status) + " " + body + "\n";
    const std::lock_guard hold(lock);
    std::fwrite(line.data(), 1, line.size(), stdout), std::fflush(stdout);
}

void work() {
    for (;;) {
        std::unique_lock hold(lock);
        came.wait(hold, [] { return closed || !waiting.empty(); });
        if (waiting.empty()) return;
        const Request next = std::move(waiting.front());
        waiting.pop_front();
        hold.unlock();
        answer(next);
    }
}

}  // namespace

int achievements_main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) threads.emplace_back(work);
    for (std::string line; std::getline(std::cin, line);) try {
            const catui::Json j = catui::Json::parse(line);
            if (!j["url"].is_string()) continue;
            const std::lock_guard hold(lock);
            waiting.push_back({int(j["id"].as_int()), j["url"].as_string(), j["post"].str_or(""), j["agent"].str_or("CATui"), j["file"].str_or("")});
            came.notify_one();
        } catch (const std::exception&) {}
    {
        const std::lock_guard hold(lock);
        // pictures can be downloaded again
        std::erase_if(waiting, [](const Request& r) { return !r.file.empty(); });
        closed = true;
    }
    came.notify_all();
    for (std::thread& t : threads) t.join();
    return 0;
}
