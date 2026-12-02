// Unit tests for ChannelHeartbeat: scheduled beats and channel syncs.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../ChannelHeartbeat.h"
#include "../ChannelRegistry.h"
#include "../ChannelSynchronizer.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void heartbeatBeatsOnScheduleWithoutConnections() {
    FakeChannelSource source;
    source.put(1, "Chat", "chat", "-- script");
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer synchronizer(source, factory, registry, std::chrono::seconds(60));
    synchronizer.sync();
    ChannelHeartbeat heartbeat(registry, synchronizer, std::chrono::milliseconds(20));

    heartbeat.Start();
    bool beatTwice = waitFor([&] { return factory.created[0]->beats >= 2; });
    heartbeat.RequestStop();
    heartbeat.Wait();

    CHECK(beatTwice);
}

void heartbeatDoesNotBeatBeforeInterval() {
    FakeChannelSource source;
    source.put(1, "Chat", "chat", "-- script");
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer synchronizer(source, factory, registry, std::chrono::seconds(60));
    synchronizer.sync();
    ChannelHeartbeat heartbeat(registry, synchronizer, std::chrono::seconds(60));

    heartbeat.Start();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    heartbeat.RequestStop();
    heartbeat.Wait();

    CHECK(factory.created[0]->beats == 0);
}

void heartbeatSyncsNewChannels() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer synchronizer(source, factory, registry, std::chrono::seconds(0));
    synchronizer.sync();
    ChannelHeartbeat heartbeat(registry, synchronizer, std::chrono::seconds(60));
    source.put(1, "Chat", "chat", "-- script");

    heartbeat.Start();
    // A sync interval of 0 s syncs once the clock moves past the last sync.
    bool added = waitFor([&] { return registry.exists("chat"); });
    heartbeat.RequestStop();
    heartbeat.Wait();

    CHECK(added);
}

void heartbeatStopsPromptly() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer synchronizer(source, factory, registry, std::chrono::seconds(60));
    ChannelHeartbeat heartbeat(registry, synchronizer, std::chrono::seconds(60));
    heartbeat.Start();
    auto started = std::chrono::steady_clock::now();

    heartbeat.RequestStop();
    heartbeat.Wait();

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::milliseconds(500));
}

}  // namespace

void runChannelHeartbeatTests() {
    RUN(heartbeatBeatsOnScheduleWithoutConnections);
    RUN(heartbeatDoesNotBeatBeforeInterval);
    RUN(heartbeatSyncsNewChannels);
    RUN(heartbeatStopsPromptly);
}
