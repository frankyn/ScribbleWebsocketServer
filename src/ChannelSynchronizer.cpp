#include "ChannelSynchronizer.h"
#include "./common/Logger.h"

ChannelSynchronizer::ChannelSynchronizer(ChannelSource &source,
                                         ChannelFactory &factory,
                                         ChannelRegistry &registry,
                                         int intervalSeconds)
        : source(source), factory(factory), registry(registry),
          intervalSeconds(intervalSeconds), lastSync(0) {
}

bool ChannelSynchronizer::syncIfDue(time_t now) {
    if (lastSync != 0 && difftime(now, lastSync) <= intervalSeconds) {
        return true;
    }
    lastSync = now;
    return sync();
}

bool ChannelSynchronizer::sync() {
    if (lastSync == 0) {
        lastSync = time(NULL);
    }

    std::vector<ChannelRecord> records;
    if (!source.loadAll(records)) {
        Log("Listener: unable to load channels");
        return false;
    }

    for (size_t i = 0; i < records.size(); ++i) {
        const ChannelRecord &record = records[i];
        ManagedChannel *existing = registry.find(record.channel);

        if (existing) {
            if (existing->currentScript() != record.script) {
                Log("Listener: Update was found for " + record.channel);
                existing->updateScript(record.script);
            }
            continue;
        }

        ManagedChannel *channel = factory.create(record);
        channel->start();
        registry.add(record.channel, channel);
    }
    return true;
}
