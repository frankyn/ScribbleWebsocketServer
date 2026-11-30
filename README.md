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
make -C src tidy
```

Using `cmake` (generates `compile_commands.json` and runs all unit tests):
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Sanitizer verification (ASan/UBSan or TSan):
```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure

cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer"
cmake --build build-tsan -j && ctest --test-dir build-tsan --output-on-failure
```

# Usage

Import `src/config/scribble.sql`, copy `src/config/config.lua.example` to `src/config/config.lua` with your MySQL credentials, then run:

```bash
cd src
./Scribble

console:
	help - list of commands
	connected - connected user count
	channels - list of channels
	quit - stop server
```
