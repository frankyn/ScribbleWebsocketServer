#ifndef LISTENER_HEADER
#define LISTENER_HEADER

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "./common/ILogger.h"
#include "./common/TCPListener.h"
#include "./protocols/WSProtocol.h"
#include "ChannelRegistry.h"
#include "ChannelSelector.h"
#include "ChannelSynchronizer.h"
#include "ConnectionsWaiting.h"
#include "ServerConfig.h"

class ListenerClass {
public:
    ListenerClass(ServerConfig config, ITcpListener& listenerSocket,
                  IChannelSynchronizer& synchronizer,
                  IChannelRegistry& channels,
                  const IProtocolFactory& protocolFactory, ILogger& logger);
    ~ListenerClass();

    ListenerClass(const ListenerClass&) = delete;
    ListenerClass& operator=(const ListenerClass&) = delete;
    ListenerClass(ListenerClass&&) = delete;
    ListenerClass& operator=(ListenerClass&&) = delete;

    bool start();
    void stop();
    void setStatus(int s);

    void handleConnection(std::unique_ptr<IClientSocket> socket);

    [[nodiscard]] std::uint16_t boundPort() const noexcept;
    [[nodiscard]] std::size_t usersConnected() const;
    [[nodiscard]] std::string availableChannels() const;
    int checkForUpdates();

private:
    void runLoop(const std::stop_token& stopToken);
    void doBeat();

    ServerConfig config_;
    ITcpListener& listenerSocket_;
    IChannelSynchronizer& synchronizer_;
    IChannelRegistry& channels_;
    const IProtocolFactory& protocolFactory_;
    ILogger& logger_;

    ConnectionsWaiting connectionsWaiting_;
    std::vector<std::unique_ptr<ChannelSelector>> chselect_;

    std::jthread worker_;
    std::chrono::steady_clock::time_point lastBeat_;
};

#endif
