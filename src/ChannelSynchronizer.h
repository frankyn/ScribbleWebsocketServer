#ifndef CHANNEL_SYNCHRONIZER_HEADER
#define CHANNEL_SYNCHRONIZER_HEADER

#include <chrono>
#include <optional>
#include "ChannelInterfaces.h"
#include "ChannelRegistry.h"

namespace scribble {

/*
    ChannelSynchronizer:
        Keeps the registry in step with the channel source: starts channels
        that are new and queues script updates for ones whose script changed.
*/
class ChannelSynchronizer {
public:
    using Clock = std::chrono::steady_clock;

    ChannelSynchronizer(ChannelSource &channelSource, ChannelFactory &channelFactory,
                        ChannelRegistry &channelRegistry, std::chrono::seconds syncInterval);

    // Sync now. Returns false if the source could not be read.
    bool sync();

    // Sync if more than `interval` has passed since the last sync.
    bool syncIfDue(Clock::time_point now = Clock::now());

private:
    ChannelSource &source;
    ChannelFactory &factory;
    ChannelRegistry &registry;
    std::chrono::seconds interval;
    std::optional<Clock::time_point> lastSync;
};

}  // namespace scribble

#endif
