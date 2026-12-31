# Android AOA input component

The Amethyst source target is b0c24f8b7646aeda6dba23bdbb1c71d778ef904f.
This component is a **foreground-only input/transport integration** until remote
render/service ownership exists. It does not claim Android background operation,
a runnable APK, physical USB validation, game FPS, or keyboard/mouse compatibility.
No ADB, HID, accessibility injection, screen mirroring or automatic USB permission.

## Verification

Run `android/run-tests.sh` at the repository root while the upstream checkout is
still unmodified. It compiles/runs pure Java tests and compiles Android helper
sources against the local API 34 SDK. It checks the integration patch against
the pinned checkout. This is not a full Amethyst Gradle/NDK build or JNI test.

## Integration by the parent

1. Review and apply `android/patches/amethyst-input.patch` to the pinned Amethyst
   checkout; copy the shared Java sources from
   `protocol/java/src/main/java/org/minecraftmobilegpu/protocol/` and
   `android/src/main/java/org/minecraftmobilegpu/android/` into the corresponding
   package paths under `Amethyst-Android/app_pojavlauncher/src/main/java/`.
   Rebuild both lwjgl-3.3.3 and lwjgl-3.4.1 runtime jars and the native launcher;
   they must match the app-side JNI descriptors and corrected key buffer size.
   Do not reuse the old runtime jar with the corrected native key index 348.
2. In the in-game drawer select "Remote PC (USB): start / stop". The launcher
   enumerates only the attached accessory identity MobileGPU / Minecraft Remote /
   1 and requires one unique match. USB permission is requested using Android's
   permission API if missing. A grant alone is not start authorization: select the
   menu entry again. No attach intent filter automatically launches the game.
3. Android opens one accessory PFD after permission, uses >=16KiB reads and
   one Os.write per record, rejecting a short write rather than retrying.
   HELLO must be the first host message (nonce echoed, not authentication).
   Independent outgoing sequences are assigned by the single writer. The inbound
   worker waits for each main-thread dispatch; no unbounded input queue.
   Outbound queue is bounded to 128 records (at most 2 MiB of payload);
   overflow closes both directions instead of silently dropping a sequenced record.
   `sendVideo(type, payload)` is callable from the encoder thread after
   `active()` once HELLO_ACK and CAPTURE_MODE have been enqueued. No encoder
   is created by this module.
4. Initial ownership ends on phone Activity focus/pause/stop/destroy or its view
   Surface destruction, or USB detach, EOF, malformed record, full queue, explicit
   stop. All held remote keys/buttons tracked by Wire.InputState are released on
   the main thread. RELEASE_ALL from PC focus loss releases without disconnecting.
   GrabListener publishes game capture mode; stale relative/absolute events from
   a crossing capture update are ignored, never reinterpreted.

## Source-grounded constraints and final ownership design

- Amethyst app `org.lwjgl.glfw.CallbackBridge.sendKeycode` loses GLFW_REPEAT
  because it takes a boolean and mixes character entry with key actions.
  Patch forwards original scan/action/modifier directly to nativeSendKey;
  unknown scancode 65535 becomes GLFW unknown -1. Native input_bridge_v3.c
  uses the stack queue for modern games, and direct callbacks for older games.
  The key-state buffer stores PRESS for action REPEAT; the callback preserves
  action 2. Existing allocated capacity 317 was one short for key 348
  (key index = key-31); both JRE versions corrected to 318 and the special
  incorrect glfwGetKey(348) return removed.
- Amethyst `sendCursorPos` updates absolute accumulated mouseX/Y for GLFW
  and routes deltaX/Y to SDL when grabbed. Remote relative input sets both
  deltas explicitly; normalized absolute mode uses current game width/height.
  Modifier-bearing mouse actions use sendMouseKeycode, not getCurrentMods.
  TEXT calls native char callbacks with Unicode code points, and SDL's
  nativeCommitText without generating fake key events.
- SDL mode (`MinecraftGLSurface.sdlEnabled` from CallbackBridge.notifyLauncher):
  uses the native Android keycode mapping in EfficientAndroidLWJGLKeycode.
  Its Android SDL onNativeKeyDown/Up API cannot forward PC physical scans or
  explicit modifier masks, unlike GLFW, and repeat behavior is SDL-dependent.
  Unknown mapped keys and buttons >5 are rejected; no OS-level injection.
  SDL relative motion uses the relative=true native path. SDL behavior remains
  unverified on actual Minecraft mods. Native repeat, chat, F3, shift-click and
  high-DPI coordinates are not hardware-tested.
- No background claim: MainActivity.onPause sends Escape when grabbed, clears
  GLFW_FOCUSED and GLFW_HOVERED; onStop sets GLFW_VISIBLE=0; onWindowFocusChanged
  also mutates focus. Its view owns the render surface. A remote-owned session
  must be owned by a service/game controller and explicitly exclude these phone
  UI lifecycle actions *only while remote ownership and retained surface are
  active*. Physical UI focus is distinct from PC focus; PC RELEASE_ALL, remote
  stop, USB detach, fatal game/service shutdown retain release ownership.
  Move AccessoryController off Activity by separating user start/permission UI
  from long-lived transport and dispatch readiness, before relaxing current
  fail-closed Activity guards. Disable conflicting local game input in remote
  mode, or track it separately; this initial patch does not exclusively capture
  local touch controls.
