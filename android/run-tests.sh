#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
MAIN=android/src/main/java/org/minecraftmobilegpu/android
TEST=android/src/test/java/org/minecraftmobilegpu/android
WIRE=protocol/java/src/main/java/org/minecraftmobilegpu/protocol/Wire.java
javac -Xlint:-options --release 8 -d "$TMP" "$WIRE" "$MAIN"/{RemoteSession,Transfer,RemoteOwnership}.java "$TEST"/*.java
for test in RemoteSessionTest TransferTest RemoteOwnershipTest; do
  java -cp "$TMP" org.minecraftmobilegpu.android."$test"
done
ANDROID_JAR="${ANDROID_JAR:-$ROOT/android-sdk/platforms/android-34/android.jar}"
if [[ ! -f "$ANDROID_JAR" ]]; then
  printf 'Missing Android SDK jar: %s\n' "$ANDROID_JAR" >&2
  exit 1
fi
javac -Xlint:-options --release 8 -cp "$ANDROID_JAR" -d "$TMP" "$WIRE" "$MAIN"/*.java "$MAIN"/auth/*.java video/src/main/java/org/minecraftmobilegpu/video/*.java
git -C Amethyst-Android apply --check "$ROOT/android/patches/amethyst-input.patch"
python3 android/tests/check-patch.py
python3 android/tests/check-remote-surface.py
printf 'Android SDK source compilation and pinned Amethyst patch check PASS\n'
