// Implements `catui_party <server> account`. Reads requests as one JSON object per line and prints
// the replies. The first line is the session key. This lives outside CATui because everything here
// blocks: the network, the password hashing (hash.hpp) and waiting for the browser.
// {"type":"open","url","app"} asks CATui to open the Discord page, in the app of Discord if it can (app). The result comes back through a local
// HTTP server that only runs while waiting for it. Exits when stdin is closed.
#include <curl/curl.h>

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <random>
#include <thread>

#include "core/hash.hpp"
#include "core/json.hpp"
#include "core/spent.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

using catui::Json;

#ifdef _WIN32
using Socket = SOCKET;
void shut(Socket s) { closesocket(s); }
int ready(Socket s, int ms) {
    WSAPOLLFD one{s, POLLIN, 0};
    return WSAPoll(&one, 1, ms);
}
#else
using Socket = int;
void shut(Socket s) { ::close(s); }
int ready(Socket s, int ms) {
    pollfd one{s, POLLIN, 0};
    return ::poll(&one, 1, ms);
}
#endif

constexpr int kRounds = 600'000;  // PBKDF2 rounds, about half a second.
constexpr int kBrowser = 5 * 60;

std::mutex lock;
std::condition_variable came;
std::deque<std::string> lines;

void say(const Json& j) { std::fputs((j.dump() + "\n").c_str(), stdout), std::fflush(stdout); }
Json failed(const char* error) {
    Json j = Json::object();
    j["error"] = error;
    return j;
}
std::string chance(size_t n) {
    std::random_device from;
    std::string out;
    while (out.size() < n) out += "0123456789abcdef"[from() & 15];
    return out;
}

std::string proof_of(const std::string& name, const std::string& password) { return catui::hex(catui::slow_hash(password, "catui account " + name, kRounds)); }

Json post(const std::string& base, const std::string& key, const std::string& what, const Json& body) {
    CURL* curl = curl_easy_init();
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
    if (!key.empty()) headers = curl_slist_append(headers, ("X-Key: " + key).c_str());
    const std::string url = base + "/v1/account/" + what, text = body.dump();
    std::string got;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, text.c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &got);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](char* data, size_t one, size_t n, void* to) -> size_t {
        auto& all = *static_cast<std::string*>(to);
        return all.size() + one * n > 64 * 1024 ? 0 : (all.append(data, one * n), one * n);
    });
    const bool there = curl_easy_perform(curl) == CURLE_OK;
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers), curl_easy_cleanup(curl);
    if (!there) return failed("offline");
    if (catui::says_spent(status, got)) return failed("spent");
    try {
        const Json j = Json::parse(got);
        if (j.is_object()) return j;
    } catch (const std::exception&) {}
    return failed("offline");
}

// Values are never URL-encoded.
std::string part(const std::string& line, const std::string& name) {
    const size_t to = line.find(' ', 4);
    for (const char* before : {"?", "&"})
        if (const size_t at = line.find(before + name + "="); at != std::string::npos && at < to) {
            const size_t from = at + name.size() + 2;
            return line.substr(from, line.find_first_of("& ", from) - from);
        }
    return "";
}

#ifdef __ANDROID__
// The same page in the app of Discord, where the player is already signed in. Our server sends to the page of
// Discord, and the app only takes the address of that one.
std::string page_of_app(const std::string& url) {
    CURL* curl = curl_easy_init();
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](char*, size_t one, size_t n, void*) { return one * n; });
    const char* to = nullptr;
    if (curl_easy_perform(curl) == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &to);
    const std::string site = "https://discord.com", page = to ? to : "";
    curl_easy_cleanup(curl);
    return page.rfind(site + "/oauth2/authorize?", 0) == 0 ? "discord://action" + page.substr(site.size()) : "";
}
// Goes back to CATui, which has an entry for this address (AndroidManifest.xml). The link is for browsers that
// don't go by themselves.
constexpr const char* kBack = "<p><a style=\"color:#86d11f\" href=\"catui://back\">CATui</a></p><script>location.href='catui://back'</script>";
#else
std::string page_of_app(const std::string&) { return ""; }
constexpr const char* kBack = "";
#endif

