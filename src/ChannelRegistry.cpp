#include <utility>
#include "ChannelRegistry.h"
#include "Connection.h"

namespace scribble {

using Guard = std::lock_guard<std::mutex>;

ChannelRegistry::ChannelRegistry() = default;

ChannelRegistry::~ChannelRegistry() {
    stopAll();
}

bool ChannelRegistry::add(const std::string &key, std::unique_ptr<ManagedChannel> channel) {
    Guard guard(lock);
    return channels.emplace(key, std::move(channel)).second;
}

ManagedChannel *ChannelRegistry::find(const std::string &key) {
    Guard guard(lock);
    auto it = channels.find(key);
    return it == channels.end() ? nullptr : it->second.get();
}

bool ChannelRegistry::exists(const std::string &channel) {
    return find(channel) != nullptr;
}

bool ChannelRegistry::route(const std::string &channel, std::unique_ptr<Connection> &connection) {
    ManagedChannel *target = find(channel);
    if (!target) {
        return false;
    }
    target->addConnection(std::move(connection));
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
