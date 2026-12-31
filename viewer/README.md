# Desktop viewer and input adapters

The viewer is C++17, SDL3 and FFmpeg (libavcodec, libavutil, libswscale).
Targets Windows as the primary host and Linux for development. No global
keyboard hooks or Python runtime. Hardware USB, game and Windows testing are
separate from the synthetic test.

* `input.hpp`: focused SDL keyboard and mouse event mapping to GLFW logical
  keys plus SDL physical USB-HID scancodes; repeats, button/modifiers, relative
  and absolute motion, wheel, UTF-8 committed text, focus loss RELEASE_ALL.
  Unknown logical keys not representable by v1 are dropped. Layout-specific
  committed text is independent of key events.
* `video.hpp`: validated VIDEO_CONFIG (H264/HEVC with optional FFmpeg-compatible
  codec extradata), contiguous VIDEO_CHUNK assembly, FFmpeg software decode,
  bounded RGBA conversion. Configured frame dimensions must match the decoder.
* `display.hpp`: SDL window/renderer/texture, letterbox geometry shared with
  normalized absolute mouse input, relative mouse control, SDL text input.

Session owns HELLO, sequencing, transport, error/disconnect, PING/PONG and
per-direction record allowlist. Send each returned InputEvent via
`mcpg::encode(event.type, outgoing.next(), event.payload)` in order.
Pass the window's SDL events only; on CAPTURE_MODE pass the validated record
to InputRouter::setCapture and call Display::setCapture(router.focused() &&
router.relative()). Repeat this on focus gain/loss (disable SDL relative mode
on loss and send returned RELEASE_ALL). InputRouter::focusLost also returns
RELEASE_ALL for explicit stop before disconnect, if transport is still open.
Do not capture outside the viewer. On VIDEO_CONFIG call Decoder::configure;
on VIDEO_CHUNK call Decoder::accept and present decoded frames on SDL's main
thread. Decoder/renderer exceptions are session errors; reset or close rather
than silently continuing malformed video.

Build library interface with CMake (add_subdirectory(viewer) then link
mcpg_viewer); on Windows provide the SDL3 and FFmpeg SDK via CMake package/path
settings, e.g. MCPG_VIEWER_DEP_ROOT (include/ and lib/). The deployed application
requires their runtime DLLs; MSVC/MinGW and device tests remain unverified.

Xubuntu synthetic test (after matching runtime/dev dependencies available):
`sh viewer/tests/run.sh`. Current development environment uses privately
extracted SDL3 3.4.2 and FFmpeg 8.0.1 dev packages in ignored deps/viewer and
installed runtime libraries. Tests encode generated 64x48 red H264 and HEVC
frames using FFmpeg CLI (only test prerequisite); decode split MCPG chunks
with exact PTS/dimensions, inspect RGBA pixels and checksum, present using SDL
dummy backend, and test focus/key/button/relative/absolute/wheel/text.
No real user recording, USB, driver change, or account login is involved.

D3D11VA zero-copy decode/presentation is future Windows performance work. This
baseline uses software FFmpeg decoding and SDL texture upload, not an
unverified claim of hardware acceleration. Low-latency encoder should send
one complete access unit per encoded frame, no B-frames, parameter sets at
configuration or keyframes. Physical throughput/RTT/FPS and background behavior
remain to be measured.

## Sign-in window

`mobilegpu-viewer --login BUS-PORT[.PORT...]` opens a separate launcher-mode
session (`auth_link.hpp`): it shows the public user code and official URI, and
opens the browser or copies the code only on a local key press. The Android
launcher side is not wired to the USB accessory yet, so this cannot complete
against the current APK.

## Integrated desktop application

Build the actual selected-device app and synthetic worker test:

```sh
cmake -S viewer -B build-viewer
cmake --build build-viewer --target mobilegpu-viewer mcpg_viewer_worker_test -j1
build-viewer/mobilegpu-viewer --help
```

For an authorized real-device run only, use the PC transport inventory command
`mobilegpu-pc --list`, identify the phone by its physical bus/port path, then
`mobilegpu-viewer --connect BUS-PORT[.PORT...]`. The Android app must grant
accessory permission and locally accept the viewer. No automatic device
selection, AOA probing of other devices, ADB, or global input capture.
Closing the window attempts session RELEASE_ALL, stops the worker and closes
USB. An invalid path exits before SDL or USB initialization.

The viewer main thread runs the SDL window/input/presentation event loop.
A reader thread exclusively owns session receive callbacks and the decoder,
publishing only the newest complete decoded frame (the mailbox replaces stale
frames without accumulating an unbounded queue). A separate writer thread
preserves event order through a 512-event bounded queue, session serialization,
and periodic monotonic PING/PONG heartbeat; queue overflow or I/O/protocol
error terminates the session rather than silently losing key releases. The
reader uses a five-second transfer timeout and the writer a 500-ms transfer
timeout. Session stop attempts RELEASE_ALL and uses finite I/O bounds; local
focus loss releases capture and sends RELEASE_ALL while connected. A stale
mouse event racing a game capture-mode update is discarded rather than mixing
absolute and relative modes. All SDL capture/presentation calls occur on the
main thread and only for the viewer window.

`sh viewer/tests/run.sh` also runs the headless threaded mock peer with generated
H264 video, two decoded frames (asserting the latest mailbox), synthetic SDL
F3/click/focus-loss event order, heartbeat, overflow termination and rapid
startup cancellation. This tests the same worker used by the real executable
but does not enumerate USB hardware. The Windows build and real AOA data path
remain to be tested; software decode is the current baseline.
