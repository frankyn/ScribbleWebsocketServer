#ifndef CHANNEL_SYNCHRONIZER_HEADER
#define CHANNEL_SYNCHRONIZER_HEADER

#include <ctime>
#include "ChannelInterfaces.h"
#include "ChannelRegistry.h"

/*
    ChannelSynchronizer:
        Keeps the registry in step with the channel source: starts channels
        that are new and queues script updates for ones whose script changed.
*/
class ChannelSynchronizer {
public:
    ChannelSynchronizer(ChannelSource &source, ChannelFactory &factory,
                        ChannelRegistry &registry, int intervalSeconds);

    // Sync now. Returns false if the source could not be read.
    bool sync();

    // Sync if at least intervalSeconds have passed since the last sync.
    bool syncIfDue(time_t now);

private:
    ChannelSource &source;
    ChannelFactory &factory;
    ChannelRegistry &registry;
    int intervalSeconds;
    time_t lastSync;
};

#endif
