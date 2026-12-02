// Unit tests for ChannelSelector: handshakes, routing and refusing connections.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../ChannelRegistry.h"
#include "../ChannelSelector.h"
#include "../Connection.h"
#include "../ConnectionQueue.h"
#include "../protocols/rfc_6455/RFC_6455.h"

using namespace scribble;
using namespace scribble::test;

namespace {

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

void selectorAnswersBadRequestWith400() {
    ConnectionQueue queue;
    RFC_6455_Factory protocols;
    FakeDirectory directory;
    ChannelSelector selector(queue, protocols, directory);
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    std::string plainGet = "GET /chat HTTP/1.1\r\nHost: example.com\r\n\r\n";
    CHECK(::send(fds[1], plainGet.c_str(), plainGet.size(), 0) > 0);

    selector.handle(fds[0]);

    CHECK(readAll(fds[1]).find("HTTP/1.1 400 Bad Request") == 0);
    CHECK(directory.routed.empty());
    ::close(fds[1]);
}

}  // namespace

void runChannelSelectorTests() {
    RUN(selectorRoutesConnectionToRequestedChannel);
    RUN(selectorAnswersHandshakeWithSwitchingProtocols);
    RUN(selectorAnswersUnknownChannelWith404);
    RUN(selectorClosesUnknownChannelWithoutRouting);
    RUN(selectorAnswersFullChannelWith503);
    RUN(selectorRoutesNothingWhenDirectoryRejects);
    RUN(selectorClosesUnroutableConnections);
    RUN(selectorTimesOutSilentClients);
    RUN(selectorRoutesNothingFromSilentClients);
    RUN(selectorHangsUpOnSilentClients);
    RUN(selectorReadsHandshakeSplitAcrossPackets);
    RUN(selectorAnswersBadRequestWith400);
    RUN(selectorTimesOutClientsThatTrickleBytes);
    RUN(selectorThreadStopsPromptly);
}
