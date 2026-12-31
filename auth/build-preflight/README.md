# Exact Amethyst base build preflight, 2026-12-31

Target: Amethyst-Android commit b0c24f8b7646aeda6dba23bdbb1c71d778ef904f.
No tracked upstream edits, device access, sign-in, game download or heavy APK
build performed in this preflight. Only two real gitlinks are present in this
commit; obsolete .gitmodules entries for SDL/MobileGlues are not gitlinks.

## Source requirements and preparation

- Root AGP 9.3.1 and Gradle 9.6.1, CI JDK21. Existing system
  `/usr/lib/jvm/java-21-openjdk-amd64` (21.0.13.1).
  Official Gradle 9.6.1 archive was downloaded and SHA256 checked against
  `https://services.gradle.org/distributions/gradle-9.6.1-bin.zip.sha256`.
  Unpacked in `tools/gradle-9.6.1`; archive removed after verification, checksum
  retained. `logs/amethyst-gradle-version.txt` proves exact runtime.
- App compileSdk 37 installed via official SDK manager as
  `platforms;android-37.0`; Build Tools 37.0.0 also installed in private
  `android-sdk`. The existing license files were sufficient; stdin closed,
  no new terms accepted manually. CMake 3.22.1 and NDK27.3.13750724 already
  present (the latter symlink to user's existing SDK).
- androidnsbypass compileSdk 36 minorApiLevel 1 requires exact 36.1 SDK.
  Official `platforms;android-36.1` installed to private SDK as well.
- MioLibPatcher uses Java toolchain 8. Official Adoptium Temurin JDK
  8u514-b01 Linux x64 downloaded, SHA256 verified
  `27eda854481d20806d918b30cdd417c6bed4fd15882e24f3595dc8ae7fb5d095`,
  unpacked to `tools/jdk8u514-b01`. `javac 1.8.0_514` confirmed.
  Source: https://github.com/adoptium/temurin8-binaries/releases/tag/jdk8u514-b01.
- Real pins initialized with shallow recursive git submodule update:
  MioLibPatcher 9a1f807f2b8e7abfd921a3ed5a69e23ed6540b0c,
  androidnsbypass 9f57982abf007aacc45becfc9328ae06fa6bbe3b.
  No duplicate upstream checkout. All tracked Amethyst source remained clean.

## Resource guard and NDK default blocker

The first low-worker Gradle configuration run was terminated when AGP tried
to install the unpinned androidnsbypass default NDK28.2.13676358, a large
package incompatible with available space. Only its 24KB incomplete installer
directory remains. App already pins 27.3.13750724. This preflight uses a
local Gradle init script to set androidnsbypass's DSL ndkVersion to the existing
NDK27.3 and disables SDK auto-download. This is an explicit, isolated
compatibility experiment, not a claim that native code has compiled. To build
against the exact AGP default instead, provide more disk and install official
NDK28.2 using existing accepted license. Do not change the pinned source.

## Fresh configuration + dependency metadata result

```sh
root=/home/oligami/projects/Minecraft-MobileGPU
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
export ANDROID_USER_HOME="$root/android-user"
export ANDROID_HOME="$root/android-sdk"
export ANDROID_SDK_ROOT="$root/android-sdk"
export GRADLE_USER_HOME="$root/gradle-cache"
cd "$root/Amethyst-Android"
nice -n 15 "$root/tools/gradle-9.6.1/bin/gradle" \
  --init-script "$root/auth/build-preflight/use-existing-ndk.gradle" \
  --no-daemon --max-workers=1 --no-parallel --console=plain \
  '-Dorg.gradle.jvmargs=-Xmx1024M -XX:MaxMetaspaceSize=512M' \
  "-Porg.gradle.java.installations.paths=$root/tools/jdk8u514-b01" \
  -Pandroid.builder.sdkDownload=false \
  help :app_pojavlauncher:dependencies --configuration debugCompileClasspath
```

Actual result: BUILD SUCCESSFUL in 30s, 2 tasks executed, no FAILED or Could
not resolve entries, local NDK27 override message present. See
`logs/amethyst-gradle-preflight-ndk27.txt`. This resolves metadata only,
not the artifact bytes, Java compile, native compile, or APK. Android source
emits existing Gradle/AGP deprecated-option warnings; not patched.

A later actual debug build should use the same settings plus
`:app_pojavlauncher:assembleDebug` (coordinate resource guard and ABI choice).
Do not use release signing without user authorization; upstream debug
keystore exists. Existing source generates component jars and hashes into
tracked assets paths, so preserve source state and inspect any generated
diffs before claiming exactness.

## Runtime assets and build space

CI downloads `jre8-pojav` from buildjre8 branch of project's
AngelAuraMC/angelauramc-openjdk-build repository using its CI artifact workflow.
It is absent from checkout. Source AsyncAssetManager handles absent embedded
runtime (logs JRE not included); must provide approved Android-compatible JRE
for Java 8 games. Modern Java runtime versions can download upstream release
tar.xz via NewJREUtil, e.g.
https://github.com/AngelAuraMC/angelauramc-openjdk-build/releases
No large JRE artifact or game jars were fetched during preflight. A compiled
APK without runtime must be labeled accordingly; not a verified playable game.

After successful metadata preflight, available root space was 4.344GB,
memory available was ample; previous guard was 3.7GB free and 1.1GB
available memory. Candidate reclaim by *moving*, not deleting: old private
Gradle8.10.2 extracted distribution + verified archive (~277MiB),
`gradle-cache/caches/8.10.2` (~419MiB), previous canceled MobileGL
`build-linux` (~75MiB). These separate version/generated directories are
not current Gradle9 paths. Do not delete combined dependency modules cache or
MobileGL source. HDD has ~6GiB free at /mnt/hdd; a private mode0700 workspace
can host generated build outputs or old caches with explicit approval.

Logs reside in ignored root logs:
amethyst-official-availability.txt; amethyst-sdk-catalog.txt;
amethyst-submodules.txt; amethyst-sdk-install.txt;
amethyst-sdk36.1-install.txt; amethyst-gradle-version.txt;
amethyst-jdk8-version.txt; amethyst-gradle-preflight.txt (canceled NDK28);
amethyst-gradle-preflight-ndk27.txt (successful).

## Integrated debug ARM64 build

`apply-overlay.sh` verifies the exact clean upstream pin and both submodule
pins, creates local branch `mcpg/aoa-integration`, applies input, remote-surface
and auth-redaction patches sequentially, copies app Java helpers including the
gated auth backend, runs CI's language-list generation, and checks the diff.
It is intended for a fresh clean base checkout, not reapplication over an
already integrated tree. No push, device installation, browser login or game
download. The authentication backend remains registration-gated and not
connected to an actual sign-in account.

Create private work directory with at least several GiB available:
```sh
work=/mnt/hdd/minecraft-mobilegpu-android-build-20261231
install -d -m 700 "$work" "$work/tmp" "$work/build" "$work/native" "$work/project-cache"
cp -a gradle-cache "$work/gradle-cache"
# Build Tools 36.0.0 is AGP 9.3.1's actual default. Use the existing exact
# package if available, rather than another duplicate install:
ln -s /home/oligami/Android/Sdk/build-tools/36.0.0 android-sdk/build-tools/36.0.0
./auth/build-preflight/apply-overlay.sh
MCPG_ANDROID_BUILD_ROOT="$work" ./auth/build-preflight/build-apk.sh
```
The script uses the local NDK27 compatibility override, output directories on
HDD, JDK21 and JDK8 toolchain, and explicit arm64-v8a filters for all Android
modules. It guards root filesystem free bytes >=3.5GB, HDD >=900MB, available
memory >=1.15GB; max-workers=1, native build env limits 2 jobs, low priority,
no daemon after task, no automatic SDK downloads. The output is debug signed
with the existing upstream debug keystore; do not distribute as release.
No assertion of a playable game before physical verification. Embedded CI JRE8
artifact remains absent unless separately provisioned.
