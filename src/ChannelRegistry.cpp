#include "ChannelRegistry.h"

typedef std::lock_guard<std::mutex> Guard;

ChannelRegistry::ChannelRegistry() {
}

ChannelRegistry::~ChannelRegistry() {
    stopAll();
    for (ChannelMap::iterator it = channels.begin(); it != channels.end(); ++it) {
        delete it->second;
    }
    channels.clear();
}

bool ChannelRegistry::add(const std::string &key, ManagedChannel *channel) {
    Guard guard(lock);
    if (channels.find(key) != channels.end()) {
        delete channel;
        return false;
    }
    channels[key] = channel;
    return true;
}

ManagedChannel *ChannelRegistry::find(const std::string &key) {
    Guard guard(lock);
    ChannelMap::iterator it = channels.find(key);
    return it == channels.end() ? NULL : it->second;
}

bool ChannelRegistry::route(const std::string &channel, Connection *connection) {
    ManagedChannel *target = find(channel);
    if (!target) {
        return false;
    }
    target->addConnection(connection);
    return true;
}

void ChannelRegistry::beatAll() {
    Guard guard(lock);
    for (ChannelMap::iterator it = channels.begin(); it != channels.end(); ++it) {
        it->second->doBeat();
    }
}

void ChannelRegistry::stopAll() {
    Guard guard(lock);
    for (ChannelMap::iterator it = channels.begin(); it != channels.end(); ++it) {
        it->second->stop();
    }
}

int ChannelRegistry::usersConnected() {
    Guard guard(lock);
    int users = 0;
    for (ChannelMap::iterator it = channels.begin(); it != channels.end(); ++it) {
        users += it->second->usersConnected();
    }
    return users;
}

std::string ChannelRegistry::names() {
    Guard guard(lock);
    std::string ret;
    for (ChannelMap::iterator it = channels.begin(); it != channels.end(); ++it) {
        ret += it->second->getName() + "\n";
    }
    return ret;
}

size_t ChannelRegistry::size() {
    Guard guard(lock);
    return channels.size();
}
