#!/bin/sh
set -eu
cd "$(dirname "$0")"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
javac --release 8 -Xlint:all,-options -d "$build" src/main/java/mobilegpu/auth/*.java src/test/java/mobilegpu/auth/*.java
java -cp "$build" mobilegpu.auth.DeviceFlowTest
java -cp "$build" mobilegpu.auth.HttpsDeviceFlowHttpTest
java -cp "$build" mobilegpu.auth.AuthChallengeCodecTest
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -o "$build/auth_challenge_test" pc/auth_challenge_test.cpp
"$build/auth_challenge_test"
