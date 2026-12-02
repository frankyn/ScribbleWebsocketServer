#ifndef CHANNEL_HEARTBEAT_HEADER
#define CHANNEL_HEARTBEAT_HEADER

#include <chrono>
#include "./common/ThreadClass.h"
#include "ChannelRegistry.h"
#include "ChannelSynchronizer.h"

namespace scribble {

/*
    ChannelHeartbeat:
        Runs on its own thread, so neither job holds up accept():
        - sends every channel a beat (onBeat) once per `beatInterval`;
        - syncs channels with their source when the synchronizer is due.
*/
class ChannelHeartbeat : public ThreadClass {
public:
    ChannelHeartbeat(ChannelRegistry &channelRegistry, ChannelSynchronizer &channelSynchronizer,
                     std::chrono::milliseconds beatInterval);

    ~ChannelHeartbeat() override;

private:
    void Setup() override;
    void Execute() override;

    ChannelRegistry &registry;
    ChannelSynchronizer &synchronizer;
    std::chrono::milliseconds interval;
};

}  // namespace scribble

#endif
