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

#include <mutex>
#include "../Channel.h"
#include "../ChannelInterfaces.h"
#include "../ChannelRegistry.h"
#include "../ChannelSelector.h"
#include "../ChannelSynchronizer.h"
#include "../Connection.h"
#include "../ConnectionQueue.h"
#include "../Console.h"
#include "../protocols/rfc_6455/RFC_6455.h"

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

// ---- Fakes ---------------------------------------------------------------

// Records the events a Channel sends to its script. Called from the
// channel thread and read from the test thread, so it locks.
class RecordingScript : public ScriptEngine {
public:
    int loadText(const std::string &) override { return 0; }

    void call(const std::string &function) override { call(function, SLArg()); }

    void call(const std::string &function, const SLArg &args) override {
        std::lock_guard<std::mutex> guard(lock);
        std::string line = function;
        for (const std::string &arg : args) {
            line += "|" + arg;
        }
        calls.push_back(line);
    }

    // Number of calls to `function`.
    size_t count(const std::string &function) {
        std::lock_guard<std::mutex> guard(lock);
        size_t n = 0;
        for (const std::string &line : calls) {
            if (line == function || line.starts_with(function + "|")) {
                ++n;
            }
        }
        return n;
    }

    std::vector<std::string> messages() {
        std::lock_guard<std::mutex> guard(lock);
        std::vector<std::string> out;
        for (const std::string &line : calls) {
            if (line.starts_with("onMessage|")) {
                out.push_back(line.substr(line.find('|', 10) + 1));
            }
        }
        return out;
    }

private:
    std::mutex lock;
    std::vector<std::string> calls;
};

class MemoryLogSink : public LogSink {
public:
    void write(const LogString &line) override { lines.push_back(line); }

    std::vector<LogString> lines;
};

class FakeChannel : public ManagedChannel {
public:
    explicit FakeChannel(ChannelRecord channelRecord)
            : record(std::move(channelRecord)) {}

    std::string getName() override { return record.name; }

    std::string currentScript() override { return pendingScript.empty() ? record.script : pendingScript; }

    void updateScript(const std::string &script) override { pendingScript = script; }

    void addConnection(std::unique_ptr<Connection> connection) override { connections.push_back(std::move(connection)); }

    void doBeat() override { ++beats; }

    int usersConnected() override { return static_cast<int>(connections.size()); }

    void start() override { started = true; }

    void stop() override { stopped = true; }

    ChannelRecord record;
    std::string pendingScript;
    std::vector<std::unique_ptr<Connection>> connections;
    bool started{false}, stopped{false};
    int beats{0};
};

class FakeChannelFactory : public ChannelFactory {
public:
    std::unique_ptr<ManagedChannel> create(const ChannelRecord &record) override {
        auto channel = std::make_unique<FakeChannel>(record);
        created.push_back(channel.get());
        return channel;
    }

    std::vector<FakeChannel *> created;  // owned by the registry
};

class FakeChannelSource : public ChannelSource {
public:
    FakeChannelSource()  = default;

    bool loadAll(std::vector<ChannelRecord> &out) override {
        if (!available) {
            return false;
        }
        out = records;
        return true;
    }

    void put(int id, const std::string &name, const std::string &channel,
             const std::string &script) {
        ChannelRecord record = {id, name, channel, script};
        records.push_back(record);
    }

    std::vector<ChannelRecord> records;
    bool available{true};
};

class FakeDirectory : public ChannelDirectory {
public:
    FakeDirectory()  = default;

    bool exists(const std::string &) override {
        return known;
    }

    bool route(const std::string &channel, std::unique_ptr<Connection> &connection) override {
        if (!accept) {
            return false;
        }
        routed.emplace_back(channel, std::move(connection));
        return true;
    }

    // Returned by exists(), which the selector asks before it upgrades a
    // connection. True by default, so every channel is known; a test sets it
    // to false to make the selector refuse the channel with a 404.
    bool known{true};

    // Decides whether route() takes the connection. True by default; a test
    // sets it to false to act out a channel that was removed between the
    // exists() check and routing, so the selector must close the connection.
    bool accept{true};

    // Each (channel, connection) pair that route() accepted, in order.
    std::vector<std::pair<std::string, std::unique_ptr<Connection>>> routed;
};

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
}  // namespace

class ThrowingChannelFactory : public ChannelFactory {
public:
    std::unique_ptr<ManagedChannel> create(const ChannelRecord &) override {
        throw std::runtime_error("no epoll for you");
    }
};

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

