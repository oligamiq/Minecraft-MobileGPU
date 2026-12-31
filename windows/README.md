# Windows x64 desktop client

Windows 10/11 x64 is the intended desktop host. The executable is a native
C++17 application; no ADB, scrcpy, Python runtime, or phone-side GPU API
remoting. It uses libusb AOA, SDL3 input/presentation and FFmpeg software video
decoding. Windows build success below is **cross-link evidence**, not a
native Windows test or a physical USB test.

## Native Windows build (MSVC, pinned dependencies)

On a Windows development system, arrange an existing Visual Studio 2022 C++
desktop toolchain (x64 and current Windows SDK), Git, CMake >= 3.21, and a
private vcpkg checkout (several GB for built dependencies). These steps are
manual setup instructions, not operations performed on the user's PC.

The vcpkg manifest is pinned to Microsoft's official
[2026.01.16 registry release](https://github.com/microsoft/vcpkg/releases/tag/2026.01.16),
commit `66c0373dc7fca549e5803087b9487edfe3aca0a1`. At the pinned registry:
libusb 1.0.29, SDL3 3.4.0 and FFmpeg 8.0.1 are available on x64-windows.
FFmpeg's default features are disabled; select only `avcodec` and `swscale`
(`avutil` is included by the port). No gpl/nonfree/x264/x265 feature is
selected. The shared x64-windows triplet is intentional.

From PowerShell, if development tools are already installed:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:/dev/vcpkg-mobilegpu
git -C C:/dev/vcpkg-mobilegpu checkout 66c0373dc7fca549e5803087b9487edfe3aca0a1
& C:/dev/vcpkg-mobilegpu/bootstrap-vcpkg.bat
# From this repository root:
./windows/Build-Windows.ps1 -VcpkgRoot C:/dev/vcpkg-mobilegpu
# Optional transport-only build, avoiding SDL and FFmpeg:
./windows/Build-Windows.ps1 -VcpkgRoot C:/dev/vcpkg-mobilegpu -TransportOnly
```

The script validates the vcpkg checkout, runs configure/build/CTest, and
temporarily exposes matching DLLs through PATH (vcpkg app-local copying is
enabled too). It does not enumerate USB, bind a driver, or connect a device.
Outputs:
- `build-windows-x64/viewer/Release/mobilegpu-viewer.exe`
- `build-windows-x64/pc/Release/mobilegpu-pc.exe`
- transport-only: `build-windows-x64-transport/pc/Release/mobilegpu-pc.exe`

The native MSVC/vcpkg path has not yet been executed. The manifest field
values were checked against the exact official tagged port definitions, and
CMake parsed all configure/build/test presets on Linux. PowerShell itself is
unavailable on the dev host, so this script remains native-runtime unverified.

## Actual Windows cross-build (Xubuntu development host)

The cross-built Windows executables were compiled and linked using a private
extraction of these Ubuntu repository packages, without sudo or system changes:
`mingw-w64-common`, `mingw-w64-x86-64-dev` (13.0.0-2ubuntu1),
`gcc-mingw-w64-base`, `gcc-mingw-w64-x86-64-posix-runtime`,
`gcc-mingw-w64-x86-64-posix`, `g++-mingw-w64-x86-64-posix`
(13.2.0-6ubuntu1+26.1), and `binutils-mingw-w64-x86-64`
(2.45.90.20260125-1ubuntu1+13.3). Use compatible distro packages and check
available disk before extraction; the observed private toolchain occupied
approximately 500 MB. The Linux host had no existing Windows SDK/toolchain,
and the isolated Windows connector was unavailable; no Windows PC changes
or reconnection prompts were made.

The exact cross-build binary inputs were retrieved from these sources (the
release archive SHA-256 values in `SDK-SHA256SUMS` were verified):
- [libusb 1.0.29 official release](https://github.com/libusb/libusb/releases/tag/v1.0.29)
  [MinGW binary archive](https://github.com/libusb/libusb/releases/download/v1.0.29/libusb-1.0.29.7z).
  Use `include/libusb.h`, `MinGW64/static/libusb-1.0.dll.a` and
  `MinGW64/dll/libusb-1.0.dll` (dynamic link; despite directory name).
- [SDL3 3.4.0 official release](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.0)
  [MinGW SDK](https://github.com/libsdl-org/SDL/releases/download/release-3.4.0/SDL3-devel-3.4.0-mingw.zip).
  Use only the x86_64-w64-mingw32 subtree.
- [FFmpeg upstream download page](https://ffmpeg.org/download.html)
  links to Windows binaries built by BtbN/FFmpeg-Builds; FFmpeg itself
  publishes source, not official Windows prebuilt libraries. Used the
  [dated 8.1 LGPL-shared Windows x64 SDK](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-12-30-12-43/ffmpeg-n8.1.4-54-gc9f829d653-win64-lgpl-shared-8.1.zip),
  FFmpeg commit `c9f829d653`, not a mutable "latest" link. This archive
  provides headers/import libs and DLLs. Its included LICENSE.txt is LGPLv3;
  it is not the same build/version as the pinned MSVC vcpkg recipe. No
  FFmpeg source compilation was performed in Xubuntu.

Use the following exact extracted SDK layout (all paths under ignored
`deps/windows-cross/`):
```
sysroot/usr/bin/x86_64-w64-mingw32-g++-posix
libusb/include/libusb.h
libusb/MinGW64/static/libusb-1.0.dll.a
libusb/MinGW64/dll/libusb-1.0.dll
libusb/COPYING
sdl/SDL3-3.4.0/x86_64-w64-mingw32/
ffmpeg/ffmpeg-n8.1.4-54-gc9f829d653-win64-lgpl-shared-8.1/
```

Verify the archives (`ffmpeg-win64-lgpl-shared.zip` is the local name), then
from repository root:

```sh
(cd deps/windows-cross && sha256sum -c ../../windows/SDK-SHA256SUMS)
export PATH="$PWD/deps/windows-cross/sysroot/usr/bin:$PATH"
SDLROOT="$PWD/deps/windows-cross/sdl/SDL3-3.4.0/x86_64-w64-mingw32"
FFROOT="$PWD/deps/windows-cross/ffmpeg/ffmpeg-n8.1.4-54-gc9f829d653-win64-lgpl-shared-8.1"
cmake -S windows -B build-windows-viewer-cross \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/windows/mingw-x64.cmake" \
  -DMCPG_WINDOWS_VIEWER=ON -DCMAKE_BUILD_TYPE=Release \
  -DLIBUSB_INCLUDE_DIR="$PWD/deps/windows-cross/libusb/include" \
  -DLIBUSB_LIBRARY="$PWD/deps/windows-cross/libusb/MinGW64/static/libusb-1.0.dll.a" \
  -DSDL3_DIR="$SDLROOT/lib/cmake/SDL3" \
  -DMCPG_FFMPEG_INCLUDE="$FFROOT/include" \
  -DMCPG_AVCODEC_LIB="$FFROOT/lib/libavcodec.dll.a" \
  -DMCPG_AVUTIL_LIB="$FFROOT/lib/libavutil.dll.a" \
  -DMCPG_SWSCALE_LIB="$FFROOT/lib/libswscale.dll.a"
cmake --build build-windows-viewer-cross -j2
file build-windows-viewer-cross/{pc,viewer}/*.exe
ctest --test-dir build-windows-viewer-cross -N
```

For only the transport use a separate build directory and
`-DMCPG_WINDOWS_VIEWER=OFF`, omitting SDL/FFmpeg options. Do not execute CTest
on Linux for Windows targets. The CTest test definitions include deterministic
red 64x48 H.264/HEVC Annex B fixtures (original synthetic test patterns, not
user data); the equivalent Linux viewer test executables decoded both
fixtures and passed synthetic SDL/worker tests. Windows CTest registers four
tests (two fake USB/session and two synthetic viewer tests) but execution
requires Windows or an authorized runner.

**Observed cross-build results:** all six executables built and identified
as PE32+ x86-64: `mobilegpu-pc.exe`, `mobilegpu-viewer.exe`,
`test_aoa.exe`, `test_session.exe`, `mcpg_viewer_test.exe`,
`mcpg_viewer_worker_test.exe`. No Windows/Wine executable was run.

### DLL closure and local test staging

`sh windows/stage-cross.sh` stages the above exact cross-build binaries,
nine recursively inspected non-system runtime DLLs, synthetic fixtures and
license notices into ignored `build-windows-viewer-cross/stage/`. It
validates every DLL against `runtime-closure.sha256`, writes executable
hashes, and applies a 3.2 GiB free-space floor. This is a local test stage only,
not an installer or approved redistributable package.

The PE import closure is:
`libusb-1.0.dll`, `SDL3.dll`, `avcodec-62.dll`, `avutil-60.dll`,
`swscale-9.dll`, `swresample-6.dll` (transitive from avcodec),
`libwinpthread-1.dll`, `libgcc_s_seh-1.dll`, `libstdc++-6.dll`.
Remaining directly imported DLL names are Windows system components,
including UCRT/API sets; use Windows 10/11 x64. Runtime-loaded OS APIs,
graphics drivers, codepaths and dependency loader behavior remain untested.

On the Windows machine with a local copy of the stage, first test without USB:

```powershell
$env:SDL_VIDEODRIVER='dummy'
.\test_aoa.exe
.\test_session.exe
.\mcpg_viewer_test.exe .\red-64x48.h264 .\red-64x48.hevc
.\mcpg_viewer_worker_test.exe .\red-64x48.h264
.\mobilegpu-pc.exe --help
.\mobilegpu-viewer.exe --help
Remove-Item Env:SDL_VIDEODRIVER
```

## WinUSB hardware prerequisite and verification boundary

Libusb on Windows generally needs the target's specific function/interface
bound to a compatible driver, preferably WinUSB. Microsoft's
[WinUSB device documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb)
explains that a matching WINUSB OS descriptor can enable an inbox binding.
Other devices may need a specific signed device/interface INF or existing
authorized binding; see the [WinUSB installation guidance](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/winusb-installation)
and [libusb Windows notes](https://github.com/libusb/libusb/wiki/Windows).

AOA negotiation needs access to selected phone's initial device/interface,
then after START to its newly enumerated accessory function. VID/PID and
interface can change across the switch. Initial MTP or another bound Windows
function may prevent vendor requests; that requires separate device-specific
investigation. Composite accessory+ADB requires the AOA function, not the ADB
interface. Do not replace drivers globally, install filters, modify driver
signing, uninstall MTP/ADB, or change any unrelated device. No driver action
is automatic in this project.

Only after separate authorization for a physical test: inventory with
`mobilegpu-pc.exe --list`, identify exact phone topology, and explicitly
invoke `mobilegpu-viewer.exe --connect BUS-PORT[.PORT...]` with that selected
device. Android permission and local acceptance remain required. Windows USB
topology stability, mode switch, actual packet/ZLP boundaries, frame latency,
full input/display/background game behavior and WinUSB binding are not
verified by cross-compilation.

## Licensing / redistribution gate

SDL upstream uses the [zlib license](https://github.com/libsdl-org/SDL/blob/release-3.4.0/LICENSE.txt);
libusb is [LGPL-2.1-or-later](https://github.com/libusb/libusb/blob/v1.0.29/COPYING).
The SDL vcpkg port additionally lists bundled MIT and Apache-2.0 components.
FFmpeg's [licensing guidance](https://ffmpeg.org/legal.html) explains how
enabled features alter LGPL/GPL/nonfree obligations. The cross SDK's bundled
license is LGPLv3; inspect corresponding external dependency notices/build
configuration before any external release. Keep DLL names and replaceability,
preserve notices, corresponding exact library sources and build/configuration
scripts (including downstream patches), and respect all LGPL requirements.
Also preserve MinGW GCC runtime and winpthread license notices/exception;
the staging script copies distribution metadata but source corresponding to
all redistributed libraries is not bundled. Treat required source and notice
packaging and codec-patent review as a separate release gate, not done here.
The cross stage is for private local testing only; no public distribution,
driver installation, or USB permission change was performed.
