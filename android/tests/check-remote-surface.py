#!/usr/bin/env python3
"""Apply both reviewed patches in a sparse temporary copy and check ownership hooks."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
UP = ROOT / "Amethyst-Android"
PATCHES = [ROOT/"android/patches"/name for name in ("amethyst-input.patch","amethyst-remote-surface.patch")]
with tempfile.TemporaryDirectory() as d:
    temp=Path(d)
    for patch in PATCHES:
        for name in re.findall(r"^--- a/(.+)$",patch.read_text(),re.M):
            p=temp/name
            if not p.exists():
                p.parent.mkdir(parents=True,exist_ok=True)
                p.write_bytes((UP/name).read_bytes())
    for patch in PATCHES:
        subprocess.run(["git","apply","--check",str(patch)],cwd=temp,check=True)
        subprocess.run(["git","apply",str(patch)],cwd=temp,check=True)
    base=temp/"app_pojavlauncher/src/main/java"
    act=(base/"net/kdt/pojavlaunch/MainActivity.java").read_text()
    view=(base/"net/kdt/pojavlaunch/MinecraftGLSurface.java").read_text()
    svc=(base/"net/kdt/pojavlaunch/services/GameService.java").read_text()
    jre=(base/"net/kdt/pojavlaunch/utils/JREUtils.java").read_text()
    sdl=(base/"org/libsdl/app/SDLSurface.java").read_text()
    sdlact=(base/"org/libsdl/app/SDLActivity.java").read_text()
    sdlinit=(temp/"jre_lwjgl3glfw/lwjgl-3.4.1/src/main/java/org/lwjgl/sdl/SDLInit.java").read_text()
    sdlmouse=(temp/"jre_lwjgl3glfw/lwjgl-3.4.1/src/main/java/org/lwjgl/sdl/SDLMouse.java").read_text()
    cb=(base/"org/lwjgl/glfw/CallbackBridge.java").read_text()
    manifest=(temp/"app_pojavlauncher/src/main/AndroidManifest.xml").read_text()
    remote=view.split("public void startRemote(",1)[1].split("public void start(",1)[0]
    assert "owner.attachProducer()" in remote and "realStart(mNativeSurface,true)" in remote
    assert "new SurfaceView(" not in remote and "new TextureView(" not in remote
    assert "setupSDL(getContext(), mNativeSurface" in remote
    assert "if (!remote) refreshSize(true);" in view
    assert "JREUtils.setupBridgeWindow(surface);" in view
    assert "if (remoteGameMode()) { super.onPause(); return; }" in act
    assert "if (remoteGameMode()) { super.onStop(); return; }" in act
    assert "if (remoteGameMode()) { super.onWindowFocusChanged(hasFocus); return; }" in act
    assert "return; // Existing JVM and producer must not be restarted." in act
    assert "owner.accessory().toggle(this)" in act and "setPositiveButton(\"Remote PC\"" in act
    assert "GameService.this, MainActivity.createRemoteSink()" in svc
    assert "owner.accessory()::sessionGeneration" in svc and "owner.accessory()::sendVideo" in svc
    assert "owner.accessory().sessionGeneration()==generation" in svc
    assert "sRemoteOwner.requestTermination()" in svc and "Process.killProcess(Process.myPid())" in svc
    assert "PARTIAL_WAKE_LOCK" in svc and "setRemoteAwake(false)" in svc
    assert "android.permission.WAKE_LOCK" in manifest and "android:process=\":game\"" in manifest
    assert "Build.VERSION.SDK_INT < 26" in svc
    assert "CallbackBridge.windowWidth : Tools.getDisplayFriendlyRes" in jre
    assert "CallbackBridge.windowHeight : Tools.getDisplayFriendlyRes" in jre
    assert "mWidth=w; mHeight=h; mIsSurfaceReady=true" in sdl
    assert "GameService.remoteOwner()!=null) return true" in sdlact
    assert "initialized && (flags & SDL_INIT_VIDEO) != 0" in sdlinit
    assert "REMOTE_SDL_VIDEO_STOP" in sdlinit and "remoteSdlInputReady()" in cb
    assert "if (result) CallbackBridge.nativeSetGrabbing(enabled)" in sdlmouse
    assert "org.lwjgl.glfw.CallbackBridge::remoteSdlInputReady" in svc
print("Sequential Amethyst patches and direct remote surface ownership source checks PASS")
