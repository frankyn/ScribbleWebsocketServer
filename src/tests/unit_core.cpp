/*
    Unit tests for the server core. No database, Lua runtime or network
    listener is needed: collaborators are replaced with fakes through the
    interfaces in ChannelInterfaces.h and WSProtocol.h.

    Build and run from src/:
        make unit && ./tests/unit_core
*/
#include <atomic>
#include <cstdlib>
#include <chrono>
#include <fcntl.h>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#include "../Channel.h"
#include "../ChannelHeartbeat.h"
#include "../ChannelInterfaces.h"
#include "../ChannelRegistry.h"
#include "../ChannelSelector.h"
#include "../ChannelSynchronizer.h"
#include "../Connection.h"
#include "../ConnectionQueue.h"
#include "../Console.h"
#include "../protocols/rfc_6455/RFC_6455.h"
#include "fakes.h"

using namespace scribble;

// Like assert(), but always evaluated: test expressions have side effects
// and must still run in NDEBUG builds.
#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed"\
                      << std::endl;                                           \
            std::abort();                                                     \
        }                                                                     \
    } while (0)

// ---- Helpers -------------------------------------------------------------

static const std::string HANDSHAKE =
        "GET /chat HTTP/1.1\r\nHost: server.example.com\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Origin: http://example.com\r\nSec-WebSocket-Version: 13\r\n\r\n";

namespace {
std::string readAll(int fd) {
    char buffer[1024];
    ssize_t n = ::recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
    return n > 0 ? std::string(buffer, static_cast<size_t>(n)) : std::string();
}

// Reads from `fd` until `bytes` have arrived or two seconds pass.
std::string readBytes(int fd, size_t bytes) {
    std::string data;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (data.size() < bytes && std::chrono::steady_clock::now() < deadline) {
        std::string chunk = readAll(fd);
        if (chunk.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        data += chunk;
    }
    return data;
}

// Waits up to two seconds for `done()` to become true.
template <typename Predicate>
bool waitFor(Predicate done) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return done();
}

// A fixed point on the synchronizer's clock, `seconds` after its epoch.
ChannelSynchronizer::Clock::time_point at(int seconds) {
    return ChannelSynchronizer::Clock::time_point(std::chrono::seconds(seconds));
}

// Polls `done` every 10 ms for up to 2 s.
void waitUntil(const std::function<bool()> &done) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
}  // namespace

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

// ---- Tests ---------------------------------------------------------------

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

void connectionHoldsBackPartialFrame() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hel");  // frame cut short

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered);
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversFrameOnceComplete() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hel");
    connection.appendIncoming("lo");

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message.opcode == WSOpcode::Text && message.payload == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversEachMessageOnce() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hello");
    connection.nextMessage(message);

    bool deliveredAgain = connection.nextMessage(message);

    CHECK(!deliveredAgain);
    connection.close();
    ::close(fds[1]);
}

void connectionJoinsFragmentsIntoOneMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    // Fragments ending in a final frame decode as one message.
    connection.appendIncoming(std::string("\x01\x02He\x01\x01l\x81\x02lo", 11));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered && message.payload == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversTwoMessagesFromOneRead() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage first, second;
    connection.appendIncoming(std::string("\x81\x02hi\x81\x03you", 9));

    bool deliveredFirst = connection.nextMessage(first);
    bool deliveredSecond = connection.nextMessage(second);

    CHECK(deliveredFirst && first.payload == "hi");
    CHECK(deliveredSecond && second.payload == "you");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversPingAsControlMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(std::string("\x89\x02hi", 4));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message.opcode == WSOpcode::Ping && message.payload == "hi");
    connection.close();
    ::close(fds[1]);
}

void connectionSendMessageEncodes() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());

    connection.sendMessage("Hello");

    CHECK(readAll(fds[1]) == "\x81\x05Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionCloseIsIdempotent() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    auto connection = std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>());
    connection->close();
    int reused = ::dup(fds[1]);  // takes the lowest free descriptor: fds[0]

    connection.reset();  // must not close fds[0] again

    CHECK(::fcntl(reused, F_GETFD) != -1);
    ::close(reused);
    ::close(fds[1]);
}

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

    CHECK(names == "Chat\n");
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

