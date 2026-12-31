# Minecraft Java Edition — MobileGPU prototype

## Scope
- Independent project, no modifications to the Rust/Bevy Minecraft client or its repository.
- Run existing Minecraft Java Edition on a Linux PC; use the Android phone for rendering via MobileGL's split backend, not a game running on the phone with screen mirroring.
- MobileGL upstream commit 7a04609972a2886a55eab98e358f738dc37706ef for both endpoints. LGPL-3.0; keep upstream attribution and source separate.
- Linux X11/Wayland client presentation. Windows native remote mode unavailable upstream; WSLg is a follow-up, not proven.
- Private USB ADB forward and Android loopback only for first test. Do not open a public listener, alter global GL drivers or modify user launcher installation, credentials, saves or mods.
- PC continues Java/LWJGL and GL frontend, phone runs native render server. TCP stream returns frames; this upstream path is not assumed to have H.264 encoding. Measure actual protocol/round trips and bandwidth.

## Acceptance in sequence
1. Exact upstream revision and submodules, no LFS test corpus. Private build dependencies; Linux and Android builds from same identity; check hashes.
2. Linux split backend + Android ARM64 server/plugin compile; confirm real native symbols and packaged library.
3. Loopback Linux remote server/client smoke: known GL operations, remote connection log, expected pixels, no silent fallback. Scope is local software rendering if hardware unavailable.
4. On Android physical device (explicit installation approval): start loopback-only server, adb forward, prove renderer/device identity and rendered frame on PC. No claim of physical success before observed.
5. Existing Java launcher, isolated instance and GL override only for this process; F3 and actual movement, measure frame time, traffic, temperatures, latency. Existing normal launcher unchanged.

## Upstream sources
https://github.com/MobileGL-Dev/MobileGL/tree/7a04609972a2886a55eab98e358f738dc37706ef
userguide/topology.md, userguide/setup/linux.md, userguide/setup/android-plugin.md, userguide/building.md

## USB and Wi-Fi transports (owner requested both)
The Android MobileGL plugin always runs a TCP render server; the PC chooses one transport.
- USB: set Listen endpoint in the Android Render Server tab to `tcp://127.0.0.1:40613`, On-screen window OFF; start server. With an authorized USB-debug connection, run `./scripts/connect-usb.sh` on the same PC that starts Minecraft. This runs `adb -d forward --no-rebind tcp:40613 tcp:40613`; it does not overwrite existing forwards or start the game. Then run `./scripts/run-with-mobilegpu.sh --usb -- <launcher> [args]`. The default PC endpoint is loopback, not a direct USB GPU driver. If using a custom PC port set MOBILEGPU_USB_PORT for connect-usb.sh and MOBILEGPU_ENDPOINT=tcp://127.0.0.1:<port> for the launch wrapper.
- Wi-Fi: on a trusted local network, use the phone's private Wi-Fi IP as Listen endpoint (port40613), leave On-screen OFF, generate a token of at least 16 bytes. Do not expose the port to the Internet. In a PC shell read the token without echo (`read -rs MOBILEGL_IPC_TOKEN; export MOBILEGL_IPC_TOKEN`), then `./scripts/run-with-mobilegpu.sh --wifi <private-IPv4> -- <launcher> [args]`. Client validates private/local IPv4 and explicit token; optional port as IP:port. No saved token or systemwide GL configuration.
- Verification: compare real stream throughput in both directions, round-trip latency, achieved FPS/frame-time p50/p95, and transmitted bytes for the same scene, resolution and render distance. Distinguish USB link speed from ADB effective throughput; Wi-Fi link speed from TCP effective throughput. Record physical device/host, USB mode, Wi-Fi bandwidth, and actual device GPU. No physical performance claim until measured.

## Alternative: PC-only input/display (thin client)
- Java game runs on Android launcher (e.g. Amethyst, https://github.com/AngelAuraMC/Amethyst-Android). PC is only the screen/input client; OpenGL calls remain local to Android. This is optional alongside the GPU-only MobileGL prototype, not an unapproved replacement.
- scrcpy >=3.3 with UHID keyboard and relative mouse. Existing Xubuntu scrcpy3.3.4 supports the required flags; Windows native scrcpy works too.
- `scripts/run-thin-client.sh --usb` mirrors an existing game. Wi-Fi: `scripts/run-thin-client.sh --wifi <already-paired-ADB-serial>`. For a particular installed app, use `--app <package> --display 1920x1080` to create a dedicated virtual display. No automatic connecting, installing, or account operations. Virtual display behavior depends on Android version and launcher.
- Windows PowerShell (authorized locally cabled phone, already launched game):
  `scrcpy -d --keyboard=uhid --mouse=uhid --mouse-bind=++++:++++ --shortcut-mod=rsuper --video-buffer=0 --video-codec=h264 --max-fps=60 --no-clipboard-autosync`
  For already-connected Wi-Fi ADB replace `-d` with `-s <serial>`.
- PC semantics acceptance, not just touching an icon: WASD simultaneously, Shift+right-click/Shift-click inventory, Ctrl sprint, Space, F3 and combinations, mouse wheel/hotbar, relative continuous turning through >360 degrees, click and held/released buttons including M4/M5, loss of focus and mouse capture/release, keyboard layout/IME. Right Super reserved as configurable capture toggle, not standard gameplay keys. Touch overlays normally disabled in launcher. Android system interception and launcher mapping must be verified on-device; no claim of complete parity without these tests.

## Background phone preference
Use `--background <installed-launcher-package>` with USB or Wi-Fi: create and capture only the dedicated virtual display, disable its Android system decorations, and avoid forcing the physical screen on. Do not implicitly power off, lock, alter battery policy, bypass launcher authentication, or change phone system settings. The game needs to remain active on the virtual display, not be suspended as an ordinary background Android Activity. Physical screen may be used independently if the device/launcher support multi-resume and input focus routing; on-device acceptance must verify switching apps on physical display without stolen keyboard or pointer focus, PC rendering continuity, and virtual-display cleanup (no forced move to the main display on disconnect). Screen-off/lock behavior depends on Android and OEM, so not guaranteed. Keep the explicit mirror mode as fallback for incompatible virtual displays.
