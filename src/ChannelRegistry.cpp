#include "ChannelRegistry.h"

#include <mutex>
#include <utility>

namespace scribble {

ChannelRegistry::ChannelRegistry(IScriptLoaderFactory& scriptFactory,
                                 IEventPollerFactory& pollerFactory,
                                 ILogger& logger,
                                 std::size_t maxConnectionsPerChannel)
    : scriptFactory_(scriptFactory),
      pollerFactory_(pollerFactory),
      logger_(logger),
      maxConnectionsPerChannel_(maxConnectionsPerChannel) {}

ChannelRegistry::~ChannelRegistry() { stopAll(); }

bool ChannelRegistry::hasChannel(std::string_view channelKey) const {
    const std::shared_lock lock(mutex_);
    return channels_.contains(std::string(channelKey));
}

bool ChannelRegistry::addConnectionToChannel(std::string_view channelKey,
                                             std::unique_ptr<Connection> conn) {
    if (!conn) {
        return false;
    }
    const std::shared_lock lock(mutex_);
    const auto it = channels_.find(std::string(channelKey));
    if (it == channels_.end()) {
        return false;
    }
    it->second->addConnection(std::move(conn));
    return true;
}

void ChannelRegistry::syncChannels(const std::vector<ChannelRecord>& records) {
    const std::unique_lock lock(mutex_);
    for (const auto& rec : records) {
        const auto it = channels_.find(rec.channel);
        if (it != channels_.end()) {
            if (it->second->currentScript() != rec.script) {
                logger_.print("Listener: Update was found for " + rec.channel);
                it->second->updateScript(rec.script);
            }
            continue;
        }

        auto channel = std::make_unique<Channel>(
            rec.id, rec.channel, rec.name, rec.script, scriptFactory_.create(),
            pollerFactory_.create(), logger_, maxConnectionsPerChannel_);
        channel->start();
        channels_.emplace(rec.channel, std::move(channel));
    }
}

void ChannelRegistry::doBeat() {
    const std::shared_lock lock(mutex_);
    for (const auto& [_, channel] : channels_) {
        channel->doBeat();
    }
}

std::size_t ChannelRegistry::usersConnected() const {
    const std::shared_lock lock(mutex_);
    std::size_t users = 0;
    for (const auto& [_, channel] : channels_) {
        users += channel->usersConnected();
    }
    return users;
}

std::string ChannelRegistry::availableChannels() const {
    const std::shared_lock lock(mutex_);
    std::string ret;
    for (const auto& [_, channel] : channels_) {
        ret += channel->getName() + "\n";
    }
    return ret;
}

void ChannelRegistry::stopAll() {
    std::map<std::string, std::unique_ptr<Channel>> toStop;
    {
        const std::unique_lock lock(mutex_);
        toStop.swap(channels_);
    }
    for (auto& [_, channel] : toStop) {
        channel->stop();
    }
}

}  // namespace scribble
