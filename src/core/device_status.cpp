#include "core/device_status.hpp"

#include <SDL3/SDL_power.h>

#include <algorithm>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>  // netioapi.h is almost empty without it
#include <windows.h>
#include <bluetoothapis.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#endif

namespace catui {

int wifi_bars(int dbm) { return dbm >= -60 ? 3 : dbm >= -72 ? 2 : 1; }

DeviceStatus DeviceWatch::read(double time) {
    constexpr double kEvery = 5;
    const std::lock_guard hold(lock_);
    if (no_battery_ || reading_ || time < next_) return last_;
    reading_ = true, next_ = time + kEvery;
    worker_.add([this] {
        DeviceStatus now;
        // not thread safe, so only call it here
        const SDL_PowerState power = SDL_GetPowerInfo(nullptr, &now.battery);
        now.charging = power == SDL_POWERSTATE_CHARGING || power == SDL_POWERSTATE_CHARGED;
        if (now.battery >= 0) now.battery = std::min(now.battery, 100), read_radios(now);
        const std::lock_guard hold(lock_);
        last_ = now, reading_ = false, no_battery_ = power == SDL_POWERSTATE_NO_BATTERY;
    });
    return last_;
}

#ifdef _WIN32
namespace {

bool cabled() {
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR) return false;
    const bool any = std::any_of(table->Table, table->Table + table->NumEntries, [](const MIB_IF_ROW2& row) {
        return row.Type == IF_TYPE_ETHERNET_CSMACD && row.InterfaceAndOperStatusFlags.HardwareInterface && row.InterfaceAndOperStatusFlags.ConnectorPresent && row.OperStatus == IfOperStatusUp;
    });
    FreeMibTable(table);
    return any;
}

int read_wifi() {
    if (cabled()) return -1;
    DWORD version = 0;
    HANDLE wlan = nullptr;
    if (WlanOpenHandle(2, nullptr, &version, &wlan) != ERROR_SUCCESS) return -1;
    int bars = -1;
    WLAN_INTERFACE_INFO_LIST* all = nullptr;
    if (WlanEnumInterfaces(wlan, nullptr, &all) == ERROR_SUCCESS) {
        for (DWORD i = 0; i < all->dwNumberOfItems; ++i) {
            const WLAN_INTERFACE_INFO& one = all->InterfaceInfo[i];
            if (one.isState != wlan_interface_state_connected) {
                bars = std::max(bars, 0);
                continue;
            }
            // the other opcodes with the signal need the location permission
            DWORD size = 0;
            void* data = nullptr;
            const bool told = WlanQueryInterface(wlan, &one.InterfaceGuid, wlan_intf_opcode_rssi, nullptr, &size, &data, nullptr) == ERROR_SUCCESS && size >= sizeof(LONG);
            bars = std::max(bars, told ? wifi_bars(int(*static_cast<const LONG*>(data))) : 3);
            if (data) WlanFreeMemory(data);
        }
        WlanFreeMemory(all);
    }
    WlanCloseHandle(wlan, nullptr);
    return bars;
}

DeviceStatus::Bluetooth read_bluetooth() {
    BLUETOOTH_FIND_RADIO_PARAMS radios{sizeof radios};
    HANDLE radio = nullptr;
    const HBLUETOOTH_RADIO_FIND found = BluetoothFindFirstRadio(&radios, &radio);
    if (!found) return DeviceStatus::Bluetooth::Off;
    BluetoothFindRadioClose(found), CloseHandle(radio);
    BLUETOOTH_DEVICE_SEARCH_PARAMS search{sizeof search};
    search.fReturnConnected = TRUE;
    BLUETOOTH_DEVICE_INFO device{sizeof device};
    const HBLUETOOTH_DEVICE_FIND connected = BluetoothFindFirstDevice(&search, &device);
    if (!connected) return DeviceStatus::Bluetooth::On;
    BluetoothFindDeviceClose(connected);
    return DeviceStatus::Bluetooth::Connected;
}

}  // namespace

void read_radios(DeviceStatus& status) { status.wifi = read_wifi(), status.bluetooth = read_bluetooth(); }

#elif defined(__linux__) && !defined(__ANDROID__)
namespace {

namespace fs = std::filesystem;

// /proc/net/wireless is empty with recent drivers, so ask the kernel through nl80211
class Nl80211 {
public:
    Nl80211() {
        const timeval wait{1, 0};
        sockaddr_nl to{};
        to.nl_family = AF_NETLINK;
        socket_ = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
        if (socket_ < 0) return;
        setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        if (connect(socket_, reinterpret_cast<const sockaddr*>(&to), sizeof to) != 0) return;
        ask(GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0, CTRL_ATTR_FAMILY_NAME, "nl80211", 8, [this](const char* at, size_t size) {
            each(at, size, [this](int type, const char* data, size_t length) {
                if (type == CTRL_ATTR_FAMILY_ID && length >= 2) std::memcpy(&family_, data, 2);
            });
        });
    }
    ~Nl80211() { if (socket_ >= 0) close(socket_); }
    Nl80211(const Nl80211&) = delete;
    Nl80211& operator=(const Nl80211&) = delete;

