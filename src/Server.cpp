#include "Server.h"

#include <utility>

namespace scribble {

// Accept() returns at least this often (seconds) so beats and syncs run
// even when no client connects.
static const int ACCEPT_TIMEOUT_SECONDS = 25;

Server::Server(ServerConfig config, ChannelRegistry &registry,
               ChannelSynchronizer &synchronizer, WSProtocolFactory &protocols)
        : config(std::move(config)), registry(registry), synchronizer(synchronizer),
          protocols(protocols) {
}

Server::~Server() {
    stop();
}

bool Server::start() {
    if (!synchronizer.sync()) {
        return false;
    }

    for (int i = 0; i < config.channelSelectors; ++i) {
        ChannelSelector *selector = new ChannelSelector(queue, protocols, registry);
        selector->Start();
        selectors.push_back(selector);
    }

    if (!listenerSocket.bind(config.port) || !listenerSocket.listen(config.connectionQueue)) {
        return false;
    }
    listenerSocket.setTimeout(listenerSocket.getSocket(), ACCEPT_TIMEOUT_SECONDS, 0);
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

    for (auto & selector : selectors) {
        delete selector;  // stops and joins
    }
    selectors.clear();

    registry.stopAll();
}

void Server::Setup() {
}

void Server::Execute() {
    Log("Listener: Started");
    while (!StopRequested()) {
        //Check for updated scripts and new channels.
        synchronizer.syncIfDue();

        //Call doBeat to tell LUA Scripts to call onBeat
        registry.beatAll();

        int incomingFD = listenerSocket.accept();
        if (incomingFD > 0) {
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
