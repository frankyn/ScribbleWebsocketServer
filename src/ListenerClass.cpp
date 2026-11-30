#include "ListenerClass.h"

#include <algorithm>
#include <utility>

ListenerClass::ListenerClass(ServerConfig config, ITcpListener& listenerSocket,
                             IChannelSynchronizer& synchronizer,
                             IChannelRegistry& channels,
                             const IProtocolFactory& protocolFactory,
                             ILogger& logger)
    : config_(std::move(config)),
      listenerSocket_(listenerSocket),
      synchronizer_(synchronizer),
      channels_(channels),
      protocolFactory_(protocolFactory),
      logger_(logger) {}

ListenerClass::~ListenerClass() { stop(); }

bool ListenerClass::start() {
    if (worker_.joinable()) {
        return true;
    }

    if (!listenerSocket_.bind(config_.port)) {
        logger_.print("Listener: Unable to bind port");
        return false;
    }

    if (!listenerSocket_.listen(config_.connectionQueue)) {
        logger_.print("Listener: Unable to listen on port");
        listenerSocket_.closeListener();
        return false;
    }

    synchronizer_.syncNow();
    lastBeat_ = std::chrono::steady_clock::now();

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
    worker_ = std::jthread(
        [this](const std::stop_token& token) { runLoop(token); });
    return true;
}

void ListenerClass::stop() {
    if (worker_.joinable()) {
        worker_.request_stop();
        listenerSocket_.wake();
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

void ListenerClass::runLoop(const std::stop_token& stopToken) {
    logger_.print("Listener: Started");
    constexpr std::chrono::milliseconds kAcceptPollSlice(50);

    while (!stopToken.stop_requested()) {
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
    synchronizer_.syncIfDue();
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
