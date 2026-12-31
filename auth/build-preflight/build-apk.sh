#!/bin/bash
# Build only the already-applied local integration branch. No install/sign-in.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
up="$root/Amethyst-Android"
work="${MCPG_ANDROID_BUILD_ROOT:-/mnt/hdd/minecraft-mobilegpu-android-build-20261231}"
export MCPG_ANDROID_BUILD_ROOT="$work"
test "$(git -C "$up" rev-parse HEAD)" = b0c24f8b7646aeda6dba23bdbb1c71d778ef904f
test "$(git -C "$up" branch --show-current)" = mcpg/aoa-integration
test -f "$up/app_pojavlauncher/src/main/java/org/minecraftmobilegpu/video/SurfaceEncoder.java"
test -d "$work/gradle-cache" && test -d "$work/tmp"
test "$(stat -c %a "$work")" = 700
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
export ANDROID_USER_HOME="$root/android-user"
export ANDROID_HOME="$root/android-sdk" ANDROID_SDK_ROOT="$root/android-sdk"
export GRADLE_USER_HOME="$work/gradle-cache"
export MAKEFLAGS=-j2 CMAKE_BUILD_PARALLEL_LEVEL=2 TMPDIR="$work/tmp"
log="${MCPG_ANDROID_BUILD_LOG:-$root/logs/amethyst-integrated-apk.txt}"
cd "$up"
guard() {
    local rootfree hddfree mem
    rootfree=$(df --output=avail -B1 / | tail -1)
    hddfree=$(df --output=avail -B1 "$work" | tail -1)
    mem=$(awk '/MemAvailable/{print $2}' /proc/meminfo)
    [[ "$rootfree" -ge 3500000000 && "$hddfree" -ge 900000000 && "$mem" -ge 1150000 ]]
}
guard || { echo 'Insufficient free space/memory before build'; exit 88; }
# Separate process group lets the guard terminate only this build and its children.
setsid nice -n 15 timeout --signal=TERM --kill-after=20 900 \
    "$root/tools/gradle-9.6.1/bin/gradle" \
    --project-cache-dir "$work/project-cache" \
    --init-script "$root/auth/build-preflight/use-existing-ndk.gradle" \
    --init-script "$root/auth/build-preflight/hdd-build.gradle" \
    --no-daemon --max-workers=1 --no-parallel --console=plain \
    "-Dorg.gradle.jvmargs=-Xmx1536M -XX:MaxMetaspaceSize=512M -Djava.io.tmpdir=$work/tmp" \
    "-Porg.gradle.java.installations.paths=$root/tools/jdk8u514-b01" \
    -Pandroid.builder.sdkDownload=false :app_pojavlauncher:assembleDebug >"$log" 2>&1 &
job=$!
while kill -0 "$job" 2>/dev/null; do
    if ! guard; then
        echo "RESOURCE GUARD STOP" >>"$log"
        kill -TERM -- "-$job" 2>/dev/null || true
        sleep 5
        kill -KILL -- "-$job" 2>/dev/null || true
        break
    fi
    sleep 5
done
set +e
wait "$job"; rc=$?
set -e
echo "GRADLE_ASSEMBLE_EXIT=$rc"
tail -80 "$log"
df -h / "$work"
if [[ "$rc" -eq 0 ]]; then
    find "$work/build/app_pojavlauncher/outputs/apk/debug" -type f -name '*.apk' -print -exec sha256sum {} \;
fi
exit "$rc"
