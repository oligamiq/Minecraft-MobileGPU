# MCPG v1 wire

Shared dependency-free Java 8 and C++17 implementations of the byte contract in
`docs/superpowers/specs/2026-12-31-aoa-remote-java.md`.

* Java: `java/src/main/java/org/minecraftmobilegpu/protocol/Wire.java`
* C++: `cpp/wire.hpp` (header-only, namespace `mcpg`)
* Test: `sh protocol/tests/run.sh` from repository root. Requires JDK and C++17 compiler.

Each encoded record is an independent USB transfer of at most 16,384 bytes.
Decode requires exactly one complete record (no trailing bytes), and rejects an
unknown or invalid header before allocating payload storage. Transport adapters
must distinguish EOF from truncation, close on errors and avoid partial-write
retry. Decode accepts the actual transfer size, not the allocated buffer size.
The codec does not recover from corrupt streams or infer USB read boundaries.
Sequence trackers are independent per direction; create fresh trackers for a
new connection, and close when the uint32 sequence is exhausted.

InputState tracks held keys and buttons for locally generated release events.
Call `releaseAll()` on RELEASE_ALL, loss, malformed input, focus loss and stop;
dispatch the returned events locally (their placeholder sequence is not a wire
sequence). User acceptance, nonce echo, per-direction type allowlists, actual
capture mode and device permission must be enforced by the session layer.

VideoAssembler accepts only validated VIDEO_CHUNK records with contiguous
offsets, one frame in flight, stable metadata, and a maximum allocation of
8 MiB. It returns an assembled encoded frame when the end flag is set. Reset on
disconnect or new configuration. Keyframe bit must be consistent on all chunks
of a frame. Decoder lifecycle and frame dropping policy are caller-owned.

Records 0x30-0x35 are launcher-only sign-in records (request, state,
result, cancel, one-time code) as defined in the spec; game sessions reject them. 0x36-0x3f
remain rejected.