    int bars(unsigned interface) {
        if (!family_) return 3;
        int dbm = 0;
        bool connected = false;  // a hotspot is up without being connected
        ask(family_, NL80211_CMD_GET_STATION, NLM_F_DUMP, NL80211_ATTR_IFINDEX, &interface, sizeof interface, [&](const char* at, size_t size) {
            each(at, size, [&](int type, const char* data, size_t length) {
                if (type != NL80211_ATTR_STA_INFO) return;
                connected = true;
                each(data, length, [&](int what, const char* value, size_t) {
                    if (what == NL80211_STA_INFO_SIGNAL) dbm = int8_t(*value);
                });
            });
        });
        return !connected ? 0 : dbm ? wifi_bars(dbm) : 3;
    }

private:
    template <class Use>
    static void each(const char* at, size_t size, Use use) {
        for (nlattr head; size >= sizeof head;) {
            std::memcpy(&head, at, sizeof head);
            if (head.nla_len <= sizeof head || head.nla_len > size) return;
            use(head.nla_type & NLA_TYPE_MASK, at + sizeof head, head.nla_len - sizeof head);
            const size_t step = std::min(size, size_t(NLA_ALIGN(head.nla_len)));
            at += step, size -= step;
        }
    }
    // use receives the attributes of each answer
    template <class Use>
    void ask(uint16_t family, uint8_t command, uint16_t flags, uint16_t type, const void* data, size_t length, Use use) {
        struct { nlmsghdr head; genlmsghdr command; nlattr about; char data[16]; } out{};
        out.head = {uint32_t(NLMSG_LENGTH(GENL_HDRLEN) + NLA_ALIGN(sizeof(nlattr) + length)), family, uint16_t(NLM_F_REQUEST | NLM_F_ACK | flags), ++serial_, 0};
        out.command = {command, 1, 0};
        out.about = {uint16_t(sizeof(nlattr) + length), type};
        std::memcpy(out.data, data, length);
        if (send(socket_, &out, out.head.nlmsg_len, 0) < 0) return;
        alignas(nlmsghdr) char in[16384];
        for (ssize_t n; (n = recv(socket_, in, sizeof in, 0)) > 0;) {
            int left = int(n);
            for (const nlmsghdr* m = reinterpret_cast<const nlmsghdr*>(in); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left)) {
                if (m->nlmsg_seq != serial_) continue;
                if (m->nlmsg_type == NLMSG_DONE || m->nlmsg_type == NLMSG_ERROR) return;
                if (m->nlmsg_len > NLMSG_LENGTH(GENL_HDRLEN)) use(static_cast<const char*>(NLMSG_DATA(m)) + GENL_HDRLEN, m->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN));
            }
        }
    }
    int socket_ = -1;
    uint16_t family_ = 0;
    uint32_t serial_ = 0;
};

std::vector<fs::path> inside(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    return out;
}

int read_wifi() {
    int bars = -1;
    std::error_code ec;
    for (const fs::path& one : inside("/sys/class/net")) {
        if (!fs::exists(one / "device", ec)) continue;  // virtual, like bridges and tunnels
        std::string state;
        std::ifstream(one / "operstate") >> state;
        const bool up = state == "up";
        if (!fs::exists(one / "phy80211", ec)) {
            if (up) return -1;
            continue;
        }
        bars = std::max(bars, up ? Nl80211().bars(if_nametoindex(one.filename().c_str())) : 0);
    }
    return bars;
}

DeviceStatus::Bluetooth read_bluetooth() {
    // from the headers of BlueZ, which aren't always installed
    constexpr int kProtocolHci = 1;
    constexpr unsigned long kGetDeviceInfo = _IOR('H', 211, int);
    struct DeviceInfo {
        uint16_t id;
        char name[8];
        uint8_t address[6];
        uint32_t flags;  // bit 0: powered
        uint8_t rest[128];
    };
    bool on = false;
    const std::vector<fs::path> all = inside("/sys/class/bluetooth");
    if (all.empty()) return DeviceStatus::Bluetooth::Off;
    const int hci = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, kProtocolHci);
    for (const fs::path& one : all) {
        const std::string name = one.filename().string();
        // connections are named like hci0:12
        if (name.find(':') != std::string::npos) {
            if (hci >= 0) close(hci);
            return DeviceStatus::Bluetooth::Connected;
        }
        DeviceInfo info{};
        info.id = uint16_t(std::atoi(name.c_str() + std::min<size_t>(name.size(), 3)));
        on |= hci >= 0 && ioctl(hci, kGetDeviceInfo, &info) == 0 && info.flags & 1;
    }
    if (hci >= 0) close(hci);
    return on ? DeviceStatus::Bluetooth::On : DeviceStatus::Bluetooth::Off;
}

}  // namespace

void read_radios(DeviceStatus& status) { status.wifi = read_wifi(), status.bluetooth = read_bluetooth(); }

#elif !defined(__ANDROID__)
void read_radios(DeviceStatus&) {}
#endif

}  // namespace catui
