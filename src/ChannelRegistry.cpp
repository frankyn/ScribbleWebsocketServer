#include "ChannelRegistry.h"

namespace scribble {

using Guard = std::lock_guard<std::mutex>;

ChannelRegistry::ChannelRegistry() = default;

ChannelRegistry::~ChannelRegistry() {
    stopAll();
    for (auto & channel : channels) {
        delete channel.second;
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

bool ChannelRegistry::exists(const std::string &channel) {
    return find(channel) != nullptr;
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
    for (auto & channel : channels) {
        channel.second->doBeat();
    }
}

void ChannelRegistry::stopAll() {
    Guard guard(lock);
    for (auto & channel : channels) {
        channel.second->stop();
    }
}

int ChannelRegistry::usersConnected() {
    Guard guard(lock);
    int users = 0;
    for (auto & channel : channels) {
        users += channel.second->usersConnected();
    }
    return users;
}

std::string ChannelRegistry::names() {
    Guard guard(lock);
    std::string ret;
    for (auto & channel : channels) {
        ret += channel.second->getName() + "\n";
    }
    return ret;
}

size_t ChannelRegistry::size() {
    Guard guard(lock);
    return channels.size();
}

}  // namespace scribble
