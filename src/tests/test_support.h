/*
    Shared by the unit_core test files: the CHECK and RUN macros, helpers
    for sockets and waiting, and one run function per component.
*/
#ifndef SCRIBBLE_TEST_SUPPORT_H
#define SCRIBBLE_TEST_SUPPORT_H

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <thread>

#include "../ChannelSynchronizer.h"
#include "../Connection.h"  // fakes.h holds unique_ptr<Connection>
#include "../protocols/rfc_6455/RFC_6455.h"
#include "fakes.h"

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

#define RUN(test) do { test(); std::cout << "PASS " #test << std::endl; } while (0)

namespace scribble::test {

inline const std::string HANDSHAKE =
        "GET /chat HTTP/1.1\r\nHost: server.example.com\r\nUpgrade: websocket\r\n"
        "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Origin: http://example.com\r\nSec-WebSocket-Version: 13\r\n\r\n";

// What `fd` has ready to read now, without waiting.
inline std::string readAll(int fd) {
    char buffer[1024];
    ssize_t n = ::recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
    return n > 0 ? std::string(buffer, static_cast<size_t>(n)) : std::string();
}

// Reads from `fd` until `bytes` have arrived or two seconds pass.
inline std::string readBytes(int fd, size_t bytes) {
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

// Polls `done` every 10 ms for up to 2 s.
inline void waitUntil(const std::function<bool()> &done) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// A frame as a client sends it: masked, as RFC 6455 section 5.3 requires.
inline std::string clientFrame(const std::string &payload, WSOpcode opcode = WSOpcode::Text,
                               bool fin = true) {
    RFC_6455::FrameOptions options;
    options.fin = fin;
    options.mask = true;
    return RFC_6455().encode(payload, opcode, options);
}

// A fixed point on the synchronizer's clock, `seconds` after its epoch.
inline ChannelSynchronizer::Clock::time_point at(int seconds) {
    return ChannelSynchronizer::Clock::time_point(std::chrono::seconds(seconds));
}

}  // namespace scribble::test

// One per component file (<component>_tests.cpp); unit_core.cpp runs them.
void runLoggerTests();
void runThreadTests();
void runConnectionQueueTests();
void runConnectionTests();
void runChannelRegistryTests();
void runChannelSynchronizerTests();
void runChannelSelectorTests();
void runChannelTests();
void runChannelHeartbeatTests();
void runConsoleTests();
void runProtocolTests();

#endif
