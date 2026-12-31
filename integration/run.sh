#!/bin/sh
# Deterministic local host/phone integration. Named pipes only, no network/USB.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build-integration/classes logs/integration
floor=$((32 * 1024 * 1024 * 1024 / 10))
available=$(df -B1 --output=avail . | tail -1)
[ "$((available - 20*1024*1024))" -ge "$floor" ] || { echo 'Disk guard: insufficient space'; exit 2; }
javac --release 8 -Xlint:all,-options -Werror -d build-integration/classes \
  protocol/java/src/main/java/org/minecraftmobilegpu/protocol/Wire.java \
  android/src/main/java/org/minecraftmobilegpu/android/RemoteSession.java \
  video/src/main/java/org/minecraftmobilegpu/video/FrameQueue.java \
  video/src/main/java/org/minecraftmobilegpu/video/VideoPacketizer.java \
  auth/src/main/java/mobilegpu/auth/*.java \
  android/src/main/java/org/minecraftmobilegpu/android/auth/*.java \
  integration/LoopbackPeer.java
inc="$PWD/deps/viewer/sysroot/usr/include"
arch=$(g++ -dumpmachine)
lib="$PWD/deps/viewer/sysroot/usr/lib/$arch"
if [ -f "$inc/$arch/libavcodec/avcodec.h" ] && [ -f "$(g++ -print-file-name=libavcodec.so.62)" ]; then
  g++ -std=c++17 -Wall -Wextra -Werror -Ipc -Iprotocol/cpp -Iviewer -I"$inc/$arch" \
    -DMCPG_INTEGRATION_DECODE pc/aoa.cpp pc/session.cpp integration/loopback_pc.cpp \
    -L"$lib" -l:libavcodec.so.62 -l:libavutil.so.60 -l:libswscale.so.9 -pthread -o build-integration/loopback_pc
  echo 'FFmpeg viewer decoder included in integration'
else
  g++ -std=c++17 -Wall -Wextra -Werror -Ipc -Iprotocol/cpp -Iviewer \
    pc/aoa.cpp pc/session.cpp integration/loopback_pc.cpp -pthread -o build-integration/loopback_pc
  echo 'Viewer development SDK missing: exact byte assembly still tested; decoder skipped'
fi
fixture="$PWD/build-integration/test-pattern.h264"
ffmpeg -y -hide_banner -loglevel error -f lavfi -i testsrc2=s=640x480:r=30 -frames:v 1 \
  -c:v libx264 -threads 1 -qp 0 -preset ultrafast -tune zerolatency -f h264 "$fixture"
[ "$(wc -c < "$fixture")" -gt 16344 ] || { echo 'Fixture too small for multi-chunk test'; exit 1; }
tmp=$(mktemp -d "$PWD/build-integration/pipe.XXXXXX")
peer=
cleanup(){
  if [ -n "$peer" ]; then kill "$peer" 2>/dev/null || true; wait "$peer" 2>/dev/null || true; fi
  rm -f "$tmp/host-to-phone" "$tmp/phone-to-host"
  rmdir "$tmp"
}
trap cleanup EXIT
trap "exit 1" HUP INT TERM
for scenario in good malformed disconnect login-success login-gated login-cancel; do
  mkfifo "$tmp/host-to-phone" "$tmp/phone-to-host"
  peerLog="$PWD/logs/integration/$scenario-java.log"
  hostLog="$PWD/logs/integration/$scenario-cpp.log"
  timeout -k 1s 15s java -cp build-integration/classes LoopbackPeer "$scenario" \
    "$tmp/host-to-phone" "$tmp/phone-to-host" "$fixture" >"$peerLog" 2>&1 &
  peer=$!
  hostStatus=0
  timeout -k 1s 15s build-integration/loopback_pc "$scenario" \
    "$tmp/host-to-phone" "$tmp/phone-to-host" "$fixture" >"$hostLog" 2>&1 || hostStatus=$?
  peerStatus=0
  wait "$peer" || peerStatus=$?
  peer=
  cat "$hostLog" "$peerLog"
  echo "Scenario $scenario: C++ exit=$hostStatus Java exit=$peerStatus"
  if [ "$hostStatus" -ne 0 ] || [ "$peerStatus" -ne 0 ]; then exit 1; fi
  rm "$tmp/host-to-phone" "$tmp/phone-to-host"
done
echo 'PASS all game and launcher-login C++ / Java integration scenarios'
