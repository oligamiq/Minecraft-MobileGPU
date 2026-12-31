#include "wifi_connect.hpp"
#include "transport.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace mobilegpu::pc {
namespace {

#ifdef _WIN32
std::string xmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string hexEncode(const std::string& s) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        out += hex[(c >> 4) & 0xF];
        out += hex[c & 0xF];
    }
    return out;
}

int runNetsh(const std::string& args) {
    std::string cmd = "netsh " + args;
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<char> mut(cmd.begin(), cmd.end());
    mut.push_back('\0');
    if (!CreateProcessA(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

std::string captureNetshShowInterfaces() {
    FILE* p = _popen("netsh wlan show interfaces", "r");
    if (!p) return {};
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
    _pclose(p);
    return out;
}
#else
int runExec(const std::vector<std::string>& args) {
    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    int status = 0;
    if (::waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif

} // namespace

void connectWifi(const std::string& ssid, const std::string& passphrase) {
    if (ssid.empty()) throw TransportError("Wi-Fi SSID must not be empty");
    if (passphrase.size() < 8 || passphrase.size() > 63)
        throw TransportError("Wi-Fi passphrase must be 8..63 characters");

#ifdef _WIN32
    char tempDir[MAX_PATH]{};
    const DWORD n = GetTempPathA(MAX_PATH, tempDir);
    if (n == 0 || n >= MAX_PATH) throw TransportError("cannot locate temp directory");
    const std::string xmlPath = std::string(tempDir) + "mcpg-wifi-direct.xml";
    const std::string escapedSsid = xmlEscape(ssid);
    const std::string escapedPass = xmlEscape(passphrase);
    const std::string hexSsid = hexEncode(ssid);
    {
        std::ofstream f(xmlPath, std::ios::binary | std::ios::trunc);
        if (!f) throw TransportError("cannot write temporary Wi-Fi profile");
        f << "<?xml version=\"1.0\"?>\n"
             "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">\n"
             "  <name>" << escapedSsid << "</name>\n"
             "  <SSIDConfig>\n"
             "    <SSID>\n"
             "      <hex>" << hexSsid << "</hex>\n"
             "      <name>" << escapedSsid << "</name>\n"
             "    </SSID>\n"
             "  </SSIDConfig>\n"
             "  <connectionType>ESS</connectionType>\n"
             "  <connectionMode>manual</connectionMode>\n"
             "  <MSM>\n"
             "    <security>\n"
             "      <authEncryption>\n"
             "        <authentication>WPA2PSK</authentication>\n"
             "        <encryption>AES</encryption>\n"
             "        <useOneX>false</useOneX>\n"
             "      </authEncryption>\n"
             "      <sharedKey>\n"
             "        <keyType>passPhrase</keyType>\n"
             "        <protected>false</protected>\n"
             "        <keyMaterial>" << escapedPass << "</keyMaterial>\n"
             "      </sharedKey>\n"
             "    </security>\n"
             "  </MSM>\n"
             "</WLANProfile>\n";
    }
    const int addRc = runNetsh("wlan add profile filename=\"" + xmlPath + "\" user=current");
    std::remove(xmlPath.c_str());
    if (addRc != 0) throw TransportError("netsh wlan add profile failed");
    const int connRc = runNetsh("wlan connect name=\"" + ssid + "\" ssid=\"" + ssid + "\"");
    if (connRc != 0) throw TransportError("netsh wlan connect failed");

    for (int i = 0; i < 30; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        const std::string info = captureNetshShowInterfaces();
        if (info.find(ssid) != std::string::npos) {
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
            return;
        }
    }
    throw TransportError("timed out waiting for Windows Wi-Fi connection to " + ssid);
#else
    const int rc = runExec({"nmcli", "device", "wifi", "connect", ssid, "password", passphrase});
    if (rc != 0) {
        throw TransportError("nmcli Wi-Fi connection failed (connect manually to " + ssid + " or check nmcli)");
    }
#endif
}

} // namespace mobilegpu::pc
