#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
die() { printf '%s\n' "$*" >&2; exit 2; }
valid_port() { [[ "$1" =~ ^[1-9][0-9]{0,4}$ ]] && (( 10#$1 <= 65535 )); }
valid_lan_ipv4() {
    local a b c d
    [[ "$1" =~ ^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$ ]] || return 1
    IFS=. read -r a b c d <<< "$1"
    (( a <= 255 && b <= 255 && c <= 255 && d <= 255 )) || return 1
    (( a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254) ))
}
mode=usb
case "${1:-}" in
    --usb) shift ;;
    --wifi)
        mode=wifi; shift; address="${1:-}"; [[ -n "$address" ]] || die 'Wi-Fi requires phone LAN IPv4[:port].'; shift ;;
    -h|--help)
        printf 'Usage: %s [--usb | --wifi LAN-IP[:port]] -- executable [args...]\n' "$0"
        exit 0 ;;
esac
[[ "${1:-}" != -- ]] || shift
(( $# > 0 )) || die 'Specify the executable and arguments.'
if [[ "$mode" == wifi ]]; then
    host="${address%%:*}"; port=40613
    [[ "$address" != *:* ]] || port="${address#*:}"
    valid_lan_ipv4 "$host" && valid_port "$port" || die 'Use a private/local IPv4 and valid TCP port.'
    token="${MOBILEGL_IPC_TOKEN:-}"
    LC_ALL=C
    (( ${#token} >= 16 )) || die 'Set MOBILEGL_IPC_TOKEN to the smartphone-generated token (at least 16 bytes).'
    endpoint="tcp://$host:$port"
else
    endpoint="${MOBILEGPU_ENDPOINT:-tcp://127.0.0.1:40613}"
    [[ "$endpoint" == tcp://127.0.0.1:* ]] && valid_port "${endpoint##*:}" || die 'USB requires a loopback TCP port; use connect-usb.sh first.'
fi
libdir="${MOBILEGPU_LIBDIR:-$root/build-linux}"
lib="$libdir/libMobileGL.so"
[[ -f "$lib" ]] || { printf 'MobileGL split library is not built: %s\n' "$lib" >&2; exit 1; }
libdir="$(realpath -e -- "$libdir")"
mkdir -p "$root/logs"
# A per-library vendor descriptor, with JSON escaping; never change the system GL configuration.
path="$libdir/libMobileGL.so"
[[ "$path" != *$'\n'* && "$path" != *$'\r'* ]] || die 'Invalid library path.'
escaped="${path//\\/\\\\}"; escaped="${escaped//\"/\\\"}"
key="$(printf '%s' "$path" | sha256sum | cut -d' ' -f1)"
vendor="$root/logs/egl-mobilegpu-$key.json"
tmp="$(mktemp "$root/logs/.egl-mobilegpu.XXXXXX")"
printf '{"file_format_version":"1.0.0","ICD":{"library_path":"%s"}}\n' "$escaped" > "$tmp"
mv -f -- "$tmp" "$vendor"
export MOBILEGL_TRANSPORT=spawn MOBILEGL_IPC_CONTROL="$endpoint" MOBILEGL_IPC_DATA=stream MOBILEGL_IPC_SURFACE=offscreen
export MOBILEGL_BACKEND_TYPE="${MOBILEGL_BACKEND_TYPE:-DirectVulkan}" MOBILEGL_LOG_FILE_PATH="$root/logs/client.log"
export MOBILEGL_CONFIG_FILE="" MOBILEGL_BACKEND_FILE=""
export LD_LIBRARY_PATH="$libdir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export __EGL_VENDOR_LIBRARY_FILENAMES="$vendor"
exec "$@"
