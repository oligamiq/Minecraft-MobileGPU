#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
libdir="${MOBILEGPU_LIBDIR:-$root/build-linux}"
lib="$libdir/libMobileGL.so"
test -f "$lib" || { printf 'MobileGL split library is not built: %s\n' "$lib" >&2; exit 1; }
test "$#" -gt 0 || { printf 'Usage: %s executable [args...]\n' "$0" >&2; exit 2; }
endpoint="${MOBILEGPU_ENDPOINT:-tcp://127.0.0.1:40613}"
case "$endpoint" in tcp://127.0.0.1:*) ;; *) printf 'Only loopback endpoints are allowed in this prototype. Forward USB first.\n' >&2; exit 2;; esac
mkdir -p "$root/logs"
# Do not change global drivers or launcher settings. Caller starts a private launcher instance.
export MOBILEGL_TRANSPORT=spawn MOBILEGL_IPC_CONTROL="$endpoint" MOBILEGL_IPC_DATA=stream MOBILEGL_IPC_SURFACE=offscreen
export MOBILEGL_BACKEND_TYPE="${MOBILEGL_BACKEND_TYPE:-DirectVulkan}" MOBILEGL_LOG_FILE_PATH="$root/logs/client.log"
export MOBILEGL_CONFIG_FILE="" MOBILEGL_BACKEND_FILE=""
export LD_LIBRARY_PATH="$libdir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# GLVND EGL override only for this process; GLX programs resolve local libGL.so symlink.
export __EGL_VENDOR_LIBRARY_FILENAMES="$root/egl-mobilegpu.json"
exec "$@"
