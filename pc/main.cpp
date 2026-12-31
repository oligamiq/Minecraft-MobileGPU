#include "session.hpp"
#include "tcp_transport.hpp"
#include "wifi_connect.hpp"
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    using namespace mobilegpu::pc;
    if (argc == 1 || (argc == 2 && std::string(argv[1]) == "--help")) {
        std::cout << "MobileGPU Wi-Fi Direct host transport\n"
                     "Usage: mobilegpu-pc --connect [--host IP[:PORT]] [--wifi-p2p [NAME]] [--wifi-ssid SSID --wifi-pass PASS]\n"
                     "Default host is 192.168.49.1:40613 (Android Wi-Fi Direct Group Owner).\n"
                     "--wifi-p2p uses Windows WinRT Wi-Fi Direct + route fix to preserve normal Wi-Fi.\n"
                     "--connect performs one MCPG handshake and cleanly disconnects.\n";
        return 0;
    }
    bool doConnect = false, useP2p = false;
    std::string hostSpec = "192.168.49.1:40613";
    std::string ssid, pass, p2pName;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--connect") { doConnect = true; }
        else if (a == "--host" && i + 1 < argc) { hostSpec = argv[++i]; }
        else if (a == "--wifi-ssid" && i + 1 < argc) { ssid = argv[++i]; }
        else if (a == "--wifi-pass" && i + 1 < argc) { pass = argv[++i]; }
        else if (a == "--wifi-p2p") {
            useP2p = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') p2pName = argv[++i];
        }
        else { std::cerr << "Unknown or incomplete argument: " << a << " (see --help)\n"; return 2; }
    }
    if (!doConnect) {
        std::cerr << "Missing --connect (see --help)\n";
        return 2;
    }
    try {
        auto ep = parseHostPort(hostSpec);
        if (useP2p) {
            ep.host = connectWifiDirectP2p(p2pName);
        } else if (!ssid.empty() || !pass.empty()) {
            if (ssid.empty() || pass.empty()) {
                std::cerr << "Both --wifi-ssid and --wifi-pass are required together\n";
                return 2;
            }
            connectWifi(ssid, pass);
        }
        TcpTransport transport;
        transport.connect(ep.host, ep.port);
        Session session(transport);
        session.start(sessionNonce(), 5000);
        std::cout << "MCPG handshake complete on " << ep.host << ":" << ep.port << "\n";
        session.stop(250);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
