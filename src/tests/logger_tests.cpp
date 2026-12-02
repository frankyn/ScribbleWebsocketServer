// Unit tests for Logger and its injectable LogSink.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../common/Logger.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void loggerWritesToInjectedSink() {
    MemoryLogSink sink;
    Logger::Instance()->setSink(&sink);

    Log("hello");
    Logger::Instance()->setSink(nullptr);

    CHECK(sink.lines.size() == 1 && sink.lines[0] == "hello");
}

}  // namespace

void runLoggerTests() {
    RUN(loggerWritesToInjectedSink);
}
