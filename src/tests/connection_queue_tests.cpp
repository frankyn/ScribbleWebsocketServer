// Unit tests for ConnectionQueue: the hand-off from the listener to the selectors.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../ConnectionQueue.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void connectionQueueHandsOffInOrder() {
    ConnectionQueue queue;
    queue.push(7);
    queue.push(9);
    int first = 0, second = 0;

    bool poppedFirst = queue.pop(first, 10);
    bool poppedSecond = queue.pop(second, 10);

    CHECK(poppedFirst && first == 7);
    CHECK(poppedSecond && second == 9);
}

void connectionQueuePopTimesOutWhenEmpty() {
    ConnectionQueue queue;
    int desc = 0;

    bool popped = queue.pop(desc, 10);

    CHECK(!popped);
}

void connectionQueueWakesWaitingConsumer() {
    ConnectionQueue queue;
    int received = 0;
    std::thread consumer([&] { queue.pop(received, 2000); });

    queue.push(42);
    consumer.join();

    CHECK(received == 42);
}

}  // namespace

void runConnectionQueueTests() {
    RUN(connectionQueueHandsOffInOrder);
    RUN(connectionQueuePopTimesOutWhenEmpty);
    RUN(connectionQueueWakesWaitingConsumer);
}
