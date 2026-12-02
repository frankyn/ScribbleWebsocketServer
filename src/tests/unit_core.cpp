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

// A frame as a client sends it: masked, as RFC 6455 section 5.3 requires.
std::string clientFrame(const std::string &payload, WSOpcode opcode = WSOpcode::Text,
                        bool fin = true) {
    std::string frame(1, static_cast<char>((fin ? 0x80 : 0x00) | static_cast<unsigned char>(opcode)));
    size_t length = payload.size();
    if (length <= 125) {
        frame += static_cast<char>(0x80 | length);
    } else if (length <= 65535) {
        frame += static_cast<char>(0xfe);
        frame += static_cast<char>(length >> 8);
        frame += static_cast<char>(length);
    } else {
        frame += static_cast<char>(0xff);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame += static_cast<char>(length >> shift);
        }
    }
    const std::string key("\x12\x34\x56\x78", 4);
    frame += key;
    for (size_t i = 0; i < payload.size(); ++i) {
        frame += static_cast<char>(payload[i] ^ key[i % 4]);
    }
    return frame;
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
    connection.appendIncoming(clientFrame("Hello").substr(0, 9));  // frame cut short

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
    std::string frame = clientFrame("Hello");
    connection.appendIncoming(frame.substr(0, 9));
    connection.appendIncoming(frame.substr(9));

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
    connection.appendIncoming(clientFrame("Hello"));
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
    connection.appendIncoming(clientFrame("He", WSOpcode::Text, false) +
                              clientFrame("l", WSOpcode::Continuation, false) +
                              clientFrame("lo", WSOpcode::Continuation));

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
    connection.appendIncoming(clientFrame("hi") + clientFrame("you"));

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
    connection.appendIncoming(clientFrame("hi", WSOpcode::Ping));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message.opcode == WSOpcode::Ping && message.payload == "hi");
    connection.close();
    ::close(fds[1]);
}

void connectionReturnsPingBetweenFragments() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage first, second;
    // RFC 6455 section 5.4: control frames may arrive between fragments.
    connection.appendIncoming(clientFrame("Hel", WSOpcode::Text, false) +
                              clientFrame("ping", WSOpcode::Ping) +
                              clientFrame("lo", WSOpcode::Continuation));

    bool deliveredFirst = connection.nextMessage(first);
    bool deliveredSecond = connection.nextMessage(second);

    CHECK(deliveredFirst && first.opcode == WSOpcode::Ping && first.payload == "ping");
    CHECK(deliveredSecond && second.opcode == WSOpcode::Text && second.payload == "Hello");
    CHECK(!connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsUnmaskedFrames() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(RFC_6455().encode("Hello"));  // server-style: unmasked

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered);
    CHECK(connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsContinuationWithoutMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame("lo", WSOpcode::Continuation));

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered && connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsNewMessageBeforeLastFinishes() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame("He", WSOpcode::Text, false) + clientFrame("new"));

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered && connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionCountsUnfinishedFragmentsAsBuffered() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame(std::string(1000, 'x'), WSOpcode::Text, false));

    connection.nextMessage(message);

    CHECK(connection.bufferedBytes() >= 1000);
    connection.close();
    ::close(fds[1]);
}

void connectionReadsManySmallFragmentsInLinearTime() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    // 200,000 one-byte fragments (1.4 MB). Rescanning the buffer for every
    // frame took minutes; reading each frame once takes milliseconds.
    std::string data = clientFrame("x", WSOpcode::Text, false);
    for (int i = 0; i < 200000; ++i) {
        data += clientFrame("x", WSOpcode::Continuation, false);
    }
    data += clientFrame("x", WSOpcode::Continuation);
    auto started = std::chrono::steady_clock::now();

    connection.appendIncoming(data);
    bool delivered = connection.nextMessage(message);

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    CHECK(delivered && message.payload.size() == 200002);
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
    std::string burst;
    for (char c : std::string("abc")) {
        burst += clientFrame(std::string(5000, c));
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
    std::string ping = clientFrame("are you there", WSOpcode::Ping);
    CHECK(::send(fds[1], ping.c_str(), ping.size(), 0) == (ssize_t) ping.size());
    std::string pong = codec.encode("are you there", WSOpcode::Pong);
    CHECK(readBytes(fds[1], pong.size()) == pong);

    // A Pong is ignored; text still reaches the script.
    std::string frames = clientFrame("unsolicited", WSOpcode::Pong) + clientFrame("hello");
    CHECK(::send(fds[1], frames.c_str(), frames.size(), 0) == (ssize_t) frames.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));

    // Close is echoed with its status code, then the connection is removed.
    std::string close = clientFrame(std::string("\x03\xe8", 2) + "bye", WSOpcode::Close);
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

void channelClosesConnectionOnProtocolError() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    std::string unmasked = RFC_6455().encode("hello");
    CHECK(::send(fds[1], unmasked.c_str(), unmasked.size(), 0) == (ssize_t) unmasked.size());

    // Close frame with status 1002 (protocol error), then removal.
    CHECK(readBytes(fds[1], 4) == std::string("\x88\x02\x03\xea", 4));
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->messages().empty());
    ::close(fds[1]);
    channel.stop();
}

void channelAnswersPingBetweenFragments() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    std::string frames = clientFrame("Hel", WSOpcode::Text, false) +
                         clientFrame("ping", WSOpcode::Ping) +
                         clientFrame("lo", WSOpcode::Continuation);
    CHECK(::send(fds[1], frames.c_str(), frames.size(), 0) == (ssize_t) frames.size());

    std::string pong = RFC_6455().encode("ping", WSOpcode::Pong);
    CHECK(readBytes(fds[1], pong.size()) == pong);
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    CHECK(script->messages()[0] == "Hello");
    ::close(fds[1]);
    channel.stop();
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

    // A masked frame header announcing 32 MB, then data until the server
    // gives up.
    std::string header("\x81\xff\x00\x00\x00\x00\x02\x00\x00\x00\x01\x02\x03\x04", 14);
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
    RUN(connectionReturnsPingBetweenFragments);
    RUN(connectionRejectsUnmaskedFrames);
    RUN(connectionRejectsContinuationWithoutMessage);
    RUN(connectionRejectsNewMessageBeforeLastFinishes);
    RUN(connectionCountsUnfinishedFragmentsAsBuffered);
    RUN(connectionReadsManySmallFragmentsInLinearTime);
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
    RUN(selectorRoutesNothingWhenDirectoryRejects);
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorTimesOutSilentClients);
    RUN(selectorRoutesNothingFromSilentClients);
    RUN(selectorHangsUpOnSilentClients);
    RUN(selectorReadsHandshakeSplitAcrossPackets);
    RUN(sendToClosedPeerReturnsError);
    RUN(channelReadsWholeBurstFromOneEvent);
    RUN(channelAnswersControlFrames);
    RUN(channelDisconnectsOversizedMessage);
    RUN(channelClosesConnectionOnProtocolError);
    RUN(channelAnswersPingBetweenFragments);
    RUN(channelRemovesConnectionWhenClientHangsUp);
    RUN(selectorThreadStopsPromptly);
    RUN(consoleRunsRegisteredCommands);
    RUN(consoleStopsReadingAtQuit);
    RUN(consoleRejectsUnknownCommands);
    RUN(consoleHelpListsCommands);
    Logger::Instance()->setSink(nullptr);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
