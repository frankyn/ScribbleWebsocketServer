#include "ChannelSelector.h"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "Connection.h"

namespace scribble {

namespace {

constexpr std::size_t kMaxHandshakeRequestBytes = 8192;
constexpr std::string_view kHttpNotFound =
    "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n";

}  // namespace

ChannelSelector::ChannelSelector(ConnectionsWaiting& waiting,
                                 IChannelRegistry& channels,
                                 const IProtocolFactory& protocolFactory,
                                 ILogger& logger,
                                 std::chrono::milliseconds handshakeTimeout)
    : connectionsWaiting_(waiting),
      channels_(channels),
      protocolFactory_(protocolFactory),
      logger_(logger),
      handshakeTimeout_(handshakeTimeout) {}

ChannelSelector::~ChannelSelector() { stop(); }

void ChannelSelector::start() {
    bool expected = false;
    if (!status_.compare_exchange_strong(expected, true)) {
        return;
    }
    worker_ = std::thread(&ChannelSelector::runLoop, this);
}

void ChannelSelector::stop() {
    status_.store(false);
    if (worker_.joinable()) {
        worker_.join();
    }
}

void ChannelSelector::setStatus(int s) {
    if (s == 0) {
        status_.store(false);
    }
}

void ChannelSelector::runLoop() {
    logger_.print("Channel Selector: started");

    while (status_.load()) {
        auto socketOpt = connectionsWaiting_.pop();
        if (!socketOpt) {
            break;
        }
        handleSocket(std::move(*socketOpt));
    }
}

void ChannelSelector::handleSocket(std::unique_ptr<IClientSocket> socket) {
    if (!socket || !socket->isConnected()) {
        return;
    }

    logger_.print("Channel Selector: new connection");
    socket->setSocketTimeout(handshakeTimeout_);

    auto protocol = protocolFactory_.create();
    if (!protocol) {
        socket->closeSocket();
        return;
    }

    auto newConnection =
        std::make_unique<Connection>(std::move(socket), std::move(protocol));

    std::string request;
    std::array<char, 1024> buffer{};
    WSAttributes attributes;
    bool handshakeOk = false;

    logger_.print("Channel Selector: waiting for handshake");
    while (request.size() < kMaxHandshakeRequestBytes) {
        const ssize_t bytes = newConnection->recv(buffer);
        if (bytes <= 0) {
            break;
        }
        request.append(buffer.data(), static_cast<std::size_t>(bytes));
        logger_.print("Channel Selector: handshake checking");
        if (newConnection->handshake(request, &attributes) == 0) {
            handshakeOk = true;
            break;
        }
        if (request.find("\r\n\r\n") != std::string::npos) {
            break;
        }
    }

    if (!handshakeOk) {
        logger_.print("Channel Selector: unable to find protocol");
        newConnection->close();
        return;
    }

    logger_.print("Channel Selector: handshake received");

    if (!channels_.hasChannel(attributes.channel)) {
        logger_.print("Channel Selector: Channel Not found");
        newConnection->send(kHttpNotFound);
        newConnection->close();
        return;
    }

    if (!newConnection->send(attributes.response)) {
        newConnection->close();
        return;
    }

    newConnection->setNonBlocking(true);

    logger_.print("Channel Selector: Connection sent to: " +
                  attributes.channel);
    if (!channels_.addConnectionToChannel(attributes.channel,
                                          std::move(newConnection))) {
        logger_.print("Channel Selector: Channel Not found");
    }
}

}  // namespace scribble
