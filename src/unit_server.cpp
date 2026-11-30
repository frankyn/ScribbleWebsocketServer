#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "./Channel.h"
#include "./ChannelRegistry.h"
#include "./ChannelSelector.h"
#include "./ChannelSynchronizer.h"
#include "./Connection.h"
#include "./ConnectionsWaiting.h"
#include "./Console.h"
#include "./ListenerClass.h"
#include "./ServerConfig.h"
#include "./common/EpollPoller.h"
#include "./common/ILogger.h"
#include "./common/TCPClient.h"
#include "./common/TCPListener.h"
#include "./mysql/IDatabase.h"
#include "./protocols/rfc_6455/RFC_6455.h"
#include "./scriptloader/ScriptLoader.h"

namespace {

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Predicate>
bool waitUntil(const Predicate& pred,
               std::chrono::milliseconds timeout = std::chrono::seconds(2)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    return pred();
}

class FakeChannelRepository final : public IChannelRepository {
public:
    explicit FakeChannelRepository(std::vector<ChannelRecord> records)
        : records_(std::move(records)) {}

    std::optional<std::vector<ChannelRecord>> fetchChannels() override {
        const std::scoped_lock lock(mutex_);
        ++fetchCount_;
        return records_;
    }

    void updateRecords(std::vector<ChannelRecord> records) {
        const std::scoped_lock lock(mutex_);
        records_ = std::move(records);
    }

    [[nodiscard]] int fetchCount() const {
        const std::scoped_lock lock(mutex_);
        return fetchCount_;
    }

private:
    mutable std::mutex mutex_;
    std::vector<ChannelRecord> records_;
    int fetchCount_ = 0;
};

class FakeSyncTarget final : public IChannelSyncTarget {
public:
    void syncChannels(const std::vector<ChannelRecord>& records) override {
        lastRecords = records;
        ++syncCalls;
    }

    std::vector<ChannelRecord> lastRecords;
    int syncCalls = 0;
};

class FakeRouter final : public IChannelRouter {
public:
    [[nodiscard]] bool hasChannel(std::string_view channelKey) const override {
        return channelKey == acceptedChannel;
    }

    bool addConnectionToChannel(std::string_view channelKey,
                                std::unique_ptr<Connection> conn) override {
        const std::scoped_lock lock(mutex_);
        if (channelKey != acceptedChannel) {
            return false;
        }
        routedConnections.push_back(std::move(conn));
        return true;
    }

    [[nodiscard]] std::size_t routedCount() const {
        const std::scoped_lock lock(mutex_);
        return routedConnections.size();
    }

