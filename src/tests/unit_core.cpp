/*
    Unit tests for the server core. No database, Lua runtime or network
    listener is needed: collaborators are replaced with fakes through the
    interfaces in ChannelInterfaces.h and WSProtocol.h. The RFC 6455
    tests run the real protocol on in-memory strings.

    Each component's tests are in their own file, <component>_tests.cpp,
    sharing the helpers in test_support.h. This file runs them all.

    Build and run from src/:
        make unit && ./tests/unit_core
*/
#include <iostream>

#include "../common/Logger.h"
#include "fakes.h"
#include "test_support.h"

using namespace scribble;

int main() {
    // Keep test runs from writing logs/logger.txt.
    MemoryLogSink quiet;
    Logger::Instance()->setSink(&quiet);
    runLoggerTests();
    Logger::Instance()->setSink(&quiet);  // the logger tests change the sink
    runThreadTests();
    runConnectionQueueTests();
    runConnectionTests();
    runChannelRegistryTests();
    runChannelSynchronizerTests();
    runChannelSelectorTests();
    runChannelTests();
    runChannelHeartbeatTests();
    runConsoleTests();
    runProtocolTests();
    Logger::Instance()->setSink(nullptr);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
