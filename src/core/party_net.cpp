// Implements `catui_party <server> <code|new|me|account|saves|achievements>`, the network side of core/party_link.
// Relays lines between stdin/stdout and the server's WebSocket. The first line is the session key.
// "me" receives messages and invites for the player instead of joining a party, and never gives up
// reconnecting.
// Extra messages sent to CATui:
//   {"type":"lost"}  disconnected, trying to rejoin the same party for two minutes ("me": forever)
//   {"type":"end","why":...}  exiting: none (no such party), full, often (rate limited), over
//   (session expired), spent (daily server limit, see spent.hpp) or offline
// Netplay lines are not JSON. <id> is a party member:
//   +<id>  open a direct connection, local network only (direct.hpp)
//   +<id>|far  same, but over the internet too
//   -  close all direct connections
//   %<id>|1 <ms>, %<id>|0  direct connection opened or closed
//   ~<id or *>|...  send through the server, reliable and in order
//   =<id>|...  send through the fastest path available
//   !<id>,<id>|...  send only directly, or not at all. Arrives as =<id>|
// Exits when stdin is closed. `account` is implemented in account_net.cpp and `achievements`
// in achievements_net.cpp.
#include <curl/curl.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "core/certificates.hpp"
#include "core/direct.hpp"
#include "core/json.hpp"
#include "core/spent.hpp"

int account_main(const std::string& server);
int saves_main(const std::string& server);
int achievements_main();

