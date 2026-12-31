#!/bin/sh
# Run once against clean, exact pinned ignored Amethyst checkout.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
up="$root/Amethyst-Android"
pin=b0c24f8b7646aeda6dba23bdbb1c71d778ef904f
test "$(git -C "$up" rev-parse HEAD)" = "$pin"
test -z "$(git -C "$up" status --porcelain)"
test "$(git -C "$up/MioLibPatcher" rev-parse HEAD)" = 9a1f807f2b8e7abfd921a3ed5a69e23ed6540b0c
test "$(git -C "$up/androidnsbypass" rev-parse HEAD)" = 9f57982abf007aacc45becfc9328ae06fa6bbe3b
git -C "$up" switch -c mcpg/aoa-integration
for patch in android/patches/amethyst-input.patch android/patches/amethyst-remote-surface.patch auth/amethyst-redact-auth.patch; do
    git -C "$up" apply --check "$root/$patch"
    git -C "$up" apply "$root/$patch"
done
target="$up/app_pojavlauncher/src/main/java"
for src in protocol/java/src/main/java android/src/main/java video/src/main/java auth/src/main/java auth/src/android/java; do
    cp -R "$root/$src/." "$target/"
done
( cd "$up"; ./scripts/languagelist_updater.sh )
git -C "$up" diff --check
git -C "$up" status --short
