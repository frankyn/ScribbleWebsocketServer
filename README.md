# Scrible Websocket Server

A c++ hobby project started in 2012. 

# Environment Reqs:

A C++20 compiler with `std::jthread` support (GCC 10+ or Clang 17+ with libstdc++), plus:

```
$ sudo apt-get install liblua5.1-0-dev libmysqlclient-dev
```

# Build

```
$ cd src
$ make            # builds ./Scribble
$ make unit       # builds every test binary in ./tests
```

All tests are in `src/tests/`; run them from `src/`:

| Binary | Covers | Needs |
|---|---|---|
| `./tests/unit_core` | core components and RFC 6455 framing | nothing |
| `./tests/unit_lua_bindings` | Lua bindings for channel actions | Lua 5.1 |
| `./tests/unit_scriptloader` | the Lua script loader | Lua 5.1 |
| `./tests/unit_mysql` | the MySQL wrapper | a MySQL server: set `TEST_HOST`, `TEST_USER`, `TEST_DATABASE` and `TEST_PASS` |

# Static analysis

The repo's `.clang-tidy` sets the checks every PR should pass. With
clang-tidy 18 or newer installed (`sudo apt-get install clang-tidy`):

```
$ cd src
$ make tidy       # should print no warnings
```

Fix new findings, or add a `// NOLINT(check-name)` comment that says why
the code is correct. Every pull request runs the same check in CI
(`.github/workflows/clang-tidy.yml`), where any finding fails the build.
The vendored `protocols/rfc_6455/sha1` and `base64`
code is not checked.

# Usage

Copy `src/config/config.lua.example` to `src/config/config.lua`, fill in the
MySQL settings, load `src/config/scribble.sql`, then run from `src/`:

```
$ ./Scribble

console:
	help - list of commands
	connected - connected user count
	channels - list of channels: connect ID (display name)
	quit - exit program
```

# Continuous integration

Each pull request runs two GitHub Actions workflows, so a failure shows
which kind of test broke:

| Workflow | File | Runs |
|---|---|---|
| Unit tests | `.github/workflows/unit-tests.yml` | every binary from `make unit` (`unit_core`, Lua bindings, script loader, MySQL) |
| End-to-end tests | `.github/workflows/e2e.yml` | builds the server, then `internal/tests/e2e.py` and the browser self-test against it |

# End-to-end tests

`internal/` holds tooling for developing and testing the server; nothing in
it is built into or shipped with the server.

`internal/tests/e2e.py` checks a running server over real sockets, using only the
Python 3 standard library. Start the server with the sample channel loaded,
then:

```
$ python3 internal/tests/e2e.py 1035 scribblechat_channel
```

It covers the handshake (including one split mid-header), 16/64-bit lengths,
bursts, fragments, ping/pong, close, 404 for unknown channels, silent clients
and peers that reset, and exits non-zero if any check fails. Run it before
opening a PR that touches the server.

# Design

All project code is in `namespace scribble` (vendored `sha1`/`base64` and
`main()` stay global). Concrete choices (MySQL, Lua, RFC 6455) are made only in `main.cpp`; the rest
of the server depends on small interfaces:

| Component | Responsibility | Depends on |
|---|---|---|
| `Server` | accept loop, start/stop | `ChannelRegistry`, `ChannelSynchronizer`, `WSProtocolFactory` |
| `ChannelHeartbeat` | beats and channel syncs on a schedule | `ChannelRegistry`, `ChannelSynchronizer` |
| `ChannelSelector` | handshake and route new sockets | `ConnectionQueue`, `WSProtocolFactory`, `ChannelDirectory` |
| `ChannelSynchronizer` | add new channels, queue script updates | `ChannelSource`, `ChannelFactory` |
| `ChannelRegistry` | own running channels (thread-safe) | `ManagedChannel` |
| `Channel` | connections and script events | `ScriptEngine` |
| `ChannelLuaBindings` | expose `ChannelActions` to Lua | `ChannelActions` |
| `DatabaseChannelSource` | read the `apps` table | `Database` |
| `Connection` | socket, buffering, message framing | `WSProtocol` |
| `Console` | operator commands | `ServerStatus` (via handlers) |

Interfaces live in `ChannelInterfaces.h`, `protocols/WSProtocol.h`,
`scriptloader/ScriptEngine.h`, `mysql/Database.h` and `common/Logger.h`
(`LogSink`).

# Examples

- [`examples/chat`](examples/chat): a browser chat client with a one-click
  self-test, for testing the server end to end.


# Contributing

- Branch each change from `master` and open one pull request for it. Pull
  requests are squash-merged, so each lands as a single commit on `master`.
- To pick up later changes on `master`, rebase your branch onto it instead of
  merging `master` in.
- When a change depends on another open pull request, wait for that one to
  merge and then rebase, rather than stacking branches and merging fixes up
  the stack.
- Add a line under **Unreleased** in [CHANGELOG.md](CHANGELOG.md) for any
  change users or operators would notice.
