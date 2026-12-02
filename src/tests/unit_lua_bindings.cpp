/*
    Unit tests for ChannelLuaBindings, run against a real Lua 5.1
    interpreter with a recording ChannelActions in place of a channel.

    Build and run from src/:
        make unit && ./tests/unit_lua_bindings
*/
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../ChannelLuaBindings.h"
#include "../common/Logger.h"

using namespace scribble;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed"\
                      << std::endl;                                           \
            std::abort();                                                     \
        }                                                                     \
    } while (0)

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

namespace {
class MemorySink : public LogSink {
public:
    void write(const LogString &line) override { lines.push_back(line); }

    std::vector<LogString> lines;
};

// Records each action as "name|arg|arg".
class RecordingActions : public ChannelActions {
public:
    int broadcast(const std::string &fromID, const std::string &message) override {
        calls.push_back("broadcast|" + fromID + "|" + message);
        return 1;
    }

    int sendTo(const std::string &connectionID, const std::string &message) override {
        calls.push_back("sendTo|" + connectionID + "|" + message);
        return 1;
    }

    void disconnect(const std::string &connectionID) override {
        calls.push_back("disconnect|" + connectionID);
    }

    std::vector<std::string> calls;
};

// Runs `source` with the bindings installed and returns the actions taken.
std::vector<std::string> run(const std::string &source) {
    RecordingActions actions;
    ScriptLoader script;
    ChannelLuaBindings::install(script, &actions);
    script.loadText(source);
    return actions.calls;
}
}  // namespace

void disconnectUserTakesFirstArgument() {
    std::vector<std::string> calls = run("disconnectUser('abc', 'spamming')");

    CHECK(calls.size() == 1 && calls[0] == "disconnect|abc");
}

void broadcastAndSendToTakeArgumentsInOrder() {
    std::vector<std::string> calls = run("broadcast('me', 'hi'); sendTo('you', 'yo')");

    CHECK(calls.size() == 2);
    CHECK(calls[0] == "broadcast|me|hi");
    CHECK(calls[1] == "sendTo|you|yo");
}

void logWritesFirstArgument() {
    MemorySink sink;
    Logger::Instance()->setSink(&sink);

    run("log('first', 'second')");
    Logger::Instance()->setSink(nullptr);

    bool logged = false;
    for (const LogString &line : sink.lines) {
        logged = logged || line == "Lua: first";
    }
    CHECK(logged);
}

int main() {
    MemorySink quiet;
    Logger::Instance()->setSink(&quiet);
    RUN(disconnectUserTakesFirstArgument);
    RUN(broadcastAndSendToTakeArgumentsInOrder);
    RUN(logWritesFirstArgument);
    Logger::Instance()->setSink(nullptr);
    std::cout << "All Lua binding tests passed" << std::endl;
    return 0;
}
