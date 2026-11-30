/*
    Unit tests for the server core. No database, Lua runtime or network
    listener is needed: collaborators are replaced with fakes through the
    interfaces in ChannelInterfaces.h and WSProtocol.h.

    Build and run from src/:
        make unit && ./tests/unit_core
*/
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

#include "../ChannelInterfaces.h"
#include "../ChannelRegistry.h"
#include "../ChannelSelector.h"
#include "../ChannelSynchronizer.h"
#include "../Connection.h"
#include "../ConnectionQueue.h"
#include "../Console.h"
#include "../protocols/rfc_6455/RFC_6455.h"

// ---- Fakes ---------------------------------------------------------------

class MemoryLogSink : public LogSink {
public:
    void write(const LogString &line) { lines.push_back(line); }

    std::vector<LogString> lines;
};

class FakeChannel : public ManagedChannel {
public:
    explicit FakeChannel(const ChannelRecord &record)
            : record(record), started(false), stopped(false), beats(0) {}

    ~FakeChannel() {
        for (size_t i = 0; i < connections.size(); ++i) {
            delete connections[i];
        }
    }

    std::string getName() { return record.name; }

    std::string currentScript() { return pendingScript.empty() ? record.script : pendingScript; }

    void updateScript(const std::string &script) { pendingScript = script; }

    void addConnection(Connection *connection) { connections.push_back(connection); }

    void doBeat() { ++beats; }

    int usersConnected() { return connections.size(); }

    void start() { started = true; }

    void stop() { stopped = true; }

    ChannelRecord record;
    std::string pendingScript;
    std::vector<Connection *> connections;
    bool started, stopped;
    int beats;
};

class FakeChannelFactory : public ChannelFactory {
public:
    ManagedChannel *create(const ChannelRecord &record) {
        FakeChannel *channel = new FakeChannel(record);
        created.push_back(channel);
        return channel;
    }

    std::vector<FakeChannel *> created;  // owned by the registry
};

class FakeChannelSource : public ChannelSource {
public:
    FakeChannelSource() : available(true) {}

    bool loadAll(std::vector<ChannelRecord> &out) {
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
    bool available;
};

class FakeDirectory : public ChannelDirectory {
public:
    FakeDirectory() : accept(true) {}

    ~FakeDirectory() {
        for (size_t i = 0; i < routed.size(); ++i) {
            delete routed[i].second;
        }
    }

    bool route(const std::string &channel, Connection *connection) {
        if (!accept) {
            return false;
        }
        routed.push_back(std::make_pair(channel, connection));
        return true;
    }

    bool accept;
    std::vector<std::pair<std::string, Connection *> > routed;
};

// ---- Helpers -------------------------------------------------------------

static const std::string HANDSHAKE =
        "GET /chat HTTP/1.1\r\nHost: server.example.com\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Origin: http://example.com\r\nSec-WebSocket-Version: 13\r\n\r\n";

static std::string readAll(int fd) {
    char buffer[1024];
    int n = ::recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
    return n > 0 ? std::string(buffer, n) : std::string();
}

// A fixed point on the synchronizer's clock, `seconds` after its epoch.
static ChannelSynchronizer::Clock::time_point at(int seconds) {
    return ChannelSynchronizer::Clock::time_point(std::chrono::seconds(seconds));
}

class ThrowingChannelFactory : public ChannelFactory {
public:
    ManagedChannel *create(const ChannelRecord &) {
        throw std::runtime_error("no epoll for you");
    }
};

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

// ---- Tests ---------------------------------------------------------------

class CountingThread : public ThreadClass {
public:
    CountingThread() : setups(0), loops(0) {}

    ~CountingThread() { RequestStop(); Wait(); }

    std::atomic<int> setups, loops;

private:
    void Setup() { ++setups; }

    void Execute() {
        while (!StopRequested()) {
            ++loops;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

void threadClassStartsAndStops() {
    CountingThread worker;
    assert(worker.Start());
    assert(!worker.Start());  // already started
    while (worker.loops == 0) {
        std::this_thread::yield();
    }
    assert(worker.setups == 1);
    worker.RequestStop();
    worker.Wait();
    assert(!worker.IsRunning());
    worker.Wait();  // second join is a no-op

    // A stopped thread can be started again.
    assert(worker.Start());
    worker.RequestStop();
    worker.Wait();
    assert(worker.setups == 2);
}

void connectionQueueHandsOffInOrder() {
    ConnectionQueue queue;
    queue.push(7);
    queue.push(9);

    int desc = 0;
    assert(queue.pop(desc, 10) && desc == 7);
    assert(queue.pop(desc, 10) && desc == 9);
    assert(!queue.pop(desc, 10));  // times out when empty
}

void connectionQueueWakesWaitingConsumer() {
    ConnectionQueue queue;
    int received = 0;
    std::thread consumer([&] { queue.pop(received, 2000); });
    queue.push(42);
    consumer.join();
    assert(received == 42);
}

void connectionBuffersPartialMessages() {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());

    std::string message;
    connection.appendIncoming("\x81\x05Hel");  // frame cut short
    assert(!connection.nextMessage(message));

    connection.appendIncoming("lo");
    assert(connection.nextMessage(message));
    assert(message == "Hello");
    assert(!connection.nextMessage(message));

    // Fragments ending in a final frame decode as one message.
    connection.appendIncoming(std::string("\x01\x02He\x01\x01l\x81\x02lo", 11));
    assert(connection.nextMessage(message) && message == "Hello");

    // Two complete messages in one read are both delivered.
    connection.appendIncoming(std::string("\x81\x02hi\x81\x03you", 9));
    assert(connection.nextMessage(message) && message == "hi");
    assert(connection.nextMessage(message) && message == "you");

    connection.close();
    ::close(fds[1]);
}

void connectionSendMessageEncodes() {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], new RFC_6455());

