// Direct UDP connection between party members, used only by catui_party. The server relays an offer
// with candidate addresses and a token for each peer. Both sides then send packets to every address
// until one gets through (UDP hole punching). Packets are only accepted with the right token, which
// is exchanged over TLS. Lost packets are not resent, netplay handles that. If no path is found,
// traffic keeps going through the server.
// Connecting over the internet reveals the player's IP address, so that is only done for peers
// opened with `far`. For everyone else we only exchange private network addresses.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#undef near
#undef far
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace catui {

class Direct {
public:
    using Clock = std::chrono::steady_clock;
#ifdef _WIN32
    using Socket = SOCKET;
    static constexpr Socket kNone = INVALID_SOCKET;
#else
    using Socket = int;
    static constexpr Socket kNone = -1;
#endif
    // Called with offers to relay, connection changes and received data.
    std::function<void(const std::string& id, const std::string& offer)> offer;
    std::function<void(const std::string& id, bool up, int ms)> way;
    std::function<void(const std::string& id, const std::string& text)> said;

    ~Direct() { close(); }
    Socket socket() const { return socket_; }

    void open(const std::string& id, bool far) {
        // "off" disables it, "here" limits it to the local network. Used by the tests.
        const char* const how = std::getenv("CATUI_DIRECT");
        if (id.empty() || (how && std::string(how) == "off")) return;
        if (socket_ == kNone && !start()) return;
        if (far && !std::exchange(asked_outside_, true) && (!how || std::string(how) != "here")) ask();
        const auto [it, fresh] = peers_.try_emplace(id);
        if (fresh) it->second.mine = chance(), it->second.since = Clock::now();
        if (std::exchange(it->second.far, far) != far) it->second.since = Clock::now();
        offer(id, offered(it->second));
    }
    void drop(const std::string& id) { peers_.erase(id); }
    void close() {
        peers_.clear(), outside_.clear();
        if (socket_ != kNone) shut(socket_);
        socket_ = kNone, asked_outside_ = false;
    }

    // "<token> <address>#<port>,..."
    void take_offer(const std::string& id, const std::string& text) {
        if (socket_ == kNone) return;
        const size_t space = text.find(' ');
        if (space != 16) return;
        const auto [it, fresh] = peers_.try_emplace(id);
        Peer& p = it->second;
        if (fresh) p.mine = chance();
        const uint64_t token = std::strtoull(text.substr(0, 16).c_str(), nullptr, 16);
        // The peer reconnected, so the old state is no longer valid.
        if (p.theirs && p.theirs != token) {
            p.doors.clear();
            if (std::exchange(p.up, false)) way(id, false, 0);
        }
        const bool anew = p.theirs != token;
        p.theirs = token;
        for (size_t at = space + 1; at < text.size() && p.doors.size() < kDoors;) {
            const size_t end = std::min(text.find(',', at), text.size()), mark = text.find('#', at);
            Address a;
            if (mark < end && parse(text.substr(at, mark - at), std::atoi(text.c_str() + mark + 1), a)) add(p, a);
            at = end + 1;
        }
        p.since = Clock::now();
        // The peer may not have been ready for our first offer, so send it again.
        if (anew) offer(id, offered(p));
    }

    // Returns false if there is no direct path right now.
    bool send(const std::string& id, const std::string& text) {
        const auto it = peers_.find(id);
        if (it == peers_.end() || !it->second.up) return false;
        packet(it->second, it->second.at, 'D', text.data(), text.size());
        return true;
    }

    // Handles incoming packets and pending probes. Returns the number of ms until the next call.
    int tick() {
        if (socket_ == kNone) return 5000;
        receive();
        const auto now = Clock::now();
        if (std::string found; take_outside(found)) {
            outside_ = found;
            for (auto& [id, p] : peers_) offer(id, offered(p));
        }
        for (auto& [id, p] : peers_) {
            if (p.up && now - p.heard > std::chrono::milliseconds(2500)) p.up = false, p.since = now, way(id, false, 0);
            const bool early = now - p.since < std::chrono::seconds(12);
            if (!p.theirs || now - p.knocked < std::chrono::milliseconds(p.up ? 400 : early ? 120 : 3000)) continue;
            p.knocked = now;
            const int64_t t = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
            if (p.up && now - p.since > std::chrono::seconds(6)) packet(p, p.at, 'P', &t, sizeof t);
            else
                for (const Address& a : p.doors) if (p.far || at_home(a)) packet(p, a, 'P', &t, sizeof t);
        }
        return peers_.empty() ? 5000 : 60;
    }

private:
    static constexpr size_t kDoors = 14;
    struct Address {
        sockaddr_storage at{};
        socklen_t size = 0;
        bool operator==(const Address& o) const { return size == o.size && std::memcmp(&at, &o.at, size) == 0; }
    };
    struct Peer {
        // mine is the token we expect from the peer, theirs is the one we send.
        uint64_t mine = 0, theirs = 0;
        std::vector<Address> doors;
        Address at;
        bool up = false, far = false;
        float ms = 0;
        Clock::time_point since{}, heard{}, knocked{};
    };

    static void shut(Socket s) {
#ifdef _WIN32
        closesocket(s);
#else
        ::close(s);
#endif
    }
    static uint64_t chance() {
        std::random_device from;
        uint64_t n = 0;
        while (!n) n = uint64_t(from()) << 32 | from();
        return n;
    }
    static void add(Peer& p, const Address& a) {
        if (p.doors.size() < kDoors && std::find(p.doors.begin(), p.doors.end(), a) == p.doors.end()) p.doors.push_back(a);
    }
    // Private addresses don't reveal anything about the location.
    static bool at_home(const Address& a) {
        const uint8_t* v = nullptr;
        if (a.at.ss_family == AF_INET) v = reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in*>(&a.at)->sin_addr);
        else if (a.at.ss_family == AF_INET6) {
            const uint8_t* six = reinterpret_cast<const sockaddr_in6*>(&a.at)->sin6_addr.s6_addr;
            // Prefix of IPv4-mapped IPv6 addresses.
            static constexpr uint8_t kFour[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
            if (std::memcmp(six, kFour, 12) != 0) return (six[0] & 0xfe) == 0xfc || (six[0] == 0xfe && (six[1] & 0xc0) == 0x80);
            v = six + 12;
        } else return false;
        return v[0] == 127 || v[0] == 10 || (v[0] == 172 && (v[1] & 0xf0) == 16) || (v[0] == 192 && v[1] == 168) || (v[0] == 169 && v[1] == 254);
    }
    // Numeric addresses only, so this never does a DNS lookup.
    bool parse(const std::string& ip, int port, Address& out) const {
        addrinfo hints{}, *found = nullptr;
        hints.ai_family = six_ ? AF_INET6 : AF_INET, hints.ai_socktype = SOCK_DGRAM, hints.ai_flags = AI_NUMERICHOST;
        // Map IPv4 by hand. AI_V4MAPPED rejects numeric addresses on Windows.
        const std::string whole = six_ && ip.find(':') == std::string::npos ? "::ffff:" + ip : ip;
        if (port < 1 || port > 65535 || getaddrinfo(whole.c_str(), nullptr, &hints, &found) || !found) return false;
        std::memcpy(&out.at, found->ai_addr, found->ai_addrlen), out.size = socklen_t(found->ai_addrlen);
        if (six_) reinterpret_cast<sockaddr_in6*>(&out.at)->sin6_port = htons(uint16_t(port));
        else reinterpret_cast<sockaddr_in*>(&out.at)->sin_port = htons(uint16_t(port));
        freeaddrinfo(found);
        return true;
    }

    bool start() {
        six_ = true;
        socket_ = ::socket(AF_INET6, SOCK_DGRAM, 0);
        if (socket_ != kNone) {
            int off = 0;
            setsockopt(socket_, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&off), sizeof off);
            sockaddr_in6 any{};
            any.sin6_family = AF_INET6;
            if (bind(socket_, reinterpret_cast<sockaddr*>(&any), sizeof any)) shut(socket_), socket_ = kNone;
        }
        if (socket_ == kNone) {
            six_ = false;
            socket_ = ::socket(AF_INET, SOCK_DGRAM, 0);
            sockaddr_in any{};
            any.sin_family = AF_INET;
            if (socket_ == kNone || bind(socket_, reinterpret_cast<sockaddr*>(&any), sizeof any)) return close(), false;
        }
#ifdef _WIN32
        u_long yes = 1;
        ioctlsocket(socket_, FIONBIO, &yes);
#else
        fcntl(socket_, F_SETFL, fcntl(socket_, F_GETFL) | O_NONBLOCK), fcntl(socket_, F_SETFD, FD_CLOEXEC);
#endif
        sockaddr_storage at{};
        socklen_t size = sizeof at;
        getsockname(socket_, reinterpret_cast<sockaddr*>(&at), &size);
        port_ = ntohs(six_ ? reinterpret_cast<sockaddr_in6*>(&at)->sin6_port : reinterpret_cast<sockaddr_in*>(&at)->sin_port);
        inside_ = around(), home_.clear();
        for (size_t at = 0; at < inside_.size();) {
            const size_t end = std::min(inside_.find(',', at), inside_.size()), mark = inside_.find('#', at);
            Address a;
            if (parse(inside_.substr(at, mark - at), port_, a) && at_home(a)) home_ += (home_.empty() ? "" : ",") + inside_.substr(at, end - at);
            at = end + 1;
        }
        return true;
    }

    std::string around() const {
        std::vector<std::string> all{"127.0.0.1"};
#ifndef _WIN32
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) == 0) {
            for (const ifaddrs* i = list; i; i = i->ifa_next) {
                if (!i->ifa_addr || !(i->ifa_flags & IFF_UP) || i->ifa_flags & IFF_LOOPBACK) continue;
                char text[INET6_ADDRSTRLEN] = {};
                if (i->ifa_addr->sa_family == AF_INET) inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr, text, sizeof text);
                else if (six_ && i->ifa_addr->sa_family == AF_INET6 && (reinterpret_cast<sockaddr_in6*>(i->ifa_addr)->sin6_addr.s6_addr[0] & 0xe0) == 0x20)
                    inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6*>(i->ifa_addr)->sin6_addr, text, sizeof text);
                if (*text) all.push_back(text);
            }
            freeifaddrs(list);
        }
