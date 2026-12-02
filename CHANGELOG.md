# Changelog

Notable changes to Scribble WebSocket Server. Each pull request that changes
behaviour adds a line under **Unreleased**; a release moves those lines under
its version.

## Unreleased

Changes since v1.2.0. The server's core was rewritten in this period, so
read **Behaviour changes** before upgrading.

### Behaviour changes
- Requests for a channel that doesn't exist are refused with `404 Not Found`
  before the connection is upgraded (#27).
- A client whose unfinished message grows past 16 MB is disconnected (#26).
- Ping is answered with Pong and Close is echoed with its status code; control
  frame payloads no longer reach channel scripts (#26).
- Building needs a C++20 compiler (GCC 10 or later) (#20).

### Fixes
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