void selectorRoutesConnectionToRequestedChannel() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    CHECK(directory.routed.size() == 1);
    const auto &[channel, connection] = directory.routed[0];
    CHECK(channel == "chat");
    ::close(fds[1]);
}

void selectorAnswersHandshakeWithSwitchingProtocols() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    std::string response = readAll(fds[1]);
    CHECK(response.find("HTTP/1.1 101 Switching Protocols") == 0);
    CHECK(response.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
    ::close(fds[1]);
}

void selectorAnswersUnknownChannelWith404() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.known = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);
    std::string response = readAll(fds[1]);

    CHECK(response.find("HTTP/1.1 404 Not Found") == 0);
    CHECK(response.find("101") == std::string::npos);
    ::close(fds[1]);
}

void selectorAnswersFullChannelWith503() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.room = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);
    std::string response = readAll(fds[1]);

    CHECK(response.find("HTTP/1.1 503 Service Unavailable") == 0);
    CHECK(response.find("101") == std::string::npos);
    CHECK(directory.routed.empty());
    ::close(fds[1]);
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

void channelClosesConnectionsOverTheLimit() {
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::make_unique<RecordingScript>(), 1);
    channel.start();
    int first[2], second[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, first) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, second) == 0);
    channel.addConnection(std::make_unique<Connection>(first[0], std::make_unique<RFC_6455>()));
    CHECK(channel.isFull());

    channel.addConnection(std::make_unique<Connection>(second[0], std::make_unique<RFC_6455>()));

    CHECK(channel.usersConnected() == 1);
    // Close frame with status 1013 (Try Again Later).
    CHECK(readBytes(second[1], 4).substr(0, 4) == std::string("\x88\x11\x03\xf5", 4));
    ::close(first[1]);
    ::close(second[1]);
    channel.stop();
}

void selectorClosesUnknownChannelWithoutRouting() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.known = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);
    readAll(fds[1]);  // the 404 response
    char byte;
    ssize_t received = ::recv(fds[1], &byte, 1, 0);

    CHECK(directory.routed.empty());
    CHECK(received == 0);  // peer closed
    ::close(fds[1]);
}

void selectorRoutesNothingWhenDirectoryRejects() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.accept = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    CHECK(directory.routed.empty());
    ::close(fds[1]);
}

// The channel existed when checked but was gone by the time of routing.
void selectorClosesUnroutableConnections() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.accept = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    readAll(fds[1]);  // handshake response
    char byte;
    CHECK(::recv(fds[1], &byte, 1, 0) == 0);  // peer closed
    ::close(fds[1]);
}

void selectorTimesOutSilentClients() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory, std::chrono::milliseconds(100));
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    auto started = std::chrono::steady_clock::now();

    selector.handle(fds[0]);  // client sends nothing

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    ::close(fds[1]);
}

void selectorRoutesNothingFromSilentClients() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory, std::chrono::milliseconds(100));
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);

    selector.handle(fds[0]);  // client sends nothing

    CHECK(directory.routed.empty());
    ::close(fds[1]);
}

void selectorHangsUpOnSilentClients() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory, std::chrono::milliseconds(100));
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);

    selector.handle(fds[0]);  // client sends nothing

    char byte;
    CHECK(::recv(fds[1], &byte, 1, 0) == 0);  // server hung up
    ::close(fds[1]);
}

