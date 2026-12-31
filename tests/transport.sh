#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/lib" "$tmp/bin"
touch "$tmp/lib/libMobileGL.so"
export MOBILEGPU_LIBDIR="$tmp/lib"
export MOBILEGPU_TEST_OUT="$tmp/actual"
cat > "$tmp/probe" <<'PROBE'
#!/usr/bin/env bash
printf '%s|%s|%s|%s|%s\n' "$MOBILEGL_TRANSPORT" "$MOBILEGL_IPC_CONTROL" "$MOBILEGL_IPC_DATA" "$MOBILEGL_IPC_SURFACE" "${MOBILEGL_IPC_TOKEN:-}" > "$MOBILEGPU_TEST_OUT"
PROBE
cat > "$tmp/bin/adb" <<'ADB'
#!/usr/bin/env bash
printf '%s\n' "$*" > "$MOBILEGPU_TEST_OUT"
ADB
chmod +x "$tmp/probe" "$tmp/bin/adb"
export PATH="$tmp/bin:$PATH"
unset MOBILEGPU_ENDPOINT MOBILEGL_IPC_TOKEN ADB_SERVER_SOCKET ANDROID_ADB_SERVER_ADDRESS ANDROID_ADB_SERVER_PORT || true
run="$root/scripts/run-with-mobilegpu.sh"
pass=0
check() { "$@"; pass=$((pass+1)); }
equals() { [[ "$(cat "$tmp/actual")" == "$1" ]]; }
reject() {
    rm -f "$tmp/actual"
    if "$@" >"$tmp/reject.log" 2>&1; then return 1; fi
    test ! -e "$tmp/actual"
}
"$run" --usb -- "$tmp/probe"
check equals 'spawn|tcp://127.0.0.1:40613|stream|offscreen|'
MOBILEGL_IPC_TOKEN=1234567890abcDEF "$run" --wifi 192.168.2.5 -- "$tmp/probe"
check equals 'spawn|tcp://192.168.2.5:40613|stream|offscreen|1234567890abcDEF'
MOBILEGL_IPC_TOKEN=abcdefgh12345678 "$run" --wifi 10.5.6.7:45000 -- "$tmp/probe"
check equals 'spawn|tcp://10.5.6.7:45000|stream|offscreen|abcdefgh12345678'
check reject "$run" --wifi 192.168.2.5 -- "$tmp/probe"
check reject env MOBILEGL_IPC_TOKEN=1234567890abcDEF "$run" --wifi 8.8.8.8 -- "$tmp/probe"
check reject env MOBILEGL_IPC_TOKEN=1234567890abcDEF "$run" --wifi 192.168.999.1 -- "$tmp/probe"
check reject env MOBILEGL_IPC_TOKEN=1234567890abcDEF "$run" --wifi 192.168.2.5:65536 -- "$tmp/probe"
check reject env MOBILEGPU_ENDPOINT=tcp://192.168.2.5:40613 "$run" --usb -- "$tmp/probe"
"$root/scripts/connect-usb.sh"
check equals '-d forward --no-rebind tcp:40613 tcp:40613'
check reject env ADB_SERVER_SOCKET=tcp:192.168.2.5:5037 "$root/scripts/connect-usb.sh"
echo "TRANSPORT_PASS=$pass"
