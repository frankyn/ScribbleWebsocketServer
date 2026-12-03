# Changelog

Notable changes to Scribble WebSocket Server. Each pull request that changes
behaviour adds a line under **Unreleased**; a release moves those lines under
its version.

## Unreleased

### Behaviour changes
- The console's `channels` command shows each channel's connect ID (the
  path clients use, `ws://host:port/<id>`) with its display name in
  brackets, instead of the display name only (#64).

### Tests and CI
- The end-to-end suite moved from `tests/e2e.py` to `internal/tests/e2e.py`.
  `internal/` holds tooling for developing and testing the server, not
  part of the server itself (#66).

## v2.0.0

Changes since v1.2.0. The server's core was rewritten in this period, so
read **Behaviour changes** before upgrading.

### Behaviour changes
- The opening handshake is checked against RFC 6455: a `GET` over HTTP/1.1
  or later, `Upgrade: websocket`, `Connection: upgrade`, version 13 and a
  key are required, header names are case-insensitive, and a query string
  is ignored when picking the channel. Other requests get
  `400 Bad Request` (#55).
- Client frames must be masked and use no reserved bits or opcodes, and
  control frames must be short and unfragmented. A client that breaks these
  rules is sent Close `1002` and disconnected (#58).
- A full channel refuses new clients with `503 Service Unavailable` before
  upgrading; a client turned away after upgrading gets Close `1013` (#56).
- A connection that sends no complete handshake within the timeout is
  closed, however slowly it sends (#54).
- A connection that reuses an ID already in its channel is refused instead
  of replacing the first one (#53).
- A client that stops reading is disconnected once 16 MB of messages are
  waiting for it, instead of stalling its channel (#59).
- Heartbeats and channel syncs run on their own thread every
  `beat_interval_ms` (optional, default 1000), so they no longer depend on
  new connections arriving (#51).
- Requests for a channel that doesn't exist are refused with `404 Not Found`
  before the connection is upgraded (#27).
- A client whose unfinished message grows past 16 MB is disconnected (#26).
- Ping is answered with Pong and Close is echoed with its status code; control
  frame payloads no longer reach channel scripts (#26).
- Building needs a C++20 compiler (GCC 10 or later) (#20).

### Fixes
- Sending to clients no longer blocks the channel's thread (#59).
- A channel script with a syntax or runtime error no longer stops the
  server: the channel is retried on the next sync, and a failed reload keeps
  the previous script (#57).
- `log` and `disconnectUser` read the right Lua argument when a script
  passes more than one (#52).
- RFC 6455 framing: 64-bit payload lengths, FIN handling, bounds checks and
  large frames (#21).
- The read path drains edge-triggered sockets, the opening handshake has a
  timeout, and writing to a closed client no longer raises SIGPIPE (#22).
- The build and the sample channel work again (#14).

### Internals
- `ListenerClass` is replaced by `Server`, with `main.cpp` as the only place
  that picks concrete implementations (#15–#19). Channels, routing, syncing
  and storage sit behind small interfaces; see the Design section of the
  README.
- C++20 and `std::jthread` throughout, the standard library instead of C
  calls (#20), `std::unique_ptr` for owned objects (#29), all project code in
  `namespace scribble` (#25).
- Stricter compiler warnings (#30) and a `.clang-tidy` config with
  `make tidy` (#23, #24).

### Tests and CI
- Unit tests for the core with test doubles, no database or network needed
  (#15–#19), in their own workflow (#33).
- An end-to-end WebSocket suite against a live server (#28) and a browser
  chat client with a self-test (#13).
- clang-tidy runs on every pull request (#31).
- All unit tests live in `src/tests/` and build with `make -C src unit`; the
  RFC 6455 tests run as part of `unit_core`, and the per-folder test
  Makefiles are gone (#61).
- The sample script counts heartbeats so tests can check that `onBeat`
  runs (#32).

## v1.2.0

Earlier history is in the git log and the GitHub releases.