    connection.sendMessage("Hello");
    assert(readAll(fds[1]) == "\x81\x05Hello");

    connection.close();
    ::close(fds[1]);
}

void connectionCloseIsIdempotent() {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    {
        Connection connection(fds[0], new RFC_6455());
        connection.close();
        // The destructor must not close fds[0] again (it may be reused).
    }
    ::close(fds[1]);
}

void registryRoutesToKnownChannelsOnly() {
    ChannelRegistry registry;
    ChannelRecord record = {1, "Chat", "chat", "-- lua"};
    FakeChannel *chat = new FakeChannel(record);
    assert(registry.add("chat", chat));
    assert(!registry.add("chat", new FakeChannel(record)));  // duplicate is deleted

    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection *connection = new Connection(fds[0], new RFC_6455());

    assert(!registry.route("missing", connection));
    assert(registry.route("chat", connection));  // ownership moves to channel
    assert(chat->usersConnected() == 1);
    assert(registry.usersConnected() == 1);
    assert(registry.names() == "Chat\n");

    registry.beatAll();
    assert(chat->beats == 1);

    registry.stopAll();
    assert(chat->stopped);
    ::close(fds[1]);
}

void synchronizerStartsNewChannelsAndQueuesScriptUpdates() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    assert(sync.sync());
    assert(factory.created.size() == 1);
    assert(factory.created[0]->started);
    assert(registry.find("chat") == factory.created[0]);

    // Same script: nothing changes.
    assert(sync.sync());
    assert(factory.created.size() == 1);
    assert(factory.created[0]->pendingScript.empty());

    // Changed script is queued on the existing channel; new channel is added.
    source.records[0].script = "v2";
    source.put(2, "Draw", "draw", "d1");
    assert(sync.sync());
    assert(factory.created.size() == 2);
    assert(factory.created[0]->pendingScript == "v2");
    assert(registry.size() == 2);

    source.available = false;
    assert(!sync.sync());
}

void synchronizerHonoursInterval() {
    FakeChannelSource source;
    FakeChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    assert(sync.syncIfDue(at(1000)));
    assert(factory.created.size() == 1);

    source.put(2, "Draw", "draw", "d1");
    sync.syncIfDue(at(1010));  // too soon
    assert(factory.created.size() == 1);
    sync.syncIfDue(at(1031));
    assert(factory.created.size() == 2);
}

void synchronizerSkipsChannelsThatFailToCreate() {
    FakeChannelSource source;
    ThrowingChannelFactory factory;
    ChannelRegistry registry;
    ChannelSynchronizer sync(source, factory, registry, std::chrono::seconds(30));

    source.put(1, "Chat", "chat", "v1");
    assert(sync.sync());  // the source was read; the bad channel is skipped
    assert(registry.size() == 0);
}

void selectorRoutesAfterHandshake() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);

    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    assert(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    assert(directory.routed.size() == 1);
    assert(directory.routed[0].first == "chat");
    std::string response = readAll(fds[1]);
    assert(response.find("HTTP/1.1 101 Switching Protocols") == 0);
    assert(response.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
    ::close(fds[1]);
}

void selectorClosesUnroutableConnections() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    directory.accept = false;
    ChannelSelector selector(queue, protocols, directory);

    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    assert(::send(fds[1], HANDSHAKE.c_str(), HANDSHAKE.size(), 0) > 0);

    selector.handle(fds[0]);

    assert(directory.routed.empty());
    readAll(fds[1]);  // handshake response
    char byte;
    assert(::recv(fds[1], &byte, 1, 0) == 0);  // peer closed
    ::close(fds[1]);
}

void selectorThreadStopsPromptly() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector *selector = new ChannelSelector(queue, protocols, directory);
    selector->Start();
    delete selector;  // must not hang waiting for a connection
}

void consoleRunsRegisteredCommands() {
    std::istringstream in("connected bogus help quit connected");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &o) { ++calls; o << "Connected: 3\n"; });

    console.run();

    assert(calls == 1);  // input after quit is not read
    std::string text = out.str();
    assert(text.find("Connected: 3") != std::string::npos);
    assert(text.find("'bogus' not a valid command") != std::string::npos);
    assert(text.find("connected - connected user count") != std::string::npos);
    assert(text.find("quit - exit program") != std::string::npos);
}

void loggerWritesToInjectedSink() {
    MemoryLogSink sink;
    Logger::Instance()->setSink(&sink);
    Log("hello");
    Logger::Instance()->setSink(NULL);
    assert(sink.lines.size() == 1 && sink.lines[0] == "hello");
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
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorThreadStopsPromptly);
    RUN(consoleRunsRegisteredCommands);

    Logger::Instance()->setSink(NULL);
    std::cout << "All core tests passed" << std::endl;
    return 0;
}
