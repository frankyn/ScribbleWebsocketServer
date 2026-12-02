// Unit tests for ChannelSynchronizer: adding new channels and queueing script updates.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../ChannelRegistry.h"
#include "../ChannelSynchronizer.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void synchronizerStartsNewChannels() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");

    bool synced = sync.sync();

    CHECK(synced);
    CHECK(factory.created.size() == 1);
    CHECK(factory.created[0]->started);
    CHECK(registry.find("chat") == factory.created[0]);
}

void synchronizerLeavesUnchangedScriptAlone() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.sync();

    bool synced = sync.sync();

    CHECK(synced);
    CHECK(factory.created.size() == 1);
    CHECK(factory.created[0]->pendingScript.empty());
}

void synchronizerQueuesChangedScriptOnExistingChannel() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.sync();
    source.records[0].script = "v2";

    sync.sync();

    CHECK(factory.created.size() == 1);
    CHECK(factory.created[0]->pendingScript == "v2");
}

void synchronizerAddsChannelsThatAppearLater() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.sync();
    source.put(2, "Draw", "draw", "d1");

    sync.sync();

    CHECK(factory.created.size() == 2);
    CHECK(registry.size() == 2);
}

void synchronizerReportsUnreadableSource() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.available = false;

    bool synced = sync.sync();

    CHECK(!synced);
}

void synchronizerSyncsOnFirstDueCheck() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");

    bool synced = sync.syncIfDue(at(1000));

    CHECK(synced);
    CHECK(factory.created.size() == 1);
}

void synchronizerSkipsSyncBeforeIntervalElapses() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.syncIfDue(at(1000));
    source.put(2, "Draw", "draw", "d1");

    sync.syncIfDue(at(1010));  // too soon

    CHECK(factory.created.size() == 1);
}

void synchronizerSyncsAfterIntervalElapses() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.syncIfDue(at(1000));
    source.put(2, "Draw", "draw", "d1");

    sync.syncIfDue(at(1031));

    CHECK(factory.created.size() == 2);
}

void synchronizerSkipsChannelsThatFailToCreate() {
    FakeChannelSource source;
    ThrowingChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");

    bool synced = sync.sync();

    CHECK(synced);  // the source was read; the bad channel is skipped
    CHECK(registry.size() == 0);
}

void synchronizerSkipsChannelsThatFailToStart() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    factory.failStart = true;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "broken script");

    bool synced = sync.sync();

    CHECK(synced);
    CHECK(registry.size() == 0);
}

void synchronizerSurvivesChannelsThatThrowOnStart() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    factory.throwOnStart = true;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");

    bool synced = sync.sync();  // must not throw

    CHECK(synced);
    CHECK(registry.size() == 0);
}

void synchronizerRetriesChannelsThatFailedToStart() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    factory.failStart = true;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));
    source.put(1, "Chat", "chat", "v1");
    sync.sync();
    factory.failStart = false;

    sync.sync();

    CHECK(registry.exists("chat"));
}

}  // namespace

void runChannelSynchronizerTests() {
    RUN(synchronizerStartsNewChannels);
    RUN(synchronizerLeavesUnchangedScriptAlone);
    RUN(synchronizerQueuesChangedScriptOnExistingChannel);
    RUN(synchronizerAddsChannelsThatAppearLater);
    RUN(synchronizerReportsUnreadableSource);
    RUN(synchronizerSyncsOnFirstDueCheck);
    RUN(synchronizerSkipsSyncBeforeIntervalElapses);
    RUN(synchronizerSyncsAfterIntervalElapses);
    RUN(synchronizerSkipsChannelsThatFailToCreate);
    RUN(synchronizerSkipsChannelsThatFailToStart);
    RUN(synchronizerSurvivesChannelsThatThrowOnStart);
    RUN(synchronizerRetriesChannelsThatFailedToStart);
}
