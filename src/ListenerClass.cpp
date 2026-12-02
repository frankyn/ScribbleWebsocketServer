#include "ListenerClass.h"

#include <algorithm>
#include <utility>

namespace scribble {

ListenerClass::ListenerClass(ServerConfig config, ITcpListener& listenerSocket,
                             IChannelRepository& channelRepository,
                             IChannelRegistry& channels,
                             const IProtocolFactory& protocolFactory,
                             ILogger& logger)
    : config_(std::move(config)),
      listenerSocket_(listenerSocket),
      channelRepository_(channelRepository),
      channels_(channels),
      protocolFactory_(protocolFactory),
      logger_(logger) {}

ListenerClass::~ListenerClass() { stop(); }

bool ListenerClass::start() {
    bool expected = false;
    if (!status_.compare_exchange_strong(expected, true)) {
        return true;
    }

    if (!listenerSocket_.bind(config_.port)) {
        logger_.print("Listener: Unable to bind port");
        status_.store(false);
        return false;
    }

    if (!listenerSocket_.listen(config_.connectionQueue)) {
        logger_.print("Listener: Unable to listen on port");
        listenerSocket_.closeListener();
        status_.store(false);
        return false;
    }

    if (const auto records = channelRepository_.fetchChannels()) {
        channels_.syncChannels(*records);
    } else {
        logger_.print("Listener: Failed to load initial channels");
    }

    const auto now = std::chrono::steady_clock::now();
    lastUpdateCheck_ = now;
    lastBeat_ = now;

    const std::size_t selectorCount =
        std::max<std::size_t>(1, config_.channelSelectors);
    chselect_.reserve(selectorCount);
    for (std::size_t i = 0; i < selectorCount; ++i) {
        auto selector = std::make_unique<ChannelSelector>(
            connectionsWaiting_, channels_, protocolFactory_, logger_);
        selector->start();
        chselect_.push_back(std::move(selector));
    }

    logger_.print("Listener: Starting");
    worker_ = std::thread(&ListenerClass::runLoop, this);
    return true;
}

void ListenerClass::stop() {
    status_.store(false);
    listenerSocket_.wake();

    if (worker_.joinable()) {
        worker_.join();
    }

    connectionsWaiting_.shutdown();
    for (auto& selector : chselect_) {
        if (selector) {
            selector->stop();
        }
    }
    chselect_.clear();

    channels_.stopAll();
    listenerSocket_.closeListener();
}

void ListenerClass::setStatus(int s) {
    if (s == 0) {
        stop();
    }
}

void ListenerClass::handleConnection(std::unique_ptr<IClientSocket> socket) {
    connectionsWaiting_.insert(std::move(socket));
}

void ListenerClass::runLoop() {
    logger_.print("Listener: Started");
    constexpr std::chrono::milliseconds kAcceptPollSlice(50);

    while (status_.load()) {
        checkForUpdates();

        const auto now = std::chrono::steady_clock::now();
        if (now - lastBeat_ >= config_.beatInterval) {
            doBeat();
            lastBeat_ = now;
        }

        if (auto clientSocket = listenerSocket_.accept(kAcceptPollSlice)) {
            logger_.print("Listener: New Connection");
            handleConnection(std::move(clientSocket));
        }
    }
}

void ListenerClass::doBeat() { channels_.doBeat(); }

int ListenerClass::checkForUpdates() {
    const auto now = std::chrono::steady_clock::now();
    if (now - lastUpdateCheck_ >= config_.scriptUpdateDelay) {
        lastUpdateCheck_ = now;
        if (const auto records = channelRepository_.fetchChannels()) {
            channels_.syncChannels(*records);
        }
    }
    return 1;
}

std::uint16_t ListenerClass::boundPort() const noexcept {
    return listenerSocket_.boundPort();
}

std::string ListenerClass::availableChannels() const {
    return channels_.availableChannels();
}

std::size_t ListenerClass::usersConnected() const {
    return channels_.usersConnected();
}

}  // namespace scribble
