// Unit tests for ThreadClass: start, stop and restart.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../common/ThreadClass.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void threadStartRunsSetupThenExecute() {
    CountingThread worker;

    bool started = worker.Start();
    while (worker.loops == 0) {
        std::this_thread::yield();
    }

    CHECK(started);
    CHECK(worker.setups == 1);
}

void threadStartFailsWhileRunning() {
    CountingThread worker;
    worker.Start();

    bool startedAgain = worker.Start();

    CHECK(!startedAgain);
}

void threadStopsWhenRequested() {
    CountingThread worker;
    worker.Start();

    worker.RequestStop();
    worker.Wait();

    CHECK(!worker.IsRunning());
}

void threadSecondWaitIsNoOp() {
    CountingThread worker;
    worker.Start();
    worker.RequestStop();
    worker.Wait();

    worker.Wait();

    CHECK(!worker.IsRunning());
}

void threadCanStartAgainAfterStopping() {
    CountingThread worker;
    worker.Start();
    worker.RequestStop();
    worker.Wait();

    bool restarted = worker.Start();
    worker.RequestStop();
    worker.Wait();

    CHECK(restarted);
    CHECK(worker.setups == 2);
}

}  // namespace

void runThreadTests() {
    RUN(threadStartRunsSetupThenExecute);
    RUN(threadStartFailsWhileRunning);
    RUN(threadStopsWhenRequested);
    RUN(threadSecondWaitIsNoOp);
    RUN(threadCanStartAgainAfterStopping);
}