namespace {

using Clock = std::chrono::steady_clock;
constexpr size_t kLongest = 768 * 1024;  // Longest message from the server, an animation of a page.
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

CURLM* waiting = nullptr;
std::mutex lock;
std::string me;  // Last profile card we were given, sent again after reconnecting.
std::vector<std::string> words;
std::string key;
bool fresh = false, keyed = false;
std::atomic<bool> leaving = false;

void read_lines() {
    for (std::string line; std::getline(std::cin, line);) {
        const std::lock_guard hold(lock);
        if (!keyed) try {
                key = catui::Json::parse(line)["key"].str_or(""), keyed = true;
            } catch (const std::exception&) {}
        else if (line[0] == '{' && line.find("\"type\":\"me\"") != std::string::npos) me = line, fresh = true;
        else words.push_back(line);
        curl_multi_wakeup(waiting);
    }
    leaving = true;
    curl_multi_wakeup(waiting);
}

void say(const std::string& line) { std::fputs((line + "\n").c_str(), stdout), std::fflush(stdout); }
// Can't return normally, the reader thread is still running.
[[noreturn]] void end(const char* why) { say(std::string("{\"type\":\"end\",\"why\":\"") + why + "\"}"), std::_Exit(0); }

catui::Direct direct;

void rest(CURL* on, int ms) {
    curl_waitfd fd[2]{};
    unsigned n = 0;
    if (on && curl_easy_getinfo(on, CURLINFO_ACTIVESOCKET, &fd[0].fd) == CURLE_OK && fd[0].fd != CURL_SOCKET_BAD) fd[n++].events = CURL_WAIT_POLLIN;
    if (on && direct.socket() != catui::Direct::kNone) fd[n].fd = direct.socket(), fd[n++].events = CURL_WAIT_POLLIN;
    curl_multi_poll(waiting, fd, n, ms, nullptr);
}

bool send(CURL* curl, const std::string& text, unsigned flags = CURLWS_TEXT) {
    for (size_t at = 0, sent = 0; at < text.size() || flags == CURLWS_CLOSE; at += sent) {
        const CURLcode code = curl_ws_send(curl, text.data() + at, text.size() - at, &sent, 0, flags);
        if (flags == CURLWS_CLOSE) return code == CURLE_OK;
        if (code == CURLE_AGAIN) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        else if (code != CURLE_OK) return false;
    }
    return true;
}

std::vector<std::string> offers;

// Runs until the connection is closed. Returns true if the player left. code is set once the server
// sends it.
bool talk(CURL* curl, std::string& code) {
    auto heard = Clock::now(), asked = heard;
    std::string whole;
    bool greeted = false;
    {
        const std::lock_guard hold(lock);
        fresh = !me.empty();
    }
    while (!leaving) {
        std::vector<std::string> lines;
        {
            const std::lock_guard hold(lock);
            lines.swap(words);
            // a new picture has to arrive before its card
            if (fresh) lines.insert(greeted ? lines.end() : lines.begin(), me), greeted = true, fresh = false;
        }
        for (const std::string& line : lines) {
            const size_t bar = line.find('|');
            const std::string who = line.substr(1, bar == std::string::npos ? bar : bar - 1);
            if (line[0] == '+') direct.open(who, bar != std::string::npos);
            else if (line[0] == '-') direct.close();
            else if (line[0] == '=' && bar != std::string::npos) {
                if (!direct.send(who, line.substr(bar + 1)) && !send(curl, "~" + who + "|=" + line.substr(bar + 1))) return false;
            } else if (line[0] == '!' && bar != std::string::npos) {
                const std::string text = line.substr(bar + 1);
                for (size_t at = 0; at <= who.size();) {
                    const size_t end = std::min(who.find(',', at), who.size());
                    direct.send(who.substr(at, end - at), text), at = end + 1;
                }
            } else if (line[0] == '~' && bar != std::string::npos) {
                if (!send(curl, line.substr(0, bar + 1) + "." + line.substr(bar + 1))) return false;
            } else if (!send(curl, line)) return false;
        }
        const int again = direct.tick();
        if (!offers.empty()) {
            const std::vector<std::string> all = std::exchange(offers, {});
            for (const std::string& one : all)
                if (!send(curl, one)) return false;
        }
        if (since(asked) > 25) {
            if (!send(curl, "ping")) return false;
            asked = Clock::now();
        }
        if (since(heard) > 60) return false;
        char part[4096];
        size_t n = 0;
        const curl_ws_frame* frame = nullptr;
        const CURLcode got = curl_ws_recv(curl, part, sizeof part, &n, &frame);
        if (got == CURLE_AGAIN) {
            rest(curl, again);
            continue;
        }
        if (got != CURLE_OK || !frame || frame->flags & CURLWS_CLOSE) return false;
        heard = Clock::now();
        if (!(frame->flags & CURLWS_TEXT)) continue;
        whole.append(part, n);
        if (whole.size() > kLongest) return false;
        if (frame->bytesleft || frame->flags & CURLWS_CONT) continue;
        if (whole[0] == '~') {
            const size_t bar = whole.find('|');
            if (bar != std::string::npos && bar + 1 < whole.size()) {
                const std::string who = whole.substr(1, bar - 1), text = whole.substr(bar + 2);
                if (whole[bar + 1] == '!') direct.take_offer(who, text);
                else if (text.find('\n') == std::string::npos) say((whole[bar + 1] == '=' ? "=" : "~") + who + "|" + text);
            }
        } else if (whole != "pong") try {
                const catui::Json j = catui::Json::parse(whole);
                if (j["type"].str_or("") == "party") code = j["code"].str_or(code);
                say(j.dump());
            } catch (const std::exception&) {}
        whole.clear();
    }
    send(curl, "", CURLWS_CLOSE);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return std::fprintf(stderr, "catui_party server code|new|me|account|saves|achievements\n"), 2;
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY), _setmode(_fileno(stdout), _O_BINARY);
#endif
    catui::find_certificates();
    if (std::string(argv[2]) == "account") return account_main(argv[1]);
    if (std::string(argv[2]) == "saves") return saves_main(argv[1]);
    if (std::string(argv[2]) == "achievements") return achievements_main();
    curl_global_init(CURL_GLOBAL_DEFAULT);
    waiting = curl_multi_init();
    std::thread(read_lines).detach();
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    direct.offer = [](const std::string& id, const std::string& text) { offers.push_back("~" + id + "|!" + text); };
    direct.way = [](const std::string& id, bool up, int ms) { say("%" + id + "|" + (up ? "1 " + std::to_string(ms) : std::string("0"))); };
    direct.said = [](const std::string& id, const std::string& text) {
        if (text.find('\n') == std::string::npos) say("=" + id + "|" + text);
    };
    const std::string server = argv[1], asked = argv[2];
    const bool mine = asked == "me";
    curl_slist* headers = nullptr;
    for (;;) {
        {
            const std::lock_guard hold(lock);
            if (keyed && !key.empty()) headers = curl_slist_append(nullptr, ("X-Key: " + key).c_str());
            if (keyed || leaving) break;
        }
        rest(nullptr, 1000);
    }
    std::string code;
    Clock::time_point lost{};
    for (int tries = 0; !leaving; ++tries) {
        CURL* curl = curl_easy_init();
        const std::string url = server + (mine ? "/v1/me" : "/v1/party/" + (code.empty() ? asked : code));
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        // Use curl only for the WebSocket handshake.
        curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "ws,wss");
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "CATui");
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
        long status = 0;
        const bool in = curl_easy_perform(curl) == CURLE_OK;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        // Set by our server. Errors from Cloudflare itself don't have it.
        curl_header* why = nullptr;
        const bool said = curl_easy_header(curl, "X-CATui", 0, CURLH_HEADER, -1, &why) == CURLHE_OK;
        const bool spent = !in && status >= 429 && (said ? std::string(why->value) == "spent" : catui::server_spent(server));
        const bool was_in = !code.empty(), left = in && talk(curl, code);
        curl_easy_cleanup(curl);
        direct.close();
        if (left) break;
        if (in) tries = 0;
        if (!in && status == 401) end("over");
        if (mine && in) say("{\"type\":\"lost\"}");
        if (!mine) {
            if (in && code.empty()) end("offline");
            if (in) lost = Clock::now(), say("{\"type\":\"lost\"}");
            else if (spent) end("spent");
            else if (status == 404) end("none");
            else if (status == 409) end("full");
            else if (!was_in) end(status == 429 ? "often" : "offline");
            if (since(lost) > 120) end("offline");
        }
        // Random delay, so clients don't all reconnect at the same time.
        const auto until = Clock::now() + std::chrono::milliseconds(std::min(1 << std::min(tries, 6), mine ? 60 : 10) * (700 + int(std::random_device{}() % 600)));
        while (!leaving && Clock::now() < until) rest(nullptr, 1000);
    }
    std::_Exit(0);
}
