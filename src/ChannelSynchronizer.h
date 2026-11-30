#ifndef CHANNEL_SYNCHRONIZER_HEADER
#define CHANNEL_SYNCHRONIZER_HEADER

#include <chrono>

#include "./common/ILogger.h"
#include "./mysql/IDatabase.h"
#include "ChannelRegistry.h"

class IChannelSynchronizer {
public:
    IChannelSynchronizer() = default;
    virtual ~IChannelSynchronizer() = default;

    IChannelSynchronizer(const IChannelSynchronizer&) = delete;
    IChannelSynchronizer& operator=(const IChannelSynchronizer&) = delete;
    IChannelSynchronizer(IChannelSynchronizer&&) = delete;
    IChannelSynchronizer& operator=(IChannelSynchronizer&&) = delete;

    virtual bool syncNow() = 0;
    virtual bool syncIfDue() = 0;
};

class ChannelSynchronizer final : public IChannelSynchronizer {
public:
    ChannelSynchronizer(IChannelRepository& repository,
                        IChannelSyncTarget& target,
                        std::chrono::milliseconds interval, ILogger& logger);
    ~ChannelSynchronizer() override = default;

    ChannelSynchronizer(const ChannelSynchronizer&) = delete;
    ChannelSynchronizer& operator=(const ChannelSynchronizer&) = delete;
    ChannelSynchronizer(ChannelSynchronizer&&) = delete;
    ChannelSynchronizer& operator=(ChannelSynchronizer&&) = delete;

    bool syncNow() override;
    bool syncIfDue() override;

private:
    IChannelRepository& repository_;
    IChannelSyncTarget& target_;
    std::chrono::milliseconds interval_;
    ILogger& logger_;
    std::chrono::steady_clock::time_point lastSync_;
    bool hasSynced_ = false;
};

#endif
