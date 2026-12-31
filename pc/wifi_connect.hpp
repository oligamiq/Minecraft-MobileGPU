#pragma once
#include <string>

namespace mobilegpu::pc {

// Connects the host OS Wi-Fi adapter to the Android Wi-Fi Direct Group Owner SSID.
// Throws TransportError on failure.
void connectWifi(const std::string& ssid, const std::string& passphrase);

// Approach 1: Connects via Windows WinRT (Windows.Devices.WiFiDirect) with GroupOwnerIntent=0,
// fixes Wi-Fi Direct routing (removes 0.0.0.0/0 default route, sets InterfaceMetric=9999),
// and returns the Android peer's IPv4 address for TCP connection.
std::string connectWifiDirectP2p(const std::string& deviceNameFilter = {});

} // namespace mobilegpu::pc
