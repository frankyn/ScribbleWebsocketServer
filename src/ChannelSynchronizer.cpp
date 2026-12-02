#include <exception>
#include "ChannelSynchronizer.h"
#include "./common/Logger.h"

namespace scribble {

ChannelSynchronizer::ChannelSynchronizer(ChannelSource &channelSource,
                                         ChannelFactory &channelFactory,
                                         ChannelRegistry &channelRegistry,
                                         std::chrono::seconds syncInterval)
        : source(channelSource), factory(channelFactory), registry(channelRegistry),
          interval(syncInterval) {
}

bool ChannelSynchronizer::syncIfDue(Clock::time_point now) {
    if (lastSync && now - *lastSync <= interval) {
        return true;
    }
    lastSync = now;
    return sync();
}

bool ChannelSynchronizer::sync() {
    if (!lastSync) {
        lastSync = Clock::now();
    }
    std::vector<ChannelRecord> records;
    if (!source.loadAll(records)) {
        Log("Listener: unable to load channels");
        return false;
    }
    for (const ChannelRecord &record : records) {
        ManagedChannel *existing = registry.find(record.channel);
        if (existing) {
            if (existing->currentScript() != record.script) {
                Log("Listener: Update was found for " + record.channel);
                existing->updateScript(record.script);
            }
            continue;
        }
        // A channel that cannot be created or started is skipped and tried
        // again on the next sync; it must not stop the others.
        std::unique_ptr<ManagedChannel> channel;
        try {
            channel = factory.create(record);
            if (!channel->start()) {
                Log("Listener: unable to start channel " + record.channel);
                continue;
            }
        } catch (const std::exception &e) {
            Log("Listener: unable to create channel " + record.channel + ": " + e.what());
            continue;
        }
        registry.add(record.channel, std::move(channel));
    }
    return true;
}

}  // namespace scribble
