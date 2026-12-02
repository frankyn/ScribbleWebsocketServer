#include <cerrno>
#include <memory>
#include "ChannelSelector.h"
#include "Connection.h"

namespace scribble {

// How long a selector waits for a socket before re-checking for shutdown.
static const int QUEUE_POLL_MS = 500;

// Larger opening requests are rejected.
static const size_t MAX_HANDSHAKE_BYTES = 8192;

// Sent when the opening request is not a valid WebSocket upgrade.
static const std::string BAD_REQUEST_RESPONSE =
        "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nSec-WebSocket-Version: 13\r\n"
        "Content-Length: 0\r\n\r\n";

// Sent instead of the upgrade when the requested channel is full.
static const std::string FULL_RESPONSE =
        "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";

// Sent instead of the upgrade when the requested channel does not exist.
static const std::string NOT_FOUND_RESPONSE =
        "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";

ChannelSelector::ChannelSelector(ConnectionQueue &connectionQueue,
                                 WSProtocolFactory &protocolFactory,
                                 ChannelDirectory &directory,
                                 std::chrono::milliseconds timeout)
        : queue(connectionQueue), protocols(protocolFactory), channels(directory),
          handshakeTimeout(timeout) {
}

namespace {
// Reads the client's HTTP upgrade request up to the blank line that ends
// its headers. Returns an empty string on error, oversize input, or if the
// whole request has not arrived within `timeout`. The timeout covers the
// whole request, so a client trickling bytes cannot hold the thread longer.
std::string readHandshake(Connection &connection, std::chrono::milliseconds timeout) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline = Clock::now() + timeout;
    std::string request;
    char buffer[1024];
    while (request.find("\r\n\r\n") == std::string::npos) {
        if (request.size() > MAX_HANDSHAKE_BYTES) {
            return {};
        }
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        if (remaining <= std::chrono::milliseconds(0)) {
            return {};
        }
        connection.setReceiveTimeout(remaining);
        int bytes = connection.recv(buffer, sizeof(buffer));
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        if (bytes <= 0) {
            return {};  // closed, error, or receive timeout
        }
        request.append(buffer, static_cast<size_t>(bytes));
    }
    return request;
}
}  // namespace

ChannelSelector::~ChannelSelector() {
    RequestStop();
    Wait();
}

void ChannelSelector::Setup() {
    Log("Channel Selector: started");
}

void ChannelSelector::Execute() {
    while (!StopRequested()) {
        int desc = 0;
        if (queue.pop(desc, QUEUE_POLL_MS)) {
            handle(desc);
        }
    }
}

void ChannelSelector::handle(int desc) {
    Log("Channel Selector: new connection");
    auto connection = std::make_unique<Connection>(desc, protocols.create());
    if (!routeAfterHandshake(connection)) {
        connection->close();
    }
}

bool ChannelSelector::routeAfterHandshake(std::unique_ptr<Connection> &connection) {
    Log("Channel Selector: waiting for handshake");
    // A client that connects and never finishes its request must not hold
    // this thread.
    std::string request = readHandshake(*connection, handshakeTimeout);
    connection->setReceiveTimeout(std::chrono::milliseconds(0));
    Log("Channel Selector: handshake checking");
    if (request.empty()) {
        return false;
    }
    Log("Channel Selector: handshake received");
    WSAttributes attributes;
    if (connection->handshake(request, &attributes) != 0) {
        Log("Channel Selector: not a valid WebSocket request");
        connection->send(BAD_REQUEST_RESPONSE.c_str(), BAD_REQUEST_RESPONSE.length());
        return false;
    }
    if (!channels.exists(attributes.channel)) {
        // Refuse before upgrading, so clients see why the connection failed.
        Log("Channel Selector: Channel Not found: " + attributes.channel);
        connection->send(NOT_FOUND_RESPONSE.c_str(), NOT_FOUND_RESPONSE.length());
        return false;
    }
    if (!channels.hasRoom(attributes.channel)) {
        Log("Channel Selector: Channel full: " + attributes.channel);
        connection->send(FULL_RESPONSE.c_str(), FULL_RESPONSE.length());
        return false;
    }
    connection->send(attributes.response.c_str(), attributes.response.length());
    if (!channels.route(attributes.channel, connection)) {
        Log("Channel Selector: Channel Not found");
        return false;
    }
    Log("Channel Selector: Connection sent to: " + attributes.channel);
    return true;
}

}  // namespace scribble
