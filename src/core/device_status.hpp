// battery, wi-fi and bluetooth of devices with a battery, shown beside the clock
#pragma once
#include <mutex>

#include "core/worker.hpp"

namespace catui {

struct DeviceStatus {
    enum class Bluetooth { Off, On, Connected };
    int battery = -1;  // percent, -1 without one
    bool charging = false;
    int wifi = -1;  // 1 to 3, 0 if disconnected, -1 without an adapter or with a cable
    Bluetooth bluetooth = Bluetooth::Off;
};

// reads on a thread, since drivers can be slow to answer
class DeviceWatch {
public:
    DeviceStatus read(double time);  // returns the last status, time is in seconds

private:
    std::mutex lock_;
    DeviceStatus last_;
    bool reading_ = false, no_battery_ = false;
    double next_ = 0;
    Worker worker_;  // last, its jobs use the members above
};

// on Android it is in platforms/android/device_status.cpp
void read_radios(DeviceStatus& status);
int wifi_bars(int dbm);

}  // namespace catui
