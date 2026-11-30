#ifndef CHANNEL_REGISTRY_HEADER
#define CHANNEL_REGISTRY_HEADER

#include <cstddef>
#include <map>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include "./common/EpollPoller.h"
#include "./common/ILogger.h"
#include "./mysql/IDatabase.h"
#include "./scriptloader/IScriptLoader.h"
#include "Channel.h"
#include "Connection.h"

class IChannelRouter {
public:
    IChannelRouter() = default;
    virtual ~IChannelRouter() = default;

    IChannelRouter(const IChannelRouter&) = delete;
    IChannelRouter& operator=(const IChannelRouter&) = delete;
    IChannelRouter(IChannelRouter&&) = delete;
    IChannelRouter& operator=(IChannelRouter&&) = delete;

    [[nodiscard]] virtual bool hasChannel(
        std::string_view channelKey) const = 0;
    virtual bool addConnectionToChannel(std::string_view channelKey,
                                        std::unique_ptr<Connection> conn) = 0;
};

class IChannelSyncTarget {
public:
    IChannelSyncTarget() = default;
    virtual ~IChannelSyncTarget() = default;

    IChannelSyncTarget(const IChannelSyncTarget&) = delete;
    IChannelSyncTarget& operator=(const IChannelSyncTarget&) = delete;
    IChannelSyncTarget(IChannelSyncTarget&&) = delete;
    IChannelSyncTarget& operator=(IChannelSyncTarget&&) = delete;

    virtual void syncChannels(const std::vector<ChannelRecord>& records) = 0;
};

class IChannelRegistry : public IChannelRouter, public IChannelSyncTarget {
public:
    IChannelRegistry() = default;
    ~IChannelRegistry() override = default;

    IChannelRegistry(const IChannelRegistry&) = delete;
    IChannelRegistry& operator=(const IChannelRegistry&) = delete;
    IChannelRegistry(IChannelRegistry&&) = delete;
    IChannelRegistry& operator=(IChannelRegistry&&) = delete;

    virtual void doBeat() = 0;
    [[nodiscard]] virtual std::size_t usersConnected() const = 0;
    [[nodiscard]] virtual std::string availableChannels() const = 0;
    virtual void stopAll() = 0;
};

class ChannelRegistry final : public IChannelRegistry {
public:
    ChannelRegistry(IScriptLoaderFactory& scriptFactory,
                    IEventPollerFactory& pollerFactory, ILogger& logger,
                    std::size_t maxConnectionsPerChannel = 1000);
    ~ChannelRegistry() override;

    ChannelRegistry(const ChannelRegistry&) = delete;
    ChannelRegistry& operator=(const ChannelRegistry&) = delete;
    ChannelRegistry(ChannelRegistry&&) = delete;
    ChannelRegistry& operator=(ChannelRegistry&&) = delete;

    [[nodiscard]] bool hasChannel(std::string_view channelKey) const override;
    bool addConnectionToChannel(std::string_view channelKey,
                                std::unique_ptr<Connection> conn) override;
    void syncChannels(const std::vector<ChannelRecord>& records) override;
    void doBeat() override;
    [[nodiscard]] std::size_t usersConnected() const override;
    [[nodiscard]] std::string availableChannels() const override;
    void stopAll() override;

private:
    IScriptLoaderFactory& scriptFactory_;
    IEventPollerFactory& pollerFactory_;
    ILogger& logger_;
    std::size_t maxConnectionsPerChannel_;

    mutable std::shared_mutex mutex_;
    std::map<std::string, std::unique_ptr<Channel>> channels_;
};

#endif
