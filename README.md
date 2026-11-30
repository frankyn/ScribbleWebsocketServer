# Scribble Websocket Server

A C++20 hobby project started in 2012, refactored around SOLID principles.

# Environment Reqs:
```bash
sudo apt-get install g++ cmake pkg-config liblua5.1-0-dev libmysqlclient-dev clang-tidy
```

# Build & Test

Using `make` (inside `src/`):
```bash
make -C src
make -C src unit
```

Using `cmake` (generates `compile_commands.json` for `clang-tidy` and runs all unit tests):
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Static analysis with `clang-tidy`:
```bash
clang-tidy -p build src/*.cpp src/*.cc src/common/*.cpp src/mysql/*.cpp src/protocols/rfc_6455/*.cpp src/protocols/rfc_6455/base64/*.cpp src/protocols/rfc_6455/sha1/*.cpp src/scriptloader/*.cc
```

# Usage

```bash
cd src
./Scribble

console:
	help - a list of commands
	connected - connected user count
	channels - list of channels
	quit - stop server
```
