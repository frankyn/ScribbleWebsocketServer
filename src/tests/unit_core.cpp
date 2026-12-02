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
    Connection connection(fds[0], new RFC_6455());
    std::string message;
    connection.appendIncoming("\x81\x05Hel");  // frame cut short

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered);
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversFrameOnceComplete() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());
    std::string message;
    connection.appendIncoming("\x81\x05Hel");
    connection.appendIncoming("lo");

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversEachMessageOnce() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());
    std::string message;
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
    Connection connection(fds[0], new RFC_6455());
    std::string message;
    // Fragments ending in a final frame decode as one message.
    connection.appendIncoming(std::string("\x01\x02He\x01\x01l\x81\x02lo", 11));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered && message == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversTwoMessagesFromOneRead() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());
    std::string first, second;
    connection.appendIncoming(std::string("\x81\x02hi\x81\x03you", 9));

    bool deliveredFirst = connection.nextMessage(first);
    bool deliveredSecond = connection.nextMessage(second);

    CHECK(deliveredFirst && first == "hi");
    CHECK(deliveredSecond && second == "you");
    connection.close();
    ::close(fds[1]);
}

void connectionSendMessageEncodes() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());

    connection.sendMessage("Hello");

    CHECK(readAll(fds[1]) == "\x81\x05Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionCloseIsIdempotent() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection *connection = new Connection(fds[0], new RFC_6455());
    connection->close();
    int reused = ::dup(fds[1]);  // takes the lowest free descriptor: fds[0]

    delete connection;  // must not close fds[0] again

    CHECK(::fcntl(reused, F_GETFD) != -1);
    ::close(reused);
    ::close(fds[1]);
}

void registryAddAcceptsNewKey() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    FakeChannel *chat = new FakeChannel(record);

    bool added = registry.add("chat", chat);

    CHECK(added);
    CHECK(registry.find("chat") == chat);
}

void registryAddRejectsDuplicateKey() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", new FakeChannel(record));

    bool added = registry.add("chat", new FakeChannel(record));  // duplicate is deleted

    CHECK(!added);
    CHECK(registry.size() == 1);
}

void registryRouteRejectsUnknownChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", new FakeChannel(record));

    bool routed = registry.route("missing", nullptr);

    CHECK(!routed);
}

void registryRouteHandsConnectionToChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    FakeChannel *chat = new FakeChannel(record);
    registry.add("chat", chat);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection *connection = new Connection(fds[0], new RFC_6455());

    bool routed = registry.route("chat", connection);  // ownership moves to channel

    CHECK(routed);
    CHECK(chat->usersConnected() == 1);
    CHECK(registry.usersConnected() == 1);
    ::close(fds[1]);
}

void registryNamesListsChannels() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    registry.add("chat", new FakeChannel(record));

    std::string names = registry.names();

    CHECK(names == "Chat\n");
}

void registryBeatAllBeatsEachChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    FakeChannel *chat = new FakeChannel(record);
    registry.add("chat", chat);

    registry.beatAll();

    CHECK(chat->beats == 1);
}

void registryStopAllStopsEachChannel() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    FakeChannel *chat = new FakeChannel(record);
    registry.add("chat", chat);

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
    Connection connection(fds[0], new RFC_6455());
    ::close(fds[1]);

    // Without MSG_NOSIGNAL this raises SIGPIPE and ends the process.
    int sent = connection.sendMessage("anyone there?");

    CHECK(sent == -1);
}

void channelReadsWholeBurstFromOneEvent() {
    RecordingScript *script = new RecordingScript();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, script);
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(new Connection(fds[0], new RFC_6455()));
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

void channelRemovesConnectionWhenClientHangsUp() {
    RecordingScript *script = new RecordingScript();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, script);
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(new Connection(fds[0], new RFC_6455()));

    ::close(fds[1]);
    waitUntil([&] { return channel.usersConnected() == 0; });

    CHECK(channel.usersConnected() == 0);
    channel.stop();
}

void selectorThreadStopsPromptly() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector *selector = new ChannelSelector(queue, protocols, directory);
    selector->Start();
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

    delete selector;  // must not hang waiting for a connection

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
    RUN(selectorRoutesNothingWhenDirectoryRejects);
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorTimesOutSilentClients);
    RUN(selectorRoutesNothingFromSilentClients);
    RUN(selectorHangsUpOnSilentClients);
    RUN(selectorReadsHandshakeSplitAcrossPackets);
    RUN(sendToClosedPeerReturnsError);
    RUN(channelReadsWholeBurstFromOneEvent);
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
