#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
if ! javac --release 8 -d "$tmp" $(find java/src -name '*.java') >"$tmp/java-compile.log" 2>&1; then cat "$tmp/java-compile.log"; j=1; else java -cp "$tmp" org.minecraftmobilegpu.protocol.WireTest >"$tmp/java.out"; cat "$tmp/java.out"; j=0; fi
if ! c++ -std=c++17 -Wall -Wextra -Werror -Icpp tests/wire_test.cpp -o "$tmp/wire_test"; then c=1; else "$tmp/wire_test" >"$tmp/cpp.out"; cat "$tmp/cpp.out"; c=0; fi
if [ "$j" -ne 0 ] || [ "$c" -ne 0 ]; then exit 1; fi
sed '/^PASS /d' "$tmp/java.out" >"$tmp/java.vectors"
sed '/^PASS /d' "$tmp/cpp.out" >"$tmp/cpp.vectors"
diff -u "$tmp/java.vectors" "$tmp/cpp.vectors"
echo 'PASS cross-language vector'
