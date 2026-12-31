#!/usr/bin/env python3
"""Source-level validation of the pending Amethyst patch; no upstream changes."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT = Path(__file__).resolve().parents[2]
UP = ROOT / "Amethyst-Android"
PATCH = ROOT / "android/patches/amethyst-input.patch"
with tempfile.TemporaryDirectory() as d:
    temp = Path(d)
    for name in re.findall(r"^--- a/(.+)$", PATCH.read_text(), re.M):
        p = temp / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes((UP / name).read_bytes())
    subprocess.run(["git", "apply", str(PATCH)], cwd=temp, check=True)
    source = (temp / "app_pojavlauncher/src/main/java/net/kdt/pojavlaunch/EfficientAndroidLWJGLKeycode.java").read_text()
    assert "sLwjglKeycodes[index] != lwjglGlfwKeycode" in source, "reject unmapped GLFW keys; default index zero is not a valid reverse mapping"
    assert "GLFW_KEY_LAST + 1" in source
    native = (temp / "app_pojavlauncher/src/main/jni/input_bridge_v3.c").read_text()
    assert "key > 348" in native and "action > 2" in native
    assert "(jbyte) (action != 0)" in native
    for version in ("3.3.3", "3.4.1"):
        src = (temp / f"jre_lwjgl3glfw/lwjgl-{version}/src/main/java/org/lwjgl/glfw/GLFW.java").read_text()
        assert "GLFW_KEY_LAST - 31 + 1" in src and "return GLFW_KEY_LAST;}" not in src
print("Amethyst source-level mapping/bounds check PASS")
