#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "../common/ILogger.h"
#include "ScriptLoader.h"

using namespace scribble;

namespace {

int testCallback(lua_State* state) {
    const char* raw = lua_tostring(state, -1);
    const std::string str = (raw != nullptr) ? std::string(raw) : "";
    std::cout << "LUA ARG: " << str << '\n';
    lua_pushstring(state, "TESTING: test() lua to c call");
    return 1;
}

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

void runScriptLoaderTests() {
    NullLogger logger;
    ScriptLoader scriptLoader(logger);

    SLArg args;
    args.emplace_back("HELLO");
    args.emplace_back("Hello");

    scriptLoader.addProc(testCallback, nullptr, "test");
    check(scriptLoader.loadLib("testlib.lua"), "loadLib(testlib.lua) failed");
    check(scriptLoader.load("test.lua"), "load(test.lua) failed");
    check(scriptLoader.call("init"), "call(init) failed");
    check(scriptLoader.call("onMessage", args), "call(onMessage) failed");

    // Check runtime globals survive reload and runtime errors do not crash
    check(scriptLoader.load("test2.lua"), "load(test2.lua) failed");
    check(!scriptLoader.call("check"),
          "call(check) should fail cleanly on undefined sdf()");

    // Verify table value extraction against config.lua.example
    check(scriptLoader.load("../config/config.lua.example"),
          "load(config.lua.example) failed");
    check(scriptLoader.focusVar("config"), "focusVar(config) failed");
    check(scriptLoader.getTableValue_int("port") == 1035, "port mismatch");
    check(scriptLoader.getTableValue_int("channel_selectors") == 5,
          "channel_selectors mismatch");
    check(scriptLoader.getTableValue_str("db_host") == "<MYSQL_HOST>",
          "db_host mismatch");
}

}  // namespace

int main() {
    try {
        runScriptLoaderTests();
        std::cout << "unit_scriptloader: all tests passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "ScriptLoader unit test failed: " << ex.what() << '\n';
        return 1;
    }
}
