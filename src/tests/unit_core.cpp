/*
    Unit tests for the server core. No database, Lua runtime or network
    listener is needed: collaborators are replaced with fakes through the
    interfaces in ChannelInterfaces.h and WSProtocol.h.

    Build and run from src/:
        make unit && ./tests/unit_core
*/
#include <cassert>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

#include "../common/Logger.h"

// ---- Fakes ---------------------------------------------------------------

class MemoryLogSink : public LogSink {
public:
    void write(const LogString &line) { lines.push_back(line); }

    std::vector<LogString> lines;
};

// ---- Helpers -------------------------------------------------------------

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

// ---- Tests ---------------------------------------------------------------

void loggerWritesToInjectedSink() {
    MemoryLogSink sink;
    Logger::Instance()->setSink(&sink);
    Log("hello");
    Logger::Instance()->setSink(NULL);
    assert(sink.lines.size() == 1 && sink.lines[0] == "hello");
}

int main() {
    // Keep test runs from writing logs/logger.txt.
    MemoryLogSink quiet;
    Logger::Instance()->setSink(&quiet);

    RUN(loggerWritesToInjectedSink);
    Logger::Instance()->setSink(&quiet);

    Logger::Instance()->setSink(NULL);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
