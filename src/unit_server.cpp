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

using namespace scribble;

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

// Reads from a client while keeping bytes that arrive past what the caller
// asked for: the server may send the 101 response and the first frame (or
// two frames) in one segment, and a reader that drops them would hang.
class BufferedReader {
public:
    explicit BufferedReader(TCPClient& client) : client_(&client) {}

    std::string readUntil(std::string_view marker) {
        std::size_t pos = 0;
        while ((pos = pending_.find(marker)) == std::string::npos) {
            if (!fill()) {
                return std::exchange(pending_, {});
            }
        }
        std::string head = pending_.substr(0, pos + marker.size());
        pending_.erase(0, pos + marker.size());
        return head;
    }

    std::string readDecodedWs(const RFC_6455& proto) {
        while (!proto.packetComplete(pending_)) {
            if (!fill()) {
                return {};
            }
        }
        const std::size_t length = proto.packetRealLength(pending_);
        const std::string frame = pending_.substr(0, length);
        pending_.erase(0, length);
        return proto.decode(frame);
    }

private:
    bool fill() {
        std::array<char, 1024> buf{};
        const ssize_t n = client_->recv(buf);
        if (n <= 0) {
            return false;
        }
        pending_.append(buf.data(), static_cast<std::size_t>(n));
        return true;
    }

    TCPClient* client_;
    std::string pending_;
};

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
    BufferedReader c1r(*c1);
    BufferedReader c2r(*c2);
    check(c1->send(validHandshake), "c1 handshake send failed");
    check(c2->send(validHandshake), "c2 handshake send failed");

    const std::string r1 = c1r.readUntil("\r\n\r\n");
    const std::string r2 = c2r.readUntil("\r\n\r\n");
    check(r1.find("101 Switching Protocols") != std::string::npos &&
              r1.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos,
          "c1 101 response invalid");
    check(r2.find("101 Switching Protocols") != std::string::npos,
          "c2 101 response invalid");

    check(c1r.readDecodedWs(proto).starts_with("welcome:"),
          "c1 welcome message missing");
    check(c2r.readDecodedWs(proto).starts_with("welcome:"),
          "c2 welcome message missing");
    check(waitUntil([&]() { return listener.usersConnected() == 2; }),
          "expected 2 users connected");

    // Masked RFC 6455 text frame "Hello" from c1 -> broadcast to c2
    const std::string maskedHello(
        "\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 11);
    check(c1->send(maskedHello), "c1 send Hello failed");
    check(c2r.readDecodedWs(proto) == "Hello", "c2 did not receive Hello");

    // Self-disconnect inside onMessage must not crash or invalidate iterators
    const std::string kickFrame = proto.encode("kickme");
    check(c1->send(kickFrame), "c1 send kickme failed");
    check(c2r.readDecodedWs(proto) == "User disconnected",
          "c2 did not receive disconnect notification");
    check(waitUntil([&]() { return listener.usersConnected() == 1; }),
          "expected 1 user connected after disconnectUser");

    // Unknown channel returns 404
    auto cBad = connectLoopback(port, logger);
    BufferedReader cBadr(*cBad);
    const std::string badHandshake =
        "GET /does_not_exist HTTP/1.1\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";
    check(cBad->send(badHandshake), "cBad send failed");
    const std::string badResp = cBadr.readUntil("\r\n\r\n");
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