void selectorTimesOutClientsThatTrickleBytes() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory, std::chrono::milliseconds(200));
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    std::atomic<bool> hungUp{false};
    // One byte every 20 ms: each read finishes well inside the timeout, but
    // the whole request would take several seconds.
    std::thread client([&] {
        for (char c : HANDSHAKE) {
            if (::send(fds[1], &c, 1, MSG_NOSIGNAL) != 1) {
                hungUp = true;
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    });
    auto started = std::chrono::steady_clock::now();

    selector.handle(fds[0]);
    auto took = std::chrono::steady_clock::now() - started;
    client.join();

    CHECK(took < std::chrono::seconds(1));
    CHECK(directory.routed.empty());
    CHECK(hungUp);
    ::close(fds[1]);
}

void selectorReadsHandshakeSplitAcrossPackets() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    std::thread client([&] {
        size_t half = HANDSHAKE.size() / 2;
        ::send(fds[1], HANDSHAKE.c_str(), half, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        ::send(fds[1], HANDSHAKE.c_str() + half, HANDSHAKE.size() - half, 0);
    });

    selector.handle(fds[0]);
    client.join();

    CHECK(directory.routed.size() == 1);
    const auto &[channel, connection] = directory.routed[0];
    CHECK(channel == "chat");
    ::close(fds[1]);
}

void sendToClosedPeerReturnsError() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    ::close(fds[1]);

    // Without MSG_NOSIGNAL this raises SIGPIPE and ends the process.
    int sent = connection.sendMessage("anyone there?");

    CHECK(sent == -1);
}

void channelReadsWholeBurstFromOneEvent() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    // Three 5000-byte messages in one write: well over one 4 KB read, and
    // edge-triggered epoll reports the data only once.
    RFC_6455 codec;
    std::string burst;
    for (char c : std::string("abc")) {
        burst += codec.encode(std::string(5000, c));
    }

    ssize_t sent = ::send(fds[1], burst.c_str(), burst.size(), 0);
    waitUntil([&] { return script->messages().size() >= 3; });

    CHECK(sent == (ssize_t) burst.size());
    std::vector<std::string> received = script->messages();
    CHECK(received.size() == 3);
    CHECK(received[0] == std::string(5000, 'a'));
    CHECK(received[2] == std::string(5000, 'c'));
    ::close(fds[1]);
    channel.stop();
}

void channelRefusesDuplicateConnectionID() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int first[2], second[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, first) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, second) == 0);
    channel.addConnection(std::make_unique<Connection>(first[0], std::make_unique<RFC_6455>(), "same"));

    channel.addConnection(std::make_unique<Connection>(second[0], std::make_unique<RFC_6455>(), "same"));

    CHECK(channel.usersConnected() == 1);
    CHECK(script->count("onConnect") == 1);
    char byte;
    CHECK(::recv(second[1], &byte, 1, 0) == 0);  // duplicate was hung up on
    // The first connection still works.
    std::string hello = RFC_6455().encode("hello");
    CHECK(::send(first[1], hello.c_str(), hello.size(), 0) == (ssize_t) hello.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    ::close(first[1]);
    ::close(second[1]);
    channel.stop();
}

void channelRemovesConnectionWhenClientHangsUp() {
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::make_unique<RecordingScript>());
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    ::close(fds[1]);
    waitUntil([&] { return channel.usersConnected() == 0; });

    CHECK(channel.usersConnected() == 0);
    channel.stop();
}

void channelAnswersControlFrames() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    RFC_6455 codec;

    // Ping is answered with a Pong carrying the same payload.
    std::string ping = codec.encode("are you there", WSOpcode::Ping);
    CHECK(::send(fds[1], ping.c_str(), ping.size(), 0) == (ssize_t) ping.size());
    std::string pong = codec.encode("are you there", WSOpcode::Pong);
    CHECK(readBytes(fds[1], pong.size()) == pong);

    // A Pong is ignored; text still reaches the script.
    std::string frames = codec.encode("unsolicited", WSOpcode::Pong) + codec.encode("hello");
    CHECK(::send(fds[1], frames.c_str(), frames.size(), 0) == (ssize_t) frames.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));

    // Close is echoed with its status code, then the connection is removed.
    std::string close = codec.encode(std::string("\x03\xe8", 2) + "bye", WSOpcode::Close);
    CHECK(::send(fds[1], close.c_str(), close.size(), 0) == (ssize_t) close.size());
    CHECK(readBytes(fds[1], 4) == std::string("\x88\x02\x03\xe8", 4));
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->count("onDisconnect") == 1);
    char byte;
    CHECK(::recv(fds[1], &byte, 1, 0) == 0);  // server hung up

    // Control payloads never reached the script.
    std::vector<std::string> received = script->messages();
    CHECK(received.size() == 1 && received[0] == "hello");
    ::close(fds[1]);
    channel.stop();
}

