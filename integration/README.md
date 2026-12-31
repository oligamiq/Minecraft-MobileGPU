# Cross-language local transport acceptance test

Run on the Linux development host from repository root:

```sh
integration/run.sh
```

Requires Java compiler/runtime (Java 8-compatible source target), GCC C++17,
FFmpeg CLI with libx264 for a generated synthetic test pattern, and basic
POSIX tools (`mkfifo`, `timeout`). If the existing private viewer FFmpeg
development headers and matching Linux runtime libraries are present, the
same test also invokes the real viewer Decoder. Absence is printed as a
skip, not a decoder pass.

## What is actually integrated

Two separate native processes execute the real production-side protocol
classes:
- C++: `pc/AoaTransport`, `pc/Session` and shared `protocol/cpp/wire.hpp`.
  An injected fake UsbBackend exposes two devices; only the explicitly
  selected fake physical path can open. The fake accessory+ADB composite
  descriptors force the real accessory interface selector to exclude ADB.
- Java: `android/RemoteSession` and shared `protocol/.../Wire.java`, plus
  `video/FrameQueue` and `video/VideoPacketizer`. The actual packetizer
  emits one maximum-size MCPG record and remaining chunks from one real
  encoded H.264 access unit. The recording Sink observes dispatch order.
- When the viewer SDK is present, `viewer/video.hpp`'s actual Decoder
  decodes the C++ Session's fully assembled frame into RGBA.

A pair of temporary local named pipes carries fixture transfers. A
two-byte length prefix preserves individual AOA record boundaries over the
pipes; it is **only** an external test fixture envelope. It is not MCPG
wire framing, a network transport, or a product USB replacement. No TCP,
ADB, USB device access or driver operation occurs.

## Scenarios

1. **Good session**: actual HELLO nonce travels C++ -> Java and ACK echo
   returns through Java -> C++; sequence checks use the real codecs.
   Java reports initial absolute capture mode. A synthetic 640x480
   H.264 picture is generated locally with libx264 and pushed through the
   real Java queue/packetizer. C++ confirms exact encoded bytes, frame ID,
   key flag, timestamp, and a complete 16KiB transfer. Then the real
   Decoder (when available) verifies dimensions, timestamp and RGBA pixels.
   C++ sends shifted F3, absolute GUI cursor, right button press, and
   RELEASE_ALL; Java observes ordered key and button release. TEXT
   changes the fixture sink's simulated game capture mode, then real
   capture transition reporting enables relative delta (-1.5, +2), wheel
   (-0.5, +1) and PING/PONG. Session closes cleanly.
2. **Malformed transfer**: press a key and mouse button and use PING/PONG
   as receipt barrier. A deliberately corrupted magic byte is injected
   directly at the fixture/transport boundary after valid sequenced
   records. Real Java RemoteSession rejects it and releases both held
   inputs once; C++ receives pipe EOF, closes, and cannot resynchronize.
3. **Abrupt disconnect**: after the same input/receipt barrier, the fake
   USB handle closes without a host RELEASE_ALL. Java sees EOF and its
   RemoteSession close releases held key/button exactly once.

Both processes must independently exit zero for every scenario; either
failure fails the test script. The fixture creates no network listeners,
only disposable FIFO files under the ignored build directory. Process
execution has bounded host/peer timeouts and a 3.2 GiB disk guard.

## Observed result

On the development host, all three scenarios completed with C++=0 and
Java=0. The actual Java packetizer split a 30,928-byte H.264 frame into
two records, with one full 16KiB record received by C++. The real FFmpeg
Decoder emitted 640x480 RGBA (checksum **194113574**) with frame timestamp
1234567 microseconds. Input dispatch order, nonce/auth-free handshake,
capture transitions, heartbeat, malformed rejection and abrupt disconnect
release matched the assertions. See `logs/integration/run.log` and the
separate per-scenario Java/C++ logs.

This is device-independent integration evidence, not a physical AOA,
Android OS permission/local acceptance, callback JNI or MediaCodec Surface,
real Windows execution, Minecraft game execution, or actual game-throughput
measurement. USB packet termination and WinUSB bindings remain hardware
validation tasks.
