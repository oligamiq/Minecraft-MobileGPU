# Desktop AOA transport (C++17)

This is the USB transport layer, not yet the Minecraft remote-viewer application.
The real target is Windows; Linux is the development/test target. There is no ADB,
scrcpy, HID injection, network dependency or Python runtime.

## Windows build / runtime prerequisites

Use a matching architecture C++17 CMake toolchain (MSVC or MinGW) and libusb-1.0
development distribution. Supply paths to the libusb headers and matching
import/static library, for example:

```powershell
cmake -S pc -B build-pc -DLIBUSB_INCLUDE_DIR=C:/libusb/include/libusb-1.0 -DLIBUSB_LIBRARY=C:/libusb/VS2022/MS64/dll/libusb-1.0.lib
cmake --build build-pc --config Release
ctest --test-dir build-pc -C Release --output-on-failure
build-pc/Release/mobilegpu-pc.exe --help
```

The directory path is illustrative; use the actual libusb package layout, and
place its matching DLL beside the executable if using the DLL import library.
A libusb-compatible driver (normally WinUSB) must allow control requests on the
**explicitly selected phone's initial USB device/interface** and access to the
re-enumerated **AOA accessory interface**, potentially a different PnP device.
For accessory+ADB composite mode, the accessory interface and any ADB interface
must not be confused. Do not replace a driver globally, install a filter driver,
or detach unrelated interfaces. Initial MTP binding may prevent AOA requests;
a supported driver binding/installation needs separate device-specific review
and user authorization. Windows topology stability across AOA re-enumeration
and driver binding have not yet been tested.

## Linux development build

Install or obtain libusb-1.0 headers and library; no system installation is
required. Here the existing distribution runtime is linked against headers
privately extracted into the ignored deps/ directory:

```sh
cmake -S pc -B build-pc \
  -DLIBUSB_INCLUDE_DIR="$PWD/deps/pc-libusb/usr/include/libusb-1.0" \
  -DLIBUSB_LIBRARY=/usr/lib/x86_64-linux-gnu/libusb-1.0.so.0
cmake --build build-pc
ctest --test-dir build-pc --output-on-failure
build-pc/mobilegpu-pc --help
```

For device-independent tests without libusb, use
`-DMOBILEGPU_BUILD_LIBUSB=OFF` with a fresh build directory.
USB permissions (e.g. a narrow udev rule) may be required on Linux for a
hardware session. No rule or device driver is modified by this project.

## Integration contract

- `makeLibusbBackend()` creates the libusb backend. `enumerate()` returns
  topology, address and VID:PID without opening device handles or issuing AOA
  control requests. Root hubs/unavailable topology are omitted. `--list` is
  explicitly requested inventory only. `--connect BUS-PORT` explicitly opens
  that selected topology and performs a single MCPG HELLO/HELLO_ACK diagnostic;
  it then sends RELEASE_ALL and closes. Do not run against a physical phone
  without specific authorization; the CLI is not yet a viewer.
- The UI must let the user choose one exact physical bus/port path.
  `AoaTransport(backend).connect(path)` negotiates only that path, rechecking
  current address/VID/PID at open. If already an AOA accessory product, skip
  mode-switch requests. Otherwise send AOA GET_PROTOCOL(51), manufacturer
  "MobileGPU", model "Minecraft Remote", version "1" strings with SEND_STRING(52),
  START(53); close the initial handle and poll the **same** physical path for
  five seconds. No other path receives vendor requests. This path matches a
  physical port, not a cryptographically authenticated phone; user must keep
  the selected hardware attached while switching.
- Claim only the AOA accessory interface (class FF/subclass FF/protocol 00)
  with unambiguous bulk IN and OUT endpoints. ADB interface FF/42/01 is excluded.
  All errors, including timeouts and short writes, close the transport; no
  resynchronization or partial retry.
- Read into one 16 KiB buffer and return its actual bytes; the `Session` uses
  `mcpg::decode` from `protocol/cpp/wire.hpp` and enforces sequence/session
  rules, closing on malformed/truncated/trailing records. Write takes one
  already encoded shared-wire record. No second codec. Short reads under the
  header size are transport errors. For packet-aligned OUT records shorter
  than the maximum record, a USB zero-length packet terminates the transfer;
  this is not an additional wire record. This avoids coalescing at receiver
  reads and must be verified on real hardware, including WinUSB. Full-size
  records don't require this terminator. Incoming Android packet termination
  also needs physical validation.
- The synchronous API supports one reader and one writer concurrently.
  The backend outlives the transport, and the transport outlives the Session.
  The owner joins its reader/writer before reusing or destroying the transport;
  close marks it disconnected immediately but in-flight operations retain the
  handle until completion/finite timeout.
- `Session` owns independent inbound/outbound sequences, validates the exact
  HELLO nonce echo, limits incoming record direction, assembles bounded video
  chunks only after valid config, dispatches capture/config/frame/pong
  callbacks on the reader thread, automatically echoes PING, and serializes
  outbound records. Its `sendInput` rejects conflicting mouse capture mode
  without consuming sequence. Use `releaseAll` on focus loss and `stop`
  for graceful shutdown; protocol failure attempts RELEASE_ALL if the USB
  connection is still viable. No retry after transfer failure. Use a finite
  read timeout; any timeout closes the session. `Session::start` completes
  before launching the reader/writer. Callbacks may send but must not destroy
  the Session or invoke readOne reentrantly.
- SDL display/input, video decoding and browser login remain a subsequent
  stage. No hardware session is started by unit tests.

## Verification

Fake backend tests exercise explicit target-only negotiation, exact identity,
already-accessory device, missing physical selection, same-path re-enumeration
timeout, short control/write errors, ADB exclusion and ambiguous/missing
bulk pair, maximum-record and packet termination behavior, disconnect and
short/empty read failure. Fake session tests use the shared codec in a scripted phone peer and cover
ACK validation, direction/sequence enforcement, video chunks/capture, ping
round-trip, release and failure on malformed records/USB I/O.
The Linux real backend is compiled and linked; only its help path was executed. Windows compilation, WinUSB attachment, real phone
mode-switch, packet-boundary behavior, and end-to-end throughput remain unverified.
