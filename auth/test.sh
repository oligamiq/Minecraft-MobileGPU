#!/bin/sh
set -eu
cd "$(dirname "$0")"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
javac --release 8 -Xlint:all,-options -d "$build" src/main/java/mobilegpu/auth/*.java src/test/java/mobilegpu/auth/*.java
java -cp "$build" mobilegpu.auth.DeviceFlowTest
