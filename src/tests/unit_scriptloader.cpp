/*
    Unit tests for ScriptLoader, run against a real Lua 5.1 interpreter.
    The test scripts are in tests/scripts/, and the JSON library is the
    server's own lualibs/json.lua, so run the binary from src/.

    Build and run from src/:
        make unit && ./tests/unit_scriptloader
*/
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../scriptloader/ScriptLoader.h"
#include "../common/Logger.h"

using namespace scribble;

// Like assert(), but always evaluated: test expressions have side effects
// and must still run in NDEBUG builds.
#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed"\
                      << std::endl;                                           \
            std::abort();                                                     \
        }                                                                     \
    } while (0)

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

// ---- Helpers -------------------------------------------------------------

namespace {
class MemorySink : public LogSink {
public:
    void write(const LogString &line) override { lines.push_back(line); }

    bool contains(const std::string &text) const {
        for (const auto &line : lines) {
            if (line.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    std::vector<LogString> lines;
};

// Arguments passed to the Lua function test(), in call order.
std::vector<std::string> testCalls;

// Bound into Lua as test(value): records its argument.
int recordTestCall(lua_State *state) {
    const char *value = lua_tostring(state, -1);
    testCalls.emplace_back(value ? value : "");
    return 0;
}

// A loader with test() bound and lualibs/json.lua (dkjson) loaded.
void prepare(ScriptLoader &loader) {
    testCalls.clear();
    loader.addProc(recordTestCall, nullptr, "test");
    CHECK(loader.loadLib("lualibs/json.lua") == 0);
}
}  // namespace

// ---- Tests ---------------------------------------------------------------

void loadsScriptAndLibraryFiles() {
    ScriptLoader loader;
    prepare(loader);

    CHECK(loader.load("tests/scripts/test.lua") == 0);
}

void callPassesArgumentsAndLibraryIsAvailable() {
    ScriptLoader loader;
    prepare(loader);
    loader.load("tests/scripts/test.lua");
    SLArg args;
    args.emplace_back("HELLO");
    args.emplace_back("Hello");

    loader.call("init");
    loader.call("onMessage", args);

    // onMessage(desc, input) calls test(desc), then test(json.encode(...)).
    CHECK(testCalls.size() == 2);
    CHECK(testCalls[0] == "HELLO");
    CHECK(testCalls[1] == "{\"name\":\"hello\"}");
}

void reloadKeepsGlobalState() {
    ScriptLoader loader;
    prepare(loader);
    loader.load("tests/scripts/test.lua");
    loader.call("onMessage", SLArg{"HELLO", "Hello"});

    // Loading new code into the same loader keeps the globals set so far,
    // so a channel's script can be updated without losing its state.
    CHECK(loader.load("tests/scripts/test2.lua") == 0);
    CHECK(loader.loadText("test(global_test_var)") == 0);

    CHECK(testCalls.back() == "ONMESSAGE");
}

void callReportsRuntimeErrors() {
    MemorySink sink;
    Logger::Instance()->setSink(&sink);
    ScriptLoader loader;
    prepare(loader);
    loader.load("tests/scripts/test2.lua");

    // check() calls test("hello"), then the undefined sdf().
    loader.call("check");

    Logger::Instance()->setSink(nullptr);
    CHECK(testCalls.size() == 1 && testCalls[0] == "hello");
    CHECK(sink.contains("CALL ERROR"));
}

void loadTextReportsSyntaxErrors() {
    ScriptLoader loader;

    CHECK(loader.loadText("x = ") != 0);
}

void loadTextReportsRuntimeErrors() {
    ScriptLoader loader;

    CHECK(loader.loadText("error('boom')") != 0);
}

void loadTextSucceedsAfterAnError() {
    ScriptLoader loader;
    loader.loadText("x = ");

    CHECK(loader.loadText("y = 1") == 0);
    CHECK(loader.getValue_int("y") == 1);
}

int main() {
    // Keep test runs from writing logs/logger.txt.
    MemorySink quiet;
    Logger::Instance()->setSink(&quiet);
    RUN(loadsScriptAndLibraryFiles);
    RUN(callPassesArgumentsAndLibraryIsAvailable);
    RUN(reloadKeepsGlobalState);
    RUN(callReportsRuntimeErrors);
    Logger::Instance()->setSink(&quiet);
    RUN(loadTextReportsSyntaxErrors);
    RUN(loadTextReportsRuntimeErrors);
    RUN(loadTextSucceedsAfterAnError);
    Logger::Instance()->setSink(nullptr);
    std::cout << "All script loader tests passed" << std::endl;
    return 0;
}
