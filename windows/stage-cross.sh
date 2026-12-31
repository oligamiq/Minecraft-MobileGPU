#!/bin/sh
# Developer-only staging of the exact cross-built SDKs for a local Windows test.
# No redistribution, USB or driver operation. Requires no Python at runtime.
set -eu
cd "$(dirname "$0")/.."
repo="$PWD"
sdk="$repo/deps/windows-cross"
build="$repo/build-windows-viewer-cross"
stage="$build/stage"
mingw="$sdk/sysroot/usr"
sdl="$sdk/sdl/SDL3-3.4.0/x86_64-w64-mingw32/bin"
ff="$sdk/ffmpeg/ffmpeg-n8.1.4-54-gc9f829d653-win64-lgpl-shared-8.1/bin"
gcc="$mingw/lib/gcc/x86_64-w64-mingw32/13-posix"
floor=$((32 * 1024 * 1024 * 1024 / 10))
available=$(df -B1 --output=avail "$build" | tail -1)
[ "$((available - 170*1024*1024))" -ge "$floor" ] || { echo "Disk guard: cannot stage runtime"; exit 2; }
[ ! -e "$stage" ] || { echo "Stage already exists; use a fresh build or verify existing stage."; exit 2; }
mkdir "$stage"
for file in "$build"/pc/*.exe "$build"/viewer/*.exe; do
    cp "$file" "$stage/"
done
for dll in avcodec-62 avutil-60 swscale-9 swresample-6; do cp "$ff/$dll.dll" "$stage/"; done
cp "$sdk/libusb/MinGW64/dll/libusb-1.0.dll" "$sdl/SDL3.dll" "$gcc/libgcc_s_seh-1.dll" "$gcc/libstdc++-6.dll" "$mingw/x86_64-w64-mingw32/lib/libwinpthread-1.dll" "$stage/"
cp windows/tests/red-64x48.h264 windows/tests/red-64x48.hevc "$stage/"
mkdir "$stage/LICENSES"
cp "$sdk/libusb/COPYING" "$stage/LICENSES/libusb-LGPL.txt"
cp "$sdk/sdl/SDL3-3.4.0/LICENSE.txt" "$stage/LICENSES/SDL3.txt"
cp "$(dirname "$ff")/LICENSE.txt" "$stage/LICENSES/FFmpeg-LGPL.txt"
cp "$mingw/share/doc/gcc-mingw-w64-x86-64-posix-runtime/copyright" "$stage/LICENSES/GCC-runtime.txt"
cp "$mingw/share/doc/mingw-w64-x86-64-dev/copyright" "$stage/LICENSES/MinGW-runtime.txt"
cp "$repo/windows/README.md" "$stage/BUILD-PROVENANCE.md"
(
 cd "$stage"
 sha256sum -c "$repo/windows/runtime-closure.sha256"
 sha256sum ./*.exe > EXE-SHA256SUMS
)
printf '%s\n' "Staged local test binaries: $stage"
