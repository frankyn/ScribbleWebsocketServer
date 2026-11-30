#include "ChannelSynchronizer.h"

ChannelSynchronizer::ChannelSynchronizer(IChannelRepository& repository,
                                         IChannelSyncTarget& target,
                                         std::chrono::milliseconds interval,
                                         ILogger& logger)
    : repository_(repository),
      target_(target),
      interval_(interval),
      logger_(logger) {}

bool ChannelSynchronizer::syncNow() {
    lastSync_ = std::chrono::steady_clock::now();
    hasSynced_ = true;

    const auto records = repository_.fetchChannels();
    if (!records) {
        logger_.print("ChannelSynchronizer: failed to fetch channels");
        return false;
    }

    target_.syncChannels(*records);
    return true;
}

bool ChannelSynchronizer::syncIfDue() {
    const auto now = std::chrono::steady_clock::now();
    if (!hasSynced_ || now - lastSync_ >= interval_) {
        return syncNow();
    }
    return false;
}
