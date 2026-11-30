# Scrible Websocket Server
[![Build Status][circleci-badge]][circleci-link]

A c++ hobby project started in 2012. 

# Environment Reqs:
```
$ sudo apt-get install liblua5.1-0-dev libmysqlclient-dev 
```

# Build

```
$ cd src
$ make            # builds ./Scribble
$ make unit       # builds ./tests/unit_core (no database needed)
```

# Usage

Copy `src/config/config.lua.example` to `src/config/config.lua`, fill in the
MySQL settings, load `src/config/scribble.sql`, then run from `src/`:

```
$ ./Scribble

console:
	help - list of commands
	connected - connected user count
	channels - list of channels
	quit - exit program
```

# Design

Concrete choices (MySQL, Lua, RFC 6455) are made only in `main.cpp`; the rest
of the server depends on small interfaces:

| Component | Responsibility | Depends on |
|---|---|---|
| `Server` | accept loop, beats, start/stop | `ChannelRegistry`, `ChannelSynchronizer`, `WSProtocolFactory` |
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
[circleci-badge]: https://circleci.com/gh/frankyn/ScribbleWebsocketServer/tree/master.svg?style=svg
[circleci-link]: https://circleci.com/gh/frankyn/ScribbleWebsocketServer/tree/master

