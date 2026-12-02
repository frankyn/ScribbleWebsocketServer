#ifndef SERVER_HEADER
#define SERVER_HEADER

#include <memory>
#include <string>
#include <vector>
#include "./common/TCPListener.h"
#include "./common/ThreadClass.h"
#include "./protocols/WSProtocol.h"
#include "ChannelHeartbeat.h"
#include "ChannelRegistry.h"
#include "ChannelSelector.h"
#include "ChannelSynchronizer.h"
#include "ConnectionQueue.h"
#include "ServerConfig.h"

namespace scribble {

/*
    ServerStatus:
        Read-only view of the server used by the console.
*/
class ServerStatus {
public:
    virtual ~ServerStatus() = default;
    virtual int usersConnected() = 0;
    virtual std::string availableChannels() = 0;
};

/*
    Server:
        Accepts TCP connections and queues them for the channel selectors.
        A ChannelHeartbeat thread syncs channels and sends each channel a
        beat on a fixed schedule.

        Collaborators are passed in; main() decides which implementations
        to use.
*/
class Server : public ThreadClass, public ServerStatus {
public:
    Server(ServerConfig serverConfig, ChannelRegistry &channelRegistry,
           ChannelSynchronizer &channelSynchronizer, WSProtocolFactory &protocolFactory);

    ~Server() override;

    // Loads channels, starts the selectors and begins listening.
    // Returns false if the server could not start.
    bool start();

    // Stops accepting, then stops selectors and channels.
    void stop();

    // ServerStatus
    int usersConnected() override;

    std::string availableChannels() override;

private:
    void Setup() override;
    void Execute() override;

    ServerConfig config;
    ChannelRegistry &registry;
    ChannelSynchronizer &synchronizer;
    WSProtocolFactory &protocols;
    ConnectionQueue queue;
    std::vector<std::unique_ptr<ChannelSelector>> selectors;
    TCPListener listenerSocket;
    ChannelHeartbeat heartbeat;
};

}  // namespace scribble

#endif