// ---- Tests ---------------------------------------------------------------

class CountingThread : public ThreadClass {
public:
    CountingThread() : setups(0), loops(0) {}

    ~CountingThread() override { RequestStop(); Wait(); }

    std::atomic<int> setups, loops;

private:
    void Setup() override { ++setups; }

    void Execute() override {
        while (!StopRequested()) {
            ++loops;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

void threadClassStartsAndStops() {
    CountingThread worker;
    CHECK(worker.Start());
    CHECK(!worker.Start());  // already started
    while (worker.loops == 0) {
        std::this_thread::yield();
    }
    CHECK(worker.setups == 1);
    worker.RequestStop();
    worker.Wait();
    CHECK(!worker.IsRunning());
    worker.Wait();  // second join is a no-op

    // A stopped thread can be started again.
    CHECK(worker.Start());
    worker.RequestStop();
    worker.Wait();
    CHECK(worker.setups == 2);
}

void connectionQueueHandsOffInOrder() {
    ConnectionQueue queue;
    queue.push(7);
    queue.push(9);

    int desc = 0;
    CHECK(queue.pop(desc, 10) && desc == 7);
    CHECK(queue.pop(desc, 10) && desc == 9);
    CHECK(!queue.pop(desc, 10));  // times out when empty
}

void connectionQueueWakesWaitingConsumer() {
    ConnectionQueue queue;
    int received = 0;
    std::thread consumer([&] { queue.pop(received, 2000); });
    queue.push(42);
    consumer.join();
    CHECK(received == 42);
}

void connectionBuffersPartialMessages() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());

    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hel");  // frame cut short
    CHECK(!connection.nextMessage(message));

    connection.appendIncoming("lo");
    CHECK(connection.nextMessage(message));
    CHECK(message.opcode == WSOpcode::Text && message.payload == "Hello");
    CHECK(!connection.nextMessage(message));

    connection.appendIncoming(std::string("\x89\x02hi", 4));
    CHECK(connection.nextMessage(message));
    CHECK(message.opcode == WSOpcode::Ping && message.payload == "hi");

    // Fragments ending in a final frame decode as one message.
    connection.appendIncoming(std::string("\x01\x02He\x01\x01l\x81\x02lo", 11));
    CHECK(connection.nextMessage(message) && message.payload == "Hello");

    // Two complete messages in one read are both delivered.
    connection.appendIncoming(std::string("\x81\x02hi\x81\x03you", 9));
    CHECK(connection.nextMessage(message) && message.payload == "hi");
    CHECK(connection.nextMessage(message) && message.payload == "you");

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
    {
        Connection connection(fds[0], std::make_unique<RFC_6455>());
        connection.close();
        // The destructor must not close fds[0] again (it may be reused).
    }
    ::close(fds[1]);
}

void registryRoutesToKnownChannelsOnly() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    auto owned = std::make_unique<FakeChannel>(record);
    FakeChannel *chat = owned.get();
    CHECK(registry.add("chat", std::move(owned)));
    CHECK(!registry.add("chat", std::make_unique<FakeChannel>(record)));  // duplicate is destroyed

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    auto connection = std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>());

    CHECK(!registry.exists("missing"));
    CHECK(registry.exists("chat"));
    CHECK(!registry.route("missing", connection));
    CHECK(connection != nullptr);  // still the caller's
    CHECK(registry.route("chat", connection));  // ownership moves to channel
    CHECK(connection == nullptr);
    CHECK(chat->usersConnected() == 1);
    CHECK(registry.usersConnected() == 1);
    CHECK(registry.names() == "Chat\n");

    registry.beatAll();
    CHECK(chat->beats == 1);

    registry.stopAll();
    CHECK(chat->stopped);
    ::close(fds[1]);
}

void synchronizerStartsNewChannelsAndQueuesScriptUpdates() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    CHECK(sync.sync());
    CHECK(factory.created.size() == 1);
    CHECK(factory.created[0]->started);
    CHECK(registry.find("chat") == factory.created[0]);

    // Same script: nothing changes.
    CHECK(sync.sync());
    CHECK(factory.created.size() == 1);
    CHECK(factory.created[0]->pendingScript.empty());

    // Changed script is queued on the existing channel; new channel is added.
    source.records[0].script = "v2";
    source.put(2, "Draw", "draw", "d1");
    CHECK(sync.sync());
    CHECK(factory.created.size() == 2);
    CHECK(factory.created[0]->pendingScript == "v2");
    CHECK(registry.size() == 2);

    source.available = false;
    CHECK(!sync.sync());
}

