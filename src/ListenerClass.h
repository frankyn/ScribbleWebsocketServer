#ifndef LISTENER_HEADER
#define LISTENER_HEADER

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "./common/ILogger.h"
#include "./common/TCPListener.h"
#include "./mysql/IDatabase.h"
#include "./protocols/WSProtocol.h"
#include "ChannelRegistry.h"
#include "ChannelSelector.h"
#include "ConnectionsWaiting.h"
#include "ServerConfig.h"

namespace scribble {

class ListenerClass {
public:
    ListenerClass(ServerConfig config, ITcpListener& listenerSocket,
                  IChannelRepository& channelRepository,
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
    void runLoop();
    void doBeat();

    ServerConfig config_;
    ITcpListener& listenerSocket_;
    IChannelRepository& channelRepository_;
    IChannelRegistry& channels_;
    const IProtocolFactory& protocolFactory_;
    ILogger& logger_;

    ConnectionsWaiting connectionsWaiting_;
    std::vector<std::unique_ptr<ChannelSelector>> chselect_;

    std::atomic<bool> status_{false};
    std::thread worker_;
    std::chrono::steady_clock::time_point lastUpdateCheck_;
    std::chrono::steady_clock::time_point lastBeat_;
};

}  // namespace scribble

#endif
