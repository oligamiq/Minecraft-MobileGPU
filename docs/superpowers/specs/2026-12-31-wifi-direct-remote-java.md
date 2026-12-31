# Android-hosted Java Minecraft remote PC client (Wi-Fi Direct)

## Scope and acceptance
- Whole Java Minecraft runs on Android (Amethyst `b0c24f8b7646aeda6dba23bdbb1c71d778ef904f`); PC is display/keyboard/mouse only.
- Replaces USB AOA (`libusb` / `winusb-swap` / `UsbAccessory`) with **Wi-Fi Direct**:
  - Android acts as Wi-Fi Direct Group Owner (`WifiP2pManager.createGroup()`), exposing WPA2 SSID (`DIRECT-...`), passphrase, and Group Owner IP (`192.168.49.1` or reported `groupOwnerAddress`) with a local TCP server on port `40613` (configurable).
  - PC connects to that Wi-Fi Direct SSID (either manually or automatically via `--wifi-ssid` / `--wifi-pass` using OS Wi-Fi tools: Windows `netsh wlan` temporary profile, Linux `nmcli`) and connects over TCP (`TCP_NODELAY`) using the existing **MCPG v1** protocol.
- Existing Microsoft OAuth PC-browser authorization code flow (`0x30`–`0x35`), H.264/HEVC video chunking (`0x20`–`0x21`), and GLFW/SDL input (`0x03`–`0x0C`) remain unchanged at the wire level.

## TCP Framing & Session Contract
- Same 16-byte big-endian MCPG v1 header (`MCPG`, version `1`, type, flags `0`, payload length `<= 16368`, seq) + payload.
- Over TCP stream: writer writes exact `16 + len` bytes; reader performs exact-read of 16-byte header, validates header fields and `len <= 16368` before allocating payload, then performs exact-read of `len` bytes. EOF or malformed header closes the session immediately.
- Android binds `ServerSocket` on port `40613` (`SO_REUSEADDR`) only while the user explicitly starts PC sign-in or Remote PC mode, accepts one active client at a time, and closes/removes the Wi-Fi Direct group on stop/disconnect/destroy.
- PC `--login` and `--connect` accept `--host <IP[:PORT]>` (default `192.168.49.1:40613`) and optional `--wifi-ssid <SSID> --wifi-pass <PASS>` for automatic OS Wi-Fi connection before TCP connect.

## Module Boundaries
- `protocol/`: unchanged MCPG v1 C++ and Java codecs and cross-language tests.
- `pc/`: `TcpTransport` (POSIX + Winsock2 `ws2_32`) implementing the `Transport` interface used by `Session`, plus `WifiConnector` (Windows `netsh wlan` / Linux `nmcli`), replacing AOA/libusb/winusb-swap.
- `viewer/`: updated `main.cpp` and `auth_link.hpp` to use `TcpTransport` + `Endpoint` (`--host`, `--wifi-ssid`, `--wifi-pass`) instead of `UsbPath` / `AoaTransport`.
- `android/`: `WifiDirectGroup` (`WifiP2pManager.createGroup` / `removeGroup` / `requestGroupInfo`), `LauncherTcpServer` (replaces `LauncherAccessory`), `RemoteTcpServer` (replaces `AccessoryController`), and updated `amethyst-pc-signin.patch` / `amethyst-remote-surface.patch` (removing `amethyst-input.patch` USB accessory parts or updating it).
- `integration/`: TCP loopback cross-language C++ <-> Java acceptance test.
