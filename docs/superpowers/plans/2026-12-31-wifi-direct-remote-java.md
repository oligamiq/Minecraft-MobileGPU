# Wi-Fi Direct remote Java client implementation plan
**Goal**: Replace USB AOA with Wi-Fi Direct (Android Group Owner + PC TCP/Wi-Fi auto-connect). **Spec**: docs/superpowers/specs/2026-12-31-wifi-direct-remote-java.md.
1. `pc/` TCP transport & Wi-Fi auto-connect: introduce `Transport` interface in `pc/aoa.hpp` (or `pc/transport.hpp`), implement `TcpTransport` (POSIX + Winsock2) and `WifiConnector` (`netsh wlan` / `nmcli`), update `Session` to use `Transport`, remove `libusb` / `winusb-swap` requirement.
2. `viewer/`: update `auth_link.hpp`, `main.cpp`, and `CMakeLists.txt` to accept `--host IP[:PORT]` (default `192.168.49.1:40613`) and `--wifi-ssid` / `--wifi-pass`, using `TcpTransport`.
3. `android/`: implement `WifiDirectGroup`, `LauncherTcpServer`, `RemoteTcpServer`; update `PcSignInFragment` and `amethyst-pc-signin.patch` / `amethyst-input.patch` / `amethyst-remote-surface.patch` to display SSID, passphrase, IP:port, and accept TCP connections instead of USB accessory.
4. `integration/` & `windows/`: update `integration/` for TCP loopback C++ <-> Java test; update `windows/CMakeLists.txt` to drop `libusb` / `winusb-swap`; update `README.md`.
5. Build & verify: Linux tests (`protocol`, `pc`, `viewer`, `integration`), Windows cross-build, Android APK build, and on-device Pixel 6a Wi-Fi Direct Group Owner + PC TCP verification.