- Actual encoder insertion points: MinecraftGLSurface.realStart(Surface)
  sets initial game dimensions, calls JREUtils.setupBridgeWindow(surface)
  then starts the JVM. Both SurfaceView.surfaceCreated and TextureView.
  onSurfaceTextureAvailable call setupBridgeWindow(mNativeSurface) on recreation;
  both also call SDLSurface.setNativeSurface, and both destroy callbacks notify
  SDL surfaceDestroyed. setupSDL(ctx,nativeSurface,parent) runs before realStart,
  calls SDL.externalInitialize with that surface, and SDL uses physical metrics
  in surfaceChanged plus nativeResize. Remote rendering requires a retained
  encoder Surface to replace these target calls, explicit game dimensions and a
  separate SDL lifecycle. Never let an Android view recreation replace the
  remote-owned encoder surface. Runtime renderer switching is not validated.

## Second-stage direct remote Surface and service ownership

Apply `amethyst-input.patch` first and `amethyst-remote-surface.patch` second,
then also copy `video/src/main/java/org/minecraftmobilegpu/video/` under the
corresponding app Java package. The preceding foreground-only section describes
the first patch alone. The combined patch adds an explicitly selected experimental
remote mode (Android 8/API26+; ordinary local launch keeps the original minSDK).

- Before the first MinecraftGLSurface.start, MainActivity.onServiceConnected
  presents "This phone" or "Remote PC." The latter creates the remote owner in
  the existing special-use foreground GameService running in the dedicated
  :game process, not in an Android View. No renderer hot-swap or auto-fallback.
  Initial test target uses hardware AVC, 1280x720, 60 fps, 8 Mbps. These settings
  are requested, not achieved benchmarks. Unsupported encoder/renderer fails.
- MinecraftGLSurface.startRemote acquires the service-owned encoder input
  Surface once, passes it to SDL externalInitialize and JREUtils.setupBridgeWindow,
  sets encoded dimensions, and starts the JVM. It does not instantiate
  SurfaceView or TextureView. MainActivity replaces game controls with a local
  start/stop USB and quit panel. Normal phone activity changes do not restart or
  resize the producer. JRE window properties and SDL nativeResize receive
  encoded geometry rather than physical display metrics. SDL Java context
  still retains the original Activity shim for compatibility, but it is not the
  surface/USB/pump owner and a recreated phone panel does not reinitialize SDL.
- AOA transport belongs to the service with application Context. Explicit Start
  remains a visible local Activity action with actual accessory permission; no
  automatic start on attachment or grant. MainActivity lifecycle guards skip
  native focus/visibility/Escape and view-size updates only while the remote
  service owner exists. Local Android game controls are detached and phone IME
  request suppression is limited to remote SDL mode. Physical phone focus is not
  game focus. Only established USB session controls GLFW/SDL focus; PC focus
  loss RELEASE_ALL releases input without disconnecting. The existing protocol
  has no distinct PC focus-gained record. A session generation bounds video
  enqueue; no stale packets can enter a subsequently connected session.
- A partial (CPU, not display) wake lock is held only during the established
  remote session and released on disconnect/stop/termination. The actual FGS/
  wake lock behavior, Android thermal limits and screen-off suspend behavior
  remain untested on device. SDL keep-screen-on requests do not force the
  handset display on in remote mode.
- Pure SDL games need independent readiness: JRE SDL_Init / InitSubSystem
  notify only after successful SDL video initialization, and the encoder must
  have produced a real frame before SDL-only input is accepted. GLFW readiness
  continues to use the actual native input-ready callback. SDL quit revokes
  readiness and posts USB stop; relative capture mode changes only on successful
  SDL_SetWindowRelativeMouseMode. SDL window lifetime, physical scancode mapping,
  SDL JNI initialization and Vulkan WSI compatibility with encoder ANativeWindow
  still require a physical 26.3/SDL test.
- Service owns the generation-aware VideoPump. Video queue rejection stops only
  the failed generation; fatal encoder/pump failure terminates the :game
  process. User stop USB detaches and releases keys/buttons but leaves the
  encoder/game running for deliberate reconnect. Quit game (local confirmation,
  notification action or task removal) releases remote input and pump before
  termination of the dedicated process. Native setupBridgeWindow obtains an
  ANativeWindow reference and upstream hot-replacement cannot prove safe
  renderer detachment. Therefore the Java encoder is *not* closed while its
  Surface may still be owned by EGL/Vulkan/SDL; process teardown releases it
  with the renderer. An encoder that failed before producer attachment can
  be closed normally. No claim of graceful native detachment or hot switch.
- `run-tests.sh` additionally verifies pure ownership/readiness and sequential
  patch application against a sparse temporary copy of exact checked-out
  upstream source, and compiles helper/encoder/pump source using SDK34. The
  complete app/JRE/NDK build, actual hardware surface support, PC USB transport,
  Android pause/resume and renderer-specific behavior are still unverified.
