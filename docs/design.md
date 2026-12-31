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
