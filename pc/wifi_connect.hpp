#pragma once
#include <string>

namespace mobilegpu::pc {

// Connects the host OS Wi-Fi adapter to the Android Wi-Fi Direct Group Owner SSID.
// Throws TransportError on failure.
void connectWifi(const std::string& ssid, const std::string& passphrase);

} // namespace mobilegpu::pc
