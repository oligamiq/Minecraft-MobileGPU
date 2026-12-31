#!/usr/bin/env bash
set -euo pipefail
die() { printf '%s\n' "$*" >&2; exit 2; }
# Port forwarding must run against the ADB server on the PC where the game executes.
case "${ADB_SERVER_SOCKET:-}" in
    ''|tcp:127.0.0.1:5037|tcp:localhost:5037) ;;
    *) die 'Use the local ADB server for a locally cabled phone; the current ADB_SERVER_SOCKET is remote.' ;;
esac
case "${ANDROID_ADB_SERVER_ADDRESS:-}" in ''|localhost|127.0.0.1) ;; *) die 'Remote ADB server is not supported by this USB setup.' ;; esac
port="${MOBILEGPU_USB_PORT:-40613}"
[[ "$port" =~ ^[1-9][0-9]{0,4}$ ]] && (( 10#$port <= 65535 )) || die 'Invalid USB forward port.'
# -d selects a USB device; --no-rebind preserves existing unrelated forwards.
adb -d forward --no-rebind "tcp:$port" tcp:40613
printf 'USB endpoint: tcp://127.0.0.1:%s\n' "$port"