// Opens the Discord page and waits for the redirect. Returns {grant, verifier} or {error}.
Json browse(const std::string& base, bool portuguese) {
    const Socket door = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET, at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof at;
    if (bind(door, reinterpret_cast<sockaddr*>(&at), sizeof at) || listen(door, 4) || getsockname(door, reinterpret_cast<sockaddr*>(&at), &size)) return shut(door), failed("offline");
    const std::string nonce = chance(32), verifier = chance(64);
    Json open = Json::object();
    open["type"] = "open";
    open["url"] = base + "/v1/discord?port=" + std::to_string(ntohs(at.sin_port)) + "&nonce=" + nonce + "&challenge=" + catui::hex(catui::sha256(verifier));
    open["app"] = page_of_app(open["url"].str_or(""));
    say(open);
    Json out = failed("late");
    for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(kBrowser); std::chrono::steady_clock::now() < until;) {
        if (ready(door, 1000) <= 0) continue;
        const Socket one = accept(door, nullptr, nullptr);
        std::string asked;
        char some[2048];
        while (asked.find("\r\n\r\n") == std::string::npos && asked.size() < 16 * 1024 && ready(one, 3000) > 0) {
            const auto n = recv(one, some, sizeof some, 0);
            if (n <= 0) break;
            asked.append(some, size_t(n));
        }
        asked = asked.substr(0, asked.find("\r\n"));
        // Browsers also request things like favicon.ico.
        const bool ours = asked.rfind("GET /?", 0) == 0 && part(asked, "nonce") == nonce;
        const std::string grant = ours ? part(asked, "grant") : "";
        const char* title = !grant.empty() ? (portuguese ? "Pronto!" : "All set!") : portuguese ? "N\xc3\xa3o deu" : "It did not work";
        const std::string page = std::string("<!doctype html><meta charset=utf-8><title>CATui</title><style>body{background:#15171d;color:#fffaf0;font:20px monospace;display:grid;place-content:center;height:90vh;"
                                             "text-align:center}h1{color:#86d11f}</style><h1>") + title + "</h1><p>" + (portuguese ? "Pode fechar esta aba e voltar pro CATui." : "You can close this tab and go back to CATui.") + "</p>" + kBack;
        const std::string answer = ours ? "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: " + std::to_string(page.size()) + "\r\n\r\n" + page
                                        : "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
        send(one, answer.data(), int(answer.size()), 0);
        shut(one);
        if (!ours) continue;
        if (!grant.empty()) out = Json::object(), out["grant"] = grant, out["verifier"] = verifier;
        else out = failed(part(asked, "error") == "denied" ? "denied" : "discord");
        break;
    }
    return shut(door), out;
}

}  // namespace

int account_main(const std::string& server) {
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    curl_global_init(CURL_GLOBAL_DEFAULT);
    const std::string base = server.rfind("ws", 0) == 0 ? "http" + server.substr(2) : server;
    std::thread([] {
        for (std::string line; std::getline(std::cin, line);) {
            const std::lock_guard hold(lock);
            lines.push_back(line), came.notify_one();
        }
        std::_Exit(0);
    }).detach();
    auto next = [] {
        std::unique_lock hold(lock);
        came.wait(hold, [] { return !lines.empty(); });
        std::string line = std::move(lines.front());
        lines.pop_front();
        try {
            return Json::parse(line);
        } catch (const std::exception&) {
            return Json::object();
        }
    };
    const std::string key = next()["key"].str_or("");
    for (Json kept = Json::object();;) {  // Holds the Discord grant while the user picks a name.
        const Json asked = next();
        const std::string what = asked["do"].str_or(""), name = asked["name"].str_or("");
        Json body = Json::object(), answer;
        if (!name.empty()) body["name"] = name;
        if (what == "password") {
            if (const std::string old = asked["old"].str_or(""); !old.empty()) body["old"] = proof_of(name, old);
            body["proof"] = proof_of(name, asked["password"].str_or(""));
            if (asked["browser"].as_bool()) kept = browse(base, asked["portuguese"].as_bool()), body["grant"] = kept["grant"], body["verifier"] = kept["verifier"];
            answer = !kept["error"].is_null() ? kept : post(base, key, what, body);
        } else if (what == "register" || what == "enter" || what == "recover") {
            body["proof"] = proof_of(name, asked["password"].str_or(""));
            if (what == "recover") body["recovery"] = asked["recovery"].str_or("");
            answer = post(base, key, what, body);
        } else if (what == "forget") {
            if (asked["browser"].as_bool()) kept = browse(base, asked["portuguese"].as_bool()), body["grant"] = kept["grant"], body["verifier"] = kept["verifier"];
            else body["proof"] = proof_of(name, asked["password"].str_or(""));
            answer = !kept["error"].is_null() ? kept : post(base, key, what, body);
        } else if (what == "rename") {
            const std::string to = asked["to"].str_or(""), password = asked["password"].str_or("");
            body["name"] = to;
            if (asked["browser"].as_bool()) kept = browse(base, asked["portuguese"].as_bool()), body["grant"] = kept["grant"], body["verifier"] = kept["verifier"];
            else body["proof"] = proof_of(name, password), body["renewed"] = proof_of(to, password);
            answer = !kept["error"].is_null() ? kept : post(base, key, what, body);
        } else if (what == "leave" || what == "untie") answer = post(base, key, what, body);
        else if (what == "discord" || what == "name") {
            // Check the password before opening the browser.
            const std::string password = asked["password"].str_or("");
            Json no = Json::object();
            if (!password.empty()) body["proof"] = proof_of(name, password), no = post(base, key, "prove", body);
            if (what == "discord" && no["error"].is_null()) kept = browse(base, asked["portuguese"].as_bool());
            if (!no["error"].is_null()) answer = no;
            else if (!kept["error"].is_null()) answer = kept;
            else body["grant"] = kept["grant"], body["verifier"] = kept["verifier"], answer = post(base, key, "discord", body);
        } else continue;
        answer["type"] = "answer", answer["did"] = what;
        say(answer);
    }
}