#else
        char name[256] = {};
        addrinfo hints{}, *found = nullptr;
        hints.ai_family = AF_INET, hints.ai_socktype = SOCK_DGRAM;
        if (gethostname(name, sizeof name - 1) == 0 && getaddrinfo(name, nullptr, &hints, &found) == 0) {
            for (const addrinfo* i = found; i; i = i->ai_next) {
                char text[INET_ADDRSTRLEN] = {};
                if (inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ai_addr)->sin_addr, text, sizeof text)) all.push_back(text);
            }
            freeaddrinfo(found);
        }
#endif
        std::string out;
        for (size_t i = 0; i < std::min<size_t>(all.size(), 9); ++i) out += (out.empty() ? "" : ",") + all[i] + "#" + std::to_string(port_);
        return out;
    }
    // Gets our public address from a STUN server (RFC 8489). The DNS lookup blocks, so it runs in a
    // thread.
    void ask() {
        std::thread([to = names_, six = six_] {
            addrinfo hints{}, *found = nullptr;
            hints.ai_family = six ? AF_INET6 : AF_INET, hints.ai_socktype = SOCK_DGRAM, hints.ai_flags = six ? AI_V4MAPPED | AI_ALL : 0;
            if (getaddrinfo("stun.cloudflare.com", "3478", &hints, &found) || !found) return;
            const std::lock_guard hold(to->lock);
            for (const addrinfo* i = found; i && to->all.size() < 4; i = i->ai_next) {
                Address a;
                std::memcpy(&a.at, i->ai_addr, i->ai_addrlen), a.size = socklen_t(i->ai_addrlen);
                to->all.push_back(a);
            }
            freeaddrinfo(found);
        }).detach();
        asked_ = 0;
    }
    bool take_outside(std::string& found) {
        if (asked_ < 6 && Clock::now() - asked_at_ > std::chrono::milliseconds(400)) {
            const std::lock_guard hold(names_->lock);
            if (!names_->all.empty()) ++asked_, asked_at_ = Clock::now();
            for (const Address& a : names_->all) {
                uint8_t q[20] = {0, 1, 0, 0, 0x21, 0x12, 0xa4, 0x42};
                std::memcpy(q + 8, "catui-direct", 12);
                sendto(socket_, reinterpret_cast<const char*>(q), sizeof q, 0, reinterpret_cast<const sockaddr*>(&a.at), a.size);
            }
        }
        if (seen_.empty() || seen_ == outside_) return false;
        found = seen_, asked_ = 6;
        return true;
    }
    void stun(const uint8_t* d, size_t n) {
        if (n < 20 || d[0] != 1 || d[1] != 1 || std::memcmp(d + 8, "catui-direct", 12) != 0) return;
        for (size_t at = 20; at + 4 <= n;) {
            const unsigned type = unsigned(d[at]) << 8 | d[at + 1], size = unsigned(d[at + 2]) << 8 | d[at + 3];
            const uint8_t* v = d + at + 4;
            if (at + 4 + size > n) return;
            // XOR-MAPPED-ADDRESS, IPv4. IPv6 addresses are already public.
            if (type == 0x20 && size >= 8 && v[1] == 1) {
                const int port = (int(v[2]) << 8 | v[3]) ^ 0x2112;
                const std::string ip = std::to_string(v[4] ^ 0x21) + "." + std::to_string(v[5] ^ 0x12) + "." + std::to_string(v[6] ^ 0xa4) + "." + std::to_string(v[7] ^ 0x42);
                seen_ = ip + "#" + std::to_string(port);
            }
            at += 4 + ((size + 3) & ~3u);
        }
    }

    std::string offered(const Peer& p) const {
        char token[17];
        std::snprintf(token, sizeof token, "%016llx", static_cast<unsigned long long>(p.mine));
        return std::string(token) + " " + (!p.far ? home_ : inside_ + (outside_.empty() ? "" : "," + outside_));
    }
    void packet(const Peer& p, const Address& to, char type, const void* data, size_t size) {
        char out[1400];
        if (size > sizeof out - 13) return;
        std::memcpy(out, "CTU1", 4), std::memcpy(out + 4, &p.theirs, 8), out[12] = type, std::memcpy(out + 13, data, size);
        sendto(socket_, out, int(13 + size), 0, reinterpret_cast<const sockaddr*>(&to.at), to.size);
    }
    void receive() {
        for (int i = 0; i < 400; ++i) {
            char in[2048];
            Address from;
            from.size = sizeof from.at;
            const auto n = recvfrom(socket_, in, sizeof in, 0, reinterpret_cast<sockaddr*>(&from.at), &from.size);
            if (n < 0) {
#ifdef _WIN32
                if (WSAGetLastError() == WSAECONNRESET) continue;
#else
                if (errno == ECONNREFUSED) continue;
#endif
                return;
            }
            if (n < 13 || std::memcmp(in, "CTU1", 4) != 0) {
                stun(reinterpret_cast<const uint8_t*>(in), size_t(std::max<decltype(n)>(n, 0)));
                continue;
            }
            uint64_t token;
            std::memcpy(&token, in + 4, 8);
            const auto it = std::find_if(peers_.begin(), peers_.end(), [&](const auto& one) { return one.second.mine == token; });
            if (it == peers_.end()) continue;
            Peer& p = it->second;
            if (!p.far && !at_home(from)) continue;
            const auto now = Clock::now();
            p.heard = now;
            if (in[12] == 'P' && n == 21) {
                if (p.theirs) packet(p, from, 'Q', in + 13, 8);
                add(p, from);
            } else if (in[12] == 'Q' && n == 21) {
                int64_t sent;
                std::memcpy(&sent, in + 13, 8);
                const float ms = float(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count() - sent) / 1000;
                if (ms < 0 || ms > 5000) continue;
                const bool same = p.up && from == p.at;
                // Use the first address that replies, then only switch to one that is clearly
                // faster.
                if (!p.up || (!same && ms < p.ms * 0.7f - 1)) {
                    p.at = from, p.ms = ms;
                    if (!p.up) p.up = true, p.since = now;
                    way(it->first, true, int(ms + 0.5f));
                } else if (same) {
                    const int was = int(p.ms + 0.5f);
                    p.ms += (ms - p.ms) * 0.2f;
                    if (std::abs(int(p.ms + 0.5f) - was) > 0) way(it->first, true, int(p.ms + 0.5f));
                }
            } else if (in[12] == 'D') said(it->first, std::string(in + 13, size_t(n) - 13));
        }
    }

    struct Names {
        std::mutex lock;
        std::vector<Address> all;
    };
    std::shared_ptr<Names> names_ = std::make_shared<Names>();
    Socket socket_ = kNone;
    bool six_ = true;
    int port_ = 0, asked_ = 6;
    Clock::time_point asked_at_{};
    bool asked_outside_ = false;
    // home_ is the part of inside_ that can be shared with anyone.
    std::string inside_, home_, outside_, seen_;
    std::map<std::string, Peer> peers_;
};

}  // namespace catui
