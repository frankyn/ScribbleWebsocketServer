CXX = g++
# Threads use std::jthread (C++20); GCC still needs -pthread to link it.
WARNINGS = -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wconversion -Wsign-conversion
CXXFLAGS = $(WARNINGS) -g -std=c++20 -pthread
LDLIBS = -pthread -llua5.1 -lmysqlclient
EXECUTABLE = Scribble

COMMON = common/Logger.cpp common/SocketClass.cpp common/TCPClient.cpp \
         common/TCPListener.cpp common/ThreadClass.cpp
PROTOCOL = protocols/rfc_6455/RFC_6455.cpp protocols/rfc_6455/sha1/sha1.cpp \
           protocols/rfc_6455/base64/base64.cpp
SCRIPTING = scriptloader/ScriptLoader.cc
STORAGE = mysql/MySQL.cpp
CORE = Connection.cpp ConnectionQueue.cpp Channel.cc ChannelRegistry.cpp \
       ChannelSynchronizer.cpp ChannelSelector.cpp ChannelLuaBindings.cpp ChannelHeartbeat.cpp \
       DatabaseChannelSource.cpp Console.cpp ServerConfig.cpp Server.cpp

SOURCES = main.cpp $(CORE) $(COMMON) $(PROTOCOL) $(SCRIPTING) $(STORAGE)
OBJECTS = $(addsuffix .o,$(basename $(SOURCES)))

# The vendored SHA-1 and base64 code is kept as published; only its
# narrowing conversions are exempt from the warnings above.
VENDORED = protocols/rfc_6455/sha1/sha1.o protocols/rfc_6455/base64/base64.o
$(VENDORED): WARNINGS += -Wno-conversion -Wno-sign-conversion

# All tests live in tests/; `make unit` builds every test binary.
#
# tests/unit_core needs no database, Lua or network. Each component's tests
# are in tests/<component>_tests.cpp; tests/unit_core.cpp runs them all.
CORE_TESTS = $(wildcard tests/*_tests.cpp)
TEST_SOURCES = tests/unit_core.cpp $(CORE_TESTS) tests/fakes.cpp Connection.cpp ConnectionQueue.cpp Channel.cc \
               ChannelRegistry.cpp ChannelSynchronizer.cpp ChannelSelector.cpp ChannelHeartbeat.cpp \
               Console.cpp $(COMMON) $(PROTOCOL)
TEST_OBJECTS = $(addsuffix .o,$(basename $(TEST_SOURCES)))

all: $(EXECUTABLE)

$(EXECUTABLE): $(OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

UNIT_BINARIES = tests/unit_core tests/unit_lua_bindings tests/unit_scriptloader tests/unit_mysql

unit: $(UNIT_BINARIES)

tests/unit_core: $(TEST_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread

# The Lua bindings, run against a real Lua 5.1 interpreter.
LUA_TEST_SOURCES = tests/unit_lua_bindings.cpp ChannelLuaBindings.cpp Channel.cc Connection.cpp \
                   $(SCRIPTING) $(COMMON) $(PROTOCOL)
LUA_TEST_OBJECTS = $(addsuffix .o,$(basename $(LUA_TEST_SOURCES)))

tests/unit_lua_bindings: $(LUA_TEST_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread -llua5.1

# ScriptLoader, run against a real Lua 5.1 interpreter.
SCRIPT_TEST_SOURCES = tests/unit_scriptloader.cpp $(SCRIPTING) common/Logger.cpp
SCRIPT_TEST_OBJECTS = $(addsuffix .o,$(basename $(SCRIPT_TEST_SOURCES)))

tests/unit_scriptloader: $(SCRIPT_TEST_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread -llua5.1

# The MySQL wrapper. Building needs only libmysqlclient; running needs a
# database (see tests/unit_mysql.cpp).
MYSQL_TEST_SOURCES = tests/unit_mysql.cpp $(STORAGE) common/Logger.cpp
MYSQL_TEST_OBJECTS = $(addsuffix .o,$(basename $(MYSQL_TEST_SOURCES)))

tests/unit_mysql: $(MYSQL_TEST_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread -lmysqlclient

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.o: %.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@


clean:
	rm -f $(OBJECTS) $(TEST_OBJECTS) $(LUA_TEST_OBJECTS) $(SCRIPT_TEST_OBJECTS) \
	      $(MYSQL_TEST_OBJECTS) $(EXECUTABLE) $(UNIT_BINARIES)

.PHONY: all unit clean

# Static analysis with the repo's .clang-tidy (vendored sha1/base64 skipped).
TIDY_SOURCES = $(filter-out protocols/rfc_6455/sha1/% protocols/rfc_6455/base64/%,$(SOURCES)) \
               tests/unit_core.cpp $(CORE_TESTS) tests/fakes.cpp tests/unit_lua_bindings.cpp \
               tests/unit_scriptloader.cpp tests/unit_mysql.cpp

# CI runs `make tidy TIDY_FLAGS=--warnings-as-errors=*` so any finding fails.
CLANG_TIDY ?= clang-tidy
TIDY_FLAGS ?=

tidy:
	$(CLANG_TIDY) --quiet $(TIDY_FLAGS) $(TIDY_SOURCES) -- $(CXXFLAGS) -I.

.PHONY: tidy