void synchronizerHonoursInterval() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    CHECK(sync.syncIfDue(at(1000)));
    CHECK(factory.created.size() == 1);

    source.put(2, "Draw", "draw", "d1");
    sync.syncIfDue(at(1010));  // too soon
    CHECK(factory.created.size() == 1);
    sync.syncIfDue(at(1031));
    CHECK(factory.created.size() == 2);
}

void synchronizerSkipsChannelsThatFailToCreate() {
    FakeChannelSource source;
    ThrowingChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    CHECK(sync.sync());  // the source was read; the bad channel is skipped
    CHECK(registry.size() == 0);
}

void selectorRoutesAfterHandshake() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    CHECK(directory.routed.size() == 1);
    CHECK(directory.routed[0].first == "chat");
    std::string response = readAll(fds[1]);
    CHECK(response.find("HTTP/1.1 101 Switching Protocols") == 0);
    CHECK(response.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
    ::close(fds[1]);
}

void selectorAnswersUnknownChannelWith404() {
    // Arrange
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.known = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    // Act
    selector.handle(fds[0]);
    std::string response = readAll(fds[1]);

    // Assert
    CHECK(response.find("HTTP/1.1 404 Not Found") == 0);
    CHECK(response.find("101") == std::string::npos);
    ::close(fds[1]);
}

void selectorClosesUnknownChannelWithoutRouting() {
    // Arrange
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.known = false;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    CHECK(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    // Act
    selector.handle(fds[0]);
    readAll(fds[1]);  // the 404 response
    char byte;
    ssize_t received = ::recv(fds[1], &byte, 1, 0);

    // Assert
    CHECK(directory.routed.empty());
    CHECK(received == 0);  // peer closed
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

    CHECK(directory.routed.empty());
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

    CHECK(directory.routed.empty());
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
    CHECK(directory.routed[0].first == "chat");
    ::close(fds[1]);
}

void sendToClosedPeerReturnsError() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    ::close(fds[1]);

    // Without MSG_NOSIGNAL this raises SIGPIPE and ends the process.
    CHECK(connection.sendMessage("anyone there?") == -1);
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
    CHECK(::send(fds[1], burst.c_str(), burst.size(), 0) == (ssize_t) burst.size());

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (script->messages().size() < 3 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::vector<std::string> received = script->messages();
    CHECK(received.size() == 3);
    CHECK(received[0] == std::string(5000, 'a'));
    CHECK(received[2] == std::string(5000, 'c'));

    // Client hang-up is noticed and the connection removed.
    ::close(fds[1]);
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (channel.usersConnected() > 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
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

void selectorThreadStopsPromptly() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    auto selector = std::make_unique<ChannelSelector>(queue, protocols, directory);
    selector->Start();
    selector.reset();  // must not hang waiting for a connection
}

void consoleRunsRegisteredCommands() {
    std::istringstream in("connected bogus help quit connected");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &o) { ++calls; o << "Connected: 3\n"; });

    console.run();

    CHECK(calls == 1);  // input after quit is not read
    std::string text = out.str();
    CHECK(text.find("Connected: 3") != std::string::npos);
    CHECK(text.find("'bogus' not a valid command") != std::string::npos);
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
    RUN(threadClassStartsAndStops);
    RUN(connectionQueueHandsOffInOrder);
    RUN(connectionQueueWakesWaitingConsumer);
    RUN(connectionBuffersPartialMessages);
    RUN(connectionSendMessageEncodes);
    RUN(connectionCloseIsIdempotent);
    RUN(registryRoutesToKnownChannelsOnly);
    RUN(synchronizerStartsNewChannelsAndQueuesScriptUpdates);
    RUN(synchronizerHonoursInterval);
    RUN(synchronizerSkipsChannelsThatFailToCreate);
    RUN(selectorRoutesAfterHandshake);
    RUN(selectorAnswersUnknownChannelWith404);
    RUN(selectorClosesUnknownChannelWithoutRouting);
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorTimesOutSilentClients);
    RUN(selectorReadsHandshakeSplitAcrossPackets);
    RUN(sendToClosedPeerReturnsError);
    RUN(channelReadsWholeBurstFromOneEvent);
    RUN(channelAnswersControlFrames);
    RUN(channelDisconnectsOversizedMessage);
    RUN(selectorThreadStopsPromptly);
    RUN(consoleRunsRegisteredCommands);

    Logger::Instance()->setSink(nullptr);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
