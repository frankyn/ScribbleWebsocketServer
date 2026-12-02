#ifndef CHANNEL_SELECTOR_HEADER
#define CHANNEL_SELECTOR_HEADER

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "./common/ILogger.h"
#include "./protocols/WSProtocol.h"
#include "ChannelRegistry.h"
#include "ConnectionsWaiting.h"

namespace scribble {

/*
    Reads protocol handshakes and routes each client into the matching Channel
*/
class ChannelSelector {
public:
    ChannelSelector(
        ConnectionsWaiting& waiting, IChannelRegistry& channels,
        const IProtocolFactory& protocolFactory, ILogger& logger,
        std::chrono::milliseconds handshakeTimeout = std::chrono::seconds(5));
    ~ChannelSelector();

    ChannelSelector(const ChannelSelector&) = delete;
    ChannelSelector& operator=(const ChannelSelector&) = delete;
    ChannelSelector(ChannelSelector&&) = delete;
    ChannelSelector& operator=(ChannelSelector&&) = delete;

    void start();
    void stop();
    void setStatus(int s);

private:
    void runLoop();
    void handleSocket(std::unique_ptr<IClientSocket> socket);

    ConnectionsWaiting& connectionsWaiting_;
    IChannelRegistry& channels_;
    const IProtocolFactory& protocolFactory_;
    ILogger& logger_;
    std::chrono::milliseconds handshakeTimeout_;

    std::atomic<bool> status_{false};
    std::thread worker_;
};

}  // namespace scribble

#endif