void channelDropsClientsThatStopReading() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int slow[2], fast[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, slow) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fast) == 0);
    channel.addConnection(std::make_unique<Connection>(slow[0], std::make_unique<RFC_6455>()));
    channel.addConnection(std::make_unique<Connection>(fast[0], std::make_unique<RFC_6455>()));
    std::string slowID = script->connected()[0];
    auto started = std::chrono::steady_clock::now();

    // 20 MB to a client that never reads: each send used to block, holding
    // the channel lock, once the socket buffer was full.
    for (int i = 0; i < 20; ++i) {
        channel.sendTo(slowID, std::string(size_t{1024} * 1024, 'x'));
    }

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    CHECK(waitFor([&] { return channel.usersConnected() == 1; }));
    // The other client is still served.
    std::string hello = RFC_6455().encode("hello");
    CHECK(::send(fast[1], hello.c_str(), hello.size(), 0) == (ssize_t) hello.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    ::close(slow[1]);
    ::close(fast[1]);
    channel.stop();
}

void channelSendsQueuedDataWhenClientCatchesUp() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    std::string id = script->connected()[0];
    // Larger than a socket buffer, so most of it waits in the queue.
    std::string big(size_t{4} * 1024 * 1024, 'y');
    std::string expected = RFC_6455().encode(big);

    channel.sendTo(id, big);
    std::string received;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (received.size() < expected.size() && std::chrono::steady_clock::now() < deadline) {
        received += readBytes(fds[1], expected.size() - received.size());
    }

    CHECK(received == expected);
    CHECK(channel.usersConnected() == 1);
    ::close(fds[1]);
    channel.stop();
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

void channelDisconnectsOversizedMessage() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    // A frame header announcing 32 MB, then data until the server gives up.
    std::string header("\x81\x7f\x00\x00\x00\x00\x02\x00\x00\x00", 10);
    CHECK(::send(fds[1], header.c_str(), header.size(), MSG_NOSIGNAL) == (ssize_t) header.size());
    std::string chunk(size_t{64} * 1024, 'x');
    size_t sent = 0;
    while (sent < size_t{20} * 1024 * 1024) {
        ssize_t n = ::send(fds[1], chunk.c_str(), chunk.size(), MSG_NOSIGNAL);
        if (n <= 0) {
            break;  // server closed the connection
        }
        sent += static_cast<size_t>(n);
    }
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->messages().empty());
    ::close(fds[1]);
    channel.stop();
}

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

void selectorThreadStopsPromptly() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    auto selector = std::make_unique<ChannelSelector>(queue, protocols, directory);
    selector->Start();
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    selector.reset();  // must not hang waiting for a connection

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
}

void consoleRunsRegisteredCommands() {
    std::istringstream in("connected quit");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &o) { ++calls; o << "Connected: 3\n"; });

    console.run();

    CHECK(calls == 1);
    CHECK(out.str().find("Connected: 3") != std::string::npos);
}

void consoleStopsReadingAtQuit() {
    std::istringstream in("quit connected");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &) { ++calls; });

    console.run();

    CHECK(calls == 0);  // input after quit is not read
}

void consoleRejectsUnknownCommands() {
    std::istringstream in("bogus quit");
    std::ostringstream out;
    Console console(in, out);

    console.run();

    CHECK(out.str().find("'bogus' not a valid command") != std::string::npos);
}

void consoleHelpListsCommands() {
    std::istringstream in("help quit");
    std::ostringstream out;
    Console console(in, out);
    console.addCommand("connected", "connected user count", [](std::ostream &) {});

    console.run();

    std::string text = out.str();
    CHECK(text.find("connected - connected user count") != std::string::npos);
    CHECK(text.find("quit - exit program") != std::string::npos);
}

void loggerWritesToInjectedSink() {
    MemoryLogSink sink;
    Logger::Instance()->setSink(&sink);

    Log("hello");
    Logger::Instance()->setSink(nullptr);

    CHECK(sink.lines.size() == 1 && sink.lines[0] == "hello");
}

