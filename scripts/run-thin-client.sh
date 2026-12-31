#!/usr/bin/env bash
set -euo pipefail
die() { printf '%s\n' "$*" >&2; exit 2; }
usage() { printf 'Usage: %s [--usb | --wifi ADB-SERIAL] [--app ANDROID-PACKAGE | --background ANDROID-PACKAGE] [--display WIDTHxHEIGHT]\n' "$0"; }
device=(-d)
app=''
background=false
display=1920x1080
display_set=false
while (( $# )); do
    case "$1" in
        --usb) device=(-d); shift ;;
        --wifi)
            (( $# >= 2 )) || die 'Wi-Fi requires an already connected wireless ADB device serial.'
            [[ "$2" =~ ^[A-Za-z0-9][A-Za-z0-9._:-]*$ ]] || die 'Invalid ADB serial.'
            device=(-s "$2"); shift 2 ;;
        --app|--background)
            [[ "$1" != --background ]] || background=true
            (( $# >= 2 )) || die 'Specify an installed Android package name.'
            [[ "$2" =~ ^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$ ]] || die 'Invalid Android package name.'
            app="$2"; shift 2 ;;
        --display)
            (( $# >= 2 )) || die 'Specify WIDTHxHEIGHT.'
            [[ "$2" =~ ^[1-9][0-9]{1,3}x[1-9][0-9]{1,3}$ ]] || die 'Invalid display resolution.'
            width="${2%%x*}"; height="${2#*x}"
            (( width >= 320 && width <= 3840 && height >= 240 && height <= 2160 )) || die 'Prototype display range 320x240 to 3840x2160.'
            display="$2"; display_set=true; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1" ;;
    esac
done
[[ "$display_set" != true || -n "$app" ]] || die '--display requires --app.'
capture_key="${MOBILEGPU_CAPTURE_KEY:-rsuper}"
case "$capture_key" in rsuper|lsuper|ralt|lalt|rctrl|lctrl) ;; *) die 'Invalid capture modifier.' ;; esac
# Real physical HID keyboard and relative mouse; shift-click must remain a game action.
args=("${device[@]}" --keyboard=uhid --mouse=uhid '--mouse-bind=++++:++++'
      "--shortcut-mod=$capture_key" --video-buffer=0 --video-codec=h264
      --max-fps=60 --no-clipboard-autosync)
if [[ -n "$app" ]]; then
    args+=("--new-display=$display" "--start-app=$app")
    if [[ "$background" == true ]]; then
        args+=(--no-vd-system-decorations --no-power-on)
    fi
fi
# No automatic ADB connect, TCP-mode enable, package installation, or device settings change.
exec scrcpy "${args[@]}"
