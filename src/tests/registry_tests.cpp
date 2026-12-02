// Unit tests for ChannelRegistry: adding, routing, beating and stopping channels.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../ChannelRegistry.h"
#include "../Connection.h"
#include "../protocols/rfc_6455/RFC_6455.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void registryAddAcceptsNewKey() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    auto owned = std::make_unique<FakeChannel>(record);
    FakeChannel *chat = owned.get();

    bool added = registry.add("chat", std::move(owned));

    CHECK(added);
    CHECK(registry.find("chat") == chat);
}

void registryAddRejectsDuplicateKey() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", std::make_unique<FakeChannel>(record));

    bool added = registry.add("chat", std::make_unique<FakeChannel>(record));  // duplicate is destroyed

    CHECK(!added);
    CHECK(registry.size() == 1);
}

void registryExistsReportsOnlyKnownChannels() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", std::make_unique<FakeChannel>(record));

    bool chatExists = registry.exists("chat");
    bool missingExists = registry.exists("missing");

    CHECK(chatExists);
    CHECK(!missingExists);
}

void registryRouteRejectsUnknownChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", std::make_unique<FakeChannel>(record));
    std::unique_ptr<Connection> connection;

    bool routed = registry.route("missing", connection);

    CHECK(!routed);
}

void registryRouteHandsConnectionToChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    auto owned = std::make_unique<FakeChannel>(record);
    FakeChannel *chat = owned.get();
    registry.add("chat", std::move(owned));
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    auto connection = std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>());

    bool routed = registry.route("chat", connection);  // ownership moves to channel

    CHECK(routed);
    CHECK(chat->usersConnected() == 1);
    CHECK(registry.usersConnected() == 1);
    ::close(fds[1]);
}

void registryNamesListsChannels() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", std::make_unique<FakeChannel>(record));

    std::string names = registry.names();

    CHECK(names == "chat (Chat)\n");
}

void registryBeatAllBeatsEachChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    auto owned = std::make_unique<FakeChannel>(record);
    FakeChannel *chat = owned.get();
    registry.add("chat", std::move(owned));

    registry.beatAll();

    CHECK(chat->beats == 1);
}

void registryStopAllStopsEachChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    auto owned = std::make_unique<FakeChannel>(record);
    FakeChannel *chat = owned.get();
    registry.add("chat", std::move(owned));

    registry.stopAll();

    CHECK(chat->stopped);
}

void registryHasRoomOnlyInChannelsThatAreNotFull() {
    ChannelRegistry registry;
    auto open = std::make_unique<FakeChannel>(ChannelRecord{1, "Open", "open", ""});
    auto full = std::make_unique<FakeChannel>(ChannelRecord{2, "Full", "full", ""});
    full->full = true;
    registry.add("open", std::move(open));
    registry.add("full", std::move(full));

    CHECK(registry.hasRoom("open"));
    CHECK(!registry.hasRoom("full"));
    CHECK(!registry.hasRoom("missing"));
}

void registryBeatsWithoutHoldingItsLock() {
    // A channel whose beat waits until the registry answers a lookup.
    class SlowChannel : public FakeChannel {
    public:
        SlowChannel(ChannelRegistry &channelRegistry, ChannelRecord channelRecord)
                : FakeChannel(std::move(channelRecord)), registry(channelRegistry) {}

        void doBeat() override { lookedUp = registry.exists("other"); }

        ChannelRegistry &registry;
        bool lookedUp{false};
    };
    ChannelRegistry registry;
    auto owned = std::make_unique<SlowChannel>(registry, ChannelRecord{1, "Slow", "slow", ""});
    SlowChannel *slow = owned.get();
    registry.add("slow", std::move(owned));
    registry.add("other", std::make_unique<FakeChannel>(ChannelRecord{2, "Other", "other", ""}));

    // With the lock held during beats, exists() would deadlock here.
    registry.beatAll();

    CHECK(slow->lookedUp);
}

}  // namespace

void runChannelRegistryTests() {
    RUN(registryAddAcceptsNewKey);
    RUN(registryAddRejectsDuplicateKey);
    RUN(registryExistsReportsOnlyKnownChannels);
    RUN(registryRouteRejectsUnknownChannel);
    RUN(registryRouteHandsConnectionToChannel);
    RUN(registryNamesListsChannels);
    RUN(registryBeatAllBeatsEachChannel);
    RUN(registryStopAllStopsEachChannel);
    RUN(registryHasRoomOnlyInChannelsThatAreNotFull);
    RUN(registryBeatsWithoutHoldingItsLock);
}
