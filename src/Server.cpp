#include "Server.h"

#include <utility>

namespace scribble {

// Accept() returns at least this often (seconds) to check for shutdown.
static const int ACCEPT_TIMEOUT_SECONDS = 25;

Server::Server(ServerConfig serverConfig, ChannelRegistry &channelRegistry,
               ChannelSynchronizer &channelSynchronizer, WSProtocolFactory &protocolFactory)
        : config(std::move(serverConfig)), registry(channelRegistry),
          synchronizer(channelSynchronizer), protocols(protocolFactory),
          heartbeat(channelRegistry, channelSynchronizer,
                    std::chrono::milliseconds(config.beatIntervalMs)) {
}

Server::~Server() {
    stop();
}

bool Server::start() {
    if (!synchronizer.sync()) {
        return false;
    }
    for (int i = 0; i < config.channelSelectors; ++i) {
        auto selector = std::make_unique<ChannelSelector>(queue, protocols, registry);
        selector->Start();
        selectors.push_back(std::move(selector));
    }
    if (!listenerSocket.bind(config.port) || !listenerSocket.listen(config.connectionQueue)) {
        return false;
    }
    listenerSocket.setTimeout(listenerSocket.getSocket(), ACCEPT_TIMEOUT_SECONDS, 0);
    heartbeat.Start();
    Log("Listener: Starting");
    return Start();
}

void Server::stop() {
    RequestStop();
    if (IsRunning()) {
        // Wake the listener thread from accept() instead of waiting for the
        // accept timeout.
        ::shutdown(listenerSocket.getSocket(), SHUT_RDWR);
    }
    Wait();
    heartbeat.RequestStop();
    heartbeat.Wait();
    selectors.clear();  // each destructor stops and joins its thread
    registry.stopAll();
}

void Server::Setup() {
}

void Server::Execute() {
    Log("Listener: Started");
    while (!StopRequested()) {
        // Beats and channel syncs run on the heartbeat thread, so this
        // thread only accepts.
        int incomingFD = listenerSocket.accept();
        if (incomingFD >= 0) {
            Log("Listener: New Connection");
            queue.push(incomingFD);
        }
    }
}

int Server::usersConnected() {
    return registry.usersConnected();
}

std::string Server::availableChannels() {
    return registry.names();
}

}  // namespace scribble
