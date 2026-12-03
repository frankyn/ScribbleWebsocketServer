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

bool ChannelRegistry::hasRoom(const std::string &channel) {
    ManagedChannel *target = find(channel);
    return target != nullptr && !target->isFull();
}

bool ChannelRegistry::route(const std::string &channel, std::unique_ptr<Connection> &connection) {
    ManagedChannel *target = find(channel);
    if (!target) {
        return false;
    }
    target->addConnection(std::move(connection));
    return true;
}

std::vector<ManagedChannel *> ChannelRegistry::snapshot() {
    Guard guard(lock);
    std::vector<ManagedChannel *> all;
    all.reserve(channels.size());
    for (auto &[key, channel] : channels) {
        all.push_back(channel.get());
    }
    return all;
}

// Without the registry lock: a busy channel must not stop the selectors
// from routing connections to the others.
void ChannelRegistry::beatAll() {
    for (ManagedChannel *channel : snapshot()) {
        channel->doBeat();
    }
}

void ChannelRegistry::stopAll() {
    Guard guard(lock);
    for (auto &[key, channel] : channels) {
        channel->stop();
    }
}

int ChannelRegistry::usersConnected() {
    int users = 0;
    for (ManagedChannel *channel : snapshot()) {
        users += channel->usersConnected();
    }
    return users;
}

std::string ChannelRegistry::names() {
    Guard guard(lock);
    std::string ret;
    for (auto &[key, channel] : channels) {
        ret += key + " (" + channel->getName() + ")\n";
    }
    return ret;
}

size_t ChannelRegistry::size() {
    Guard guard(lock);
    return channels.size();
}

}  // namespace scribble
