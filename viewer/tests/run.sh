#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
inc="$PWD/deps/viewer/sysroot/usr/include"
lib="$PWD/deps/viewer/sysroot/usr/lib/$(gcc -dumpmachine)"
c++ -std=c++17 -Wall -Wextra -Werror -Iviewer -Iprotocol/cpp -I"$inc" -I"$inc/$(gcc -dumpmachine)" viewer/tests/viewer_test.cpp -L"$lib" -l:libSDL3.so.0 -l:libavcodec.so.62 -l:libavutil.so.60 -l:libswscale.so.9 -o "$tmp/test"
ffmpeg -hide_banner -loglevel error -f lavfi -i color=c=red:s=64x48:r=30 -frames:v 1 -c:v libx264 -threads 1 -preset ultrafast -tune zerolatency -f h264 "$tmp/test.h264"
ffmpeg -hide_banner -loglevel error -f lavfi -i color=c=red:s=64x48:r=30 -frames:v 1 -c:v libx265 -threads 1 -preset ultrafast -tune zerolatency -x265-params pools=1:frame-threads=1:log-level=error -f hevc "$tmp/test.hevc"
SDL_VIDEODRIVER=dummy "$tmp/test" "$tmp/test.h264" "$tmp/test.hevc"

c++ -std=c++17 -Wall -Wextra -Werror -pthread -Iviewer -Iprotocol/cpp -Ipc -I"$inc" -I"$inc/$(gcc -dumpmachine)" viewer/tests/worker_test.cpp -l:libSDL3.so.0 -l:libavcodec.so.62 -l:libavutil.so.60 -l:libswscale.so.9 -o "$tmp/worker-test"
SDL_VIDEODRIVER=dummy "$tmp/worker-test" "$tmp/test.h264"
for t in auth_controller auth_window auth_worker; do
    c++ -std=c++17 -Wall -Wextra -Werror -pthread -Iviewer -I"$inc" -I"$inc/$(gcc -dumpmachine)" "viewer/tests/${t}_test.cpp" -L"$lib" -l:libSDL3.so.0 -o "$tmp/$t"
    SDL_VIDEODRIVER=dummy "$tmp/$t"
done