    std::string acceptedChannel = "chat";
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<Connection>> routedConnections;
};

std::unique_ptr<TCPClient> connectLoopback(std::uint16_t port,
                                           ILogger& logger) {
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    check(fd >= 0, "socket() failed");

    auto client = std::make_unique<TCPClient>(fd, logger);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    check(::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1,
          "inet_pton failed");
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    check(::connect(fd, reinterpret_cast<const sockaddr*>(&addr),
                    sizeof(addr)) == 0,
          "connect failed");
    client->setSocketTimeout(std::chrono::seconds(2));
    return client;
}

std::string readUntil(TCPClient& client, std::string_view marker) {
    std::string data;
    std::array<char, 1024> buf{};
    while (data.find(marker) == std::string::npos) {
        const ssize_t n = client.recv(buf);
        if (n <= 0) {
            break;
        }
        data.append(buf.data(), static_cast<std::size_t>(n));
    }
    return data;
}

std::string readDecodedWs(TCPClient& client, const RFC_6455& proto) {
    std::string data;
    std::array<char, 4096> buf{};
    for (int i = 0; i < 64; ++i) {
        const ssize_t n = client.recv(buf);
        if (n <= 0) {
            break;
        }
        data.append(buf.data(), static_cast<std::size_t>(n));
        if (proto.packetComplete(data)) {
            return proto.decode(data);
        }
    }
    return {};
}

void testConsoleOpenClosed() {
    {
        std::istringstream in("help\nconnected\nchannels\ncustom\nbad\nquit\n");
        std::ostringstream out;
        Console console(in, out);
        console.addCommand("connected", "connected user count",
                           [](std::ostream& os) { os << "Connected: 3\n"; });
        console.addCommand("channels", "list of channels",
                           [](std::ostream& os) { os << "Chat\n"; });
        console.addCommand("custom", "custom command",
                           [](std::ostream& os) { os << "custom-ok\n"; });
        console.run();

        const std::string text = out.str();
        check(text.find("custom - custom command") != std::string::npos,
              "help should auto-list registered commands");
        check(text.find("Connected: 3") != std::string::npos,
              "connected handler output missing");
        check(text.find("custom-ok") != std::string::npos,
              "custom handler output missing");
        check(text.find("'bad' not a valid command") != std::string::npos,
              "invalid command warning missing");
    }

    // EOF terminates cleanly
    {
        std::istringstream emptyIn("");
        std::ostringstream out;
        Console console(emptyIn, out);
        console.run();
        check(out.str().find("Console: ") != std::string::npos,
              "console prompt missing on EOF");
    }
}

void testChannelSynchronizer() {
    NullLogger logger;
    const ChannelRecord r1{1, "RoomA", "room_a", "function init() end"};
    FakeChannelRepository repo({r1});
    FakeSyncTarget target;

    ChannelSynchronizer sync(repo, target, std::chrono::milliseconds(60),
                             logger);
    check(sync.syncNow(), "initial syncNow failed");
    check(target.syncCalls == 1 && target.lastRecords.size() == 1,
          "expected 1 sync call");

    // Immediately calling syncIfDue should be throttled
    check(!sync.syncIfDue(), "syncIfDue should throttle within interval");
    check(target.syncCalls == 1, "syncCalls should still be 1");

    // After interval elapses, updated records are synced
    const ChannelRecord r2{2, "RoomB", "room_b", "function init() end"};
    repo.updateRecords({r1, r2});
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    check(sync.syncIfDue(), "syncIfDue should trigger after interval");
    check(target.syncCalls == 2 && target.lastRecords.size() == 2,
          "expected 2 records after second sync");
}

void testConnectionsWaitingShutdown() {
    ConnectionsWaiting queue;
    std::optional<std::unique_ptr<IClientSocket>> popped;
    std::thread waiter([&]() { popped = queue.pop(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    queue.shutdown();
    waiter.join();
    check(!popped.has_value(), "shutdown must unblock pop() with nullopt");
}

void testSelectorSplitHandshakeAndSilentTimeout() {
    NullLogger logger;
    ConnectionsWaiting queue;
    FakeRouter router;
    const RFC_6455Factory protoFactory;

    ChannelSelector selector(queue, router, protoFactory, logger,
                             std::chrono::milliseconds(150));
    selector.start();

    // 1. Silent client times out cleanly without stalling selector
    {
        std::array<int, 2> fds{-1, -1};
        check(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0,
                           fds.data()) == 0,
              "socketpair failed");
        TCPClient silentClient(fds[1], logger);
        silentClient.setSocketTimeout(std::chrono::seconds(2));
        queue.insert(std::make_unique<TCPClient>(fds[0], logger));

        std::array<char, 16> tmp{};
        check(silentClient.recv(tmp) <= 0,
              "silent client should be closed after handshake timeout");
        check(router.routedCount() == 0,
              "silent client must not be routed");
    }

    // 2. Split handshake across two writes succeeds
    {
        std::array<int, 2> fds{-1, -1};
        check(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0,
                           fds.data()) == 0,
              "socketpair failed");
        TCPClient client(fds[1], logger);
        client.setSocketTimeout(std::chrono::seconds(2));
        queue.insert(std::make_unique<TCPClient>(fds[0], logger));

        const std::string part1 =
            "GET /chat HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n";
        const std::string part2 =
            "Connection: Upgrade\r\nSec-WebSocket-Key: "
            "dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
        check(client.send(part1), "split part1 send failed");
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        check(client.send(part2), "split part2 send failed");

        const std::string resp = readUntil(client, "\r\n\r\n");
        check(resp.find("101 Switching Protocols") != std::string::npos,
              "split handshake did not return 101");
        check(waitUntil([&]() { return router.routedCount() == 1; }),
              "split handshake client was not routed");
    }

    queue.shutdown();
    selector.stop();
}

void testListenerEndToEndIncludingBurstAndControlFrames() {
    NullLogger logger;
    const RFC_6455 proto;

    ChannelRecord chat;
    chat.id = 4;
    chat.name = "ScribbleChat";
    chat.channel = "chat";
    chat.script = R"lua(
        beats = 0
        function init() end
        function onBeat()
            beats = beats + 1
        end
        function onConnect(uid)
            sendTo(uid, "welcome:" .. uid)
        end
        function onMessage(uid, msg)
            if msg == "kickme" then
                disconnectUser(uid)
                return
            end
            broadcast(uid, msg)
        end
        function onDisconnect(uid)
            broadcast(uid, "User disconnected")
        end
    )lua";

    FakeChannelRepository repo({chat});
    ScriptLoaderFactory scriptFactory(logger, "lualibs/json.lua");
    EpollPollerFactory pollerFactory(logger);
    ChannelRegistry registry(scriptFactory, pollerFactory, logger, 2);
    ChannelSynchronizer synchronizer(repo, registry, std::chrono::seconds(1),
                                     logger);

    TCPListener listenerSocket(logger);
    const RFC_6455Factory protoFactory;

    ServerConfig config;
    config.port = 0;  // Ephemeral port
    config.channelSelectors = 2;
    config.scriptUpdateDelay = std::chrono::seconds(1);
    config.beatInterval = std::chrono::milliseconds(50);

    ListenerClass listener(config, listenerSocket, synchronizer, registry,
                           protoFactory, logger);
    check(listener.start(), "ListenerClass::start() failed");

    const std::uint16_t port = listener.boundPort();
    check(port > 0, "Expected ephemeral port > 0");
    check(listener.availableChannels() == "ScribbleChat\n",
          "availableChannels mismatch");

    const std::string validHandshake =
        "GET /chat HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";

    auto c1 = connectLoopback(port, logger);
    auto c2 = connectLoopback(port, logger);
    check(c1->send(validHandshake), "c1 handshake send failed");
    check(c2->send(validHandshake), "c2 handshake send failed");

    const std::string r1 = readUntil(*c1, "\r\n\r\n");
    const std::string r2 = readUntil(*c2, "\r\n\r\n");
    check(r1.find("101 Switching Protocols") != std::string::npos &&
              r1.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos,
          "c1 101 response invalid");
    check(r2.find("101 Switching Protocols") != std::string::npos,
          "c2 101 response invalid");

    check(readDecodedWs(*c1, proto).starts_with("welcome:"),
          "c1 welcome message missing");
    check(readDecodedWs(*c2, proto).starts_with("welcome:"),
          "c2 welcome message missing");
    check(waitUntil([&]() { return listener.usersConnected() == 2; }),
          "expected 2 users connected");

    // 3rd client exceeds maxConnections=2 -> receives "User limit reached!"
    auto c3 = connectLoopback(port, logger);
    check(c3->send(validHandshake), "c3 handshake send failed");
    check(readUntil(*c3, "\r\n\r\n").find("101 Switching Protocols") !=
              std::string::npos,
          "c3 handshake failed");
    check(readDecodedWs(*c3, proto) == "User limit reached!",
          "c3 should receive User limit reached!");

    // 15 KB burst delivered cleanly in one broadcast
    const std::string burstPayload(15000, 'B');
    check(c1->send(proto.encode(burstPayload)), "c1 15KB burst send failed");
    check(readDecodedWs(*c2, proto) == burstPayload,
          "c2 did not receive complete 15KB burst");

    // Ping -> automatic Pong
    check(c1->send(proto.encode("keepalive", WSOpcode::Ping)),
          "c1 ping send failed");
    {
        std::array<char, 64> pongBuf{};
        const ssize_t n = c1->recv(pongBuf);
        check(n > 0, "expected pong bytes");
        const std::string_view rawPong(pongBuf.data(),
                                       static_cast<std::size_t>(n));
        check(proto.packetOpcode(rawPong) == WSOpcode::Pong &&
                  proto.decode(rawPong) == "keepalive",
              "expected matching Pong response");
    }

    // Self-disconnect inside onMessage must not crash or invalidate iterators
    check(c1->send(proto.encode("kickme")), "c1 send kickme failed");
    check(readDecodedWs(*c2, proto) == "User disconnected",
          "c2 did not receive disconnect notification");
    check(waitUntil([&]() { return listener.usersConnected() == 1; }),
          "expected 1 user connected after disconnectUser");

    // Close frame cleanly disconnects c2
    check(c2->send(proto.encode("", WSOpcode::Close)), "c2 close send failed");
    check(waitUntil([&]() { return listener.usersConnected() == 0; }),
          "expected 0 users after Close frame");

    // Unknown channel returns 404
    auto cBad = connectLoopback(port, logger);
    const std::string badHandshake =
        "GET /does_not_exist HTTP/1.1\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";
    check(cBad->send(badHandshake), "cBad send failed");
    const std::string badResp = readUntil(*cBad, "\r\n\r\n");
    check(badResp.find("404 Not Found") != std::string::npos,
          "expected 404 for unknown channel");

    // Shutdown must complete promptly without hanging
    const auto t0 = std::chrono::steady_clock::now();
    listener.setStatus(0);
    check(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(1),
          "shutdown took too long");
}

}  // namespace

int main() {
    try {
        testConsoleOpenClosed();
        testChannelSynchronizer();
        testConnectionsWaitingShutdown();
        testSelectorSplitHandshakeAndSilentTimeout();
        testListenerEndToEndIncludingBurstAndControlFrames();
        std::cout << "unit_server: all tests passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "unit_server failed: " << ex.what() << '\n';
        return 1;
    }
}