int main() {
    // Keep test runs from writing logs/logger.txt.
    MemoryLogSink quiet;
    Logger::Instance()->setSink(&quiet);
    RUN(loggerWritesToInjectedSink);
    Logger::Instance()->setSink(&quiet);
    RUN(threadStartRunsSetupThenExecute);
    RUN(threadStartFailsWhileRunning);
    RUN(threadStopsWhenRequested);
    RUN(threadSecondWaitIsNoOp);
    RUN(threadCanStartAgainAfterStopping);
    RUN(connectionQueueHandsOffInOrder);
    RUN(connectionQueuePopTimesOutWhenEmpty);
    RUN(connectionQueueWakesWaitingConsumer);
    RUN(connectionHoldsBackPartialFrame);
    RUN(connectionDeliversFrameOnceComplete);
    RUN(connectionDeliversEachMessageOnce);
    RUN(connectionJoinsFragmentsIntoOneMessage);
    RUN(connectionDeliversTwoMessagesFromOneRead);
    RUN(connectionDeliversPingAsControlMessage);
    RUN(connectionSendMessageEncodes);
    RUN(connectionCloseIsIdempotent);
    RUN(registryAddAcceptsNewKey);
    RUN(registryAddRejectsDuplicateKey);
    RUN(registryRouteRejectsUnknownChannel);
    RUN(registryRouteHandsConnectionToChannel);
    RUN(registryNamesListsChannels);
    RUN(registryBeatAllBeatsEachChannel);
    RUN(registryStopAllStopsEachChannel);
    RUN(synchronizerStartsNewChannels);
    RUN(synchronizerLeavesUnchangedScriptAlone);
    RUN(synchronizerQueuesChangedScriptOnExistingChannel);
    RUN(synchronizerAddsChannelsThatAppearLater);
    RUN(synchronizerReportsUnreadableSource);
    RUN(synchronizerSyncsOnFirstDueCheck);
    RUN(synchronizerSkipsSyncBeforeIntervalElapses);
    RUN(synchronizerSyncsAfterIntervalElapses);
    RUN(synchronizerSkipsChannelsThatFailToCreate);
    RUN(selectorRoutesConnectionToRequestedChannel);
    RUN(selectorAnswersHandshakeWithSwitchingProtocols);
    RUN(selectorAnswersUnknownChannelWith404);
    RUN(selectorClosesUnknownChannelWithoutRouting);
    RUN(selectorAnswersFullChannelWith503);
    RUN(registryHasRoomOnlyInChannelsThatAreNotFull);
    RUN(channelClosesConnectionsOverTheLimit);
    RUN(selectorRoutesNothingWhenDirectoryRejects);
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorTimesOutSilentClients);
    RUN(selectorRoutesNothingFromSilentClients);
    RUN(selectorHangsUpOnSilentClients);
    RUN(selectorReadsHandshakeSplitAcrossPackets);
    RUN(selectorTimesOutClientsThatTrickleBytes);
    RUN(sendToClosedPeerReturnsError);
    RUN(channelReadsWholeBurstFromOneEvent);
    RUN(channelAnswersControlFrames);
    RUN(channelDisconnectsOversizedMessage);
    RUN(channelDropsClientsThatStopReading);
    RUN(channelSendsQueuedDataWhenClientCatchesUp);
    RUN(registryBeatsWithoutHoldingItsLock);
    RUN(channelRemovesConnectionWhenClientHangsUp);
    RUN(channelRefusesDuplicateConnectionID);
    RUN(selectorThreadStopsPromptly);
    RUN(heartbeatBeatsOnScheduleWithoutConnections);
    RUN(heartbeatDoesNotBeatBeforeInterval);
    RUN(heartbeatSyncsNewChannels);
    RUN(heartbeatStopsPromptly);
    RUN(consoleRunsRegisteredCommands);
    RUN(consoleStopsReadingAtQuit);
    RUN(consoleRejectsUnknownCommands);
    RUN(consoleHelpListsCommands);
    Logger::Instance()->setSink(nullptr);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
