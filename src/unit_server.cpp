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
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "./Channel.h"
#include "./ChannelRegistry.h"
#include "./Connection.h"
#include "./ConnectionsWaiting.h"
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
        return records_;
    }

    void updateRecords(std::vector<ChannelRecord> records) {
        const std::scoped_lock lock(mutex_);
        records_ = std::move(records);
    }

private:
    std::mutex mutex_;
    std::vector<ChannelRecord> records_;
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
    std::array<char, 1024> buf{};
    for (int i = 0; i < 20; ++i) {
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

void testConnectionsWaitingShutdown() {
    ConnectionsWaiting queue;
    std::optional<std::unique_ptr<IClientSocket>> popped;
    std::thread waiter([&]() { popped = queue.pop(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    queue.shutdown();
    waiter.join();
    check(!popped.has_value(), "shutdown must unblock pop() with nullopt");
}

void testListenerEndToEnd() {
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

    TCPListener listenerSocket(logger);
    const RFC_6455Factory protoFactory;

    ServerConfig config;
    config.port = 0;  // Ephemeral port
    config.channelSelectors = 2;
    config.scriptUpdateDelay = std::chrono::seconds(1);
    config.beatInterval = std::chrono::milliseconds(50);

    ListenerClass listener(config, listenerSocket, repo, registry, protoFactory,
                           logger);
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

    // Masked RFC 6455 text frame "Hello" from c1 -> broadcast to c2
    const std::string maskedHello(
        "\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 11);
    check(c1->send(maskedHello), "c1 send Hello failed");
    check(readDecodedWs(*c2, proto) == "Hello", "c2 did not receive Hello");

    // Self-disconnect inside onMessage must not crash or invalidate iterators
    const std::string kickFrame = proto.encode("kickme");
    check(c1->send(kickFrame), "c1 send kickme failed");
    check(readDecodedWs(*c2, proto) == "User disconnected",
          "c2 did not receive disconnect notification");
    check(waitUntil([&]() { return listener.usersConnected() == 1; }),
          "expected 1 user connected after disconnectUser");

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
        testConnectionsWaitingShutdown();
        testListenerEndToEnd();
        std::cout << "unit_server: all tests passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "unit_server failed: " << ex.what() << '\n';
        return 1;
    }
}
