// Checks if the server has used up its daily quota. Cloudflare then replies with its own error page
// (1027) until midnight UTC. Used by catui_party when a connection fails without a reason.
#pragma once
#include <curl/curl.h>

#include <string>

namespace catui {

inline bool says_spent(long status, const std::string& body) { return status >= 400 && (body.find("1027") != std::string::npos || body.find("\"spent\"") != std::string::npos); }

inline bool server_spent(std::string base) {
    if (base.rfind("ws", 0) == 0) base = "http" + base.substr(2);
    CURL* curl = curl_easy_init();
    std::string got;
    long status = 0;
    curl_easy_setopt(curl, CURLOPT_URL, (base + "/").c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 6L);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &got);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](char* data, size_t one, size_t n, void* to) -> size_t {
        auto& all = *static_cast<std::string*>(to);
        return all.size() + one * n > 64 * 1024 ? 0 : (all.append(data, one * n), one * n);
    });
    curl_easy_perform(curl), curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    return says_spent(status, got);
}

}  // namespace catui
