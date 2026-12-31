#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
export TRACE_FILE="$tmp/scrcpy-args"
cat > "$tmp/scrcpy" <<'SCRCPY'
#!/usr/bin/env bash
printf '%s\n' "$@" > "$TRACE_FILE"
SCRCPY
chmod +x "$tmp/scrcpy"
export PATH="$tmp:$PATH"
s="$root/scripts/run-thin-client.sh"
"$s" --usb
grep -Fx -- '-d' "$TRACE_FILE"
grep -Fx -- '--keyboard=uhid' "$TRACE_FILE"
grep -Fx -- '--mouse=uhid' "$TRACE_FILE"
grep -Fx -- '--mouse-bind=++++:++++' "$TRACE_FILE"
grep -Fx -- '--shortcut-mod=rsuper' "$TRACE_FILE"
grep -Fx -- '--video-buffer=0' "$TRACE_FILE"
grep -Fx -- '--no-clipboard-autosync' "$TRACE_FILE"
"$s" --wifi 192.168.0.25:37149 --app org.example.launcher --display 1600x900
grep -Fx -- '-s' "$TRACE_FILE"
grep -Fx -- '192.168.0.25:37149' "$TRACE_FILE"
grep -Fx -- '--new-display=1600x900' "$TRACE_FILE"
grep -Fx -- '--start-app=org.example.launcher' "$TRACE_FILE"
! grep -Fx -- '--tcpip' "$TRACE_FILE"
rm -f "$TRACE_FILE"
if "$s" --wifi; then exit 1; fi
test ! -f "$TRACE_FILE"
if "$s" --usb --app '+evil.app'; then exit 1; fi
test ! -f "$TRACE_FILE"
echo THIN_INPUT_ARGS_PASS
"$s" --usb --background org.example.launcher
grep -Fx -- '--new-display=1920x1080' "$TRACE_FILE"
grep -Fx -- '--start-app=org.example.launcher' "$TRACE_FILE"
grep -Fx -- '--no-vd-system-decorations' "$TRACE_FILE"
grep -Fx -- '--no-power-on' "$TRACE_FILE"
! grep -Fx -- '--turn-screen-off' "$TRACE_FILE"
! grep -Fx -- '--no-vd-destroy-content' "$TRACE_FILE"
echo BACKGROUND_ARGS_PASS
