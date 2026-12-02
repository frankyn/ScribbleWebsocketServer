#include <algorithm>
#include <thread>
#include "ChannelHeartbeat.h"

namespace scribble {

// The longest the thread sleeps before checking whether it should stop.
static constexpr std::chrono::milliseconds STOP_CHECK{50};

ChannelHeartbeat::ChannelHeartbeat(ChannelRegistry &channelRegistry,
                                   ChannelSynchronizer &channelSynchronizer,
                                   std::chrono::milliseconds beatInterval)
        : registry(channelRegistry), synchronizer(channelSynchronizer), interval(beatInterval) {
}

ChannelHeartbeat::~ChannelHeartbeat() {
    RequestStop();
    Wait();
}

void ChannelHeartbeat::Setup() {
}

void ChannelHeartbeat::Execute() {
    using Clock = std::chrono::steady_clock;
    Clock::time_point nextBeat = Clock::now() + interval;
    while (!StopRequested()) {
        synchronizer.syncIfDue();
        Clock::time_point now = Clock::now();
        if (now >= nextBeat) {
            registry.beatAll();
            nextBeat += interval;
            if (nextBeat <= now) {
                // A beat took longer than the interval: skip the missed
                // beats rather than running them back to back.
                nextBeat = now + interval;
            }
        }
        std::this_thread::sleep_for(std::min<Clock::duration>(STOP_CHECK, nextBeat - Clock::now()));
    }
}

}  // namespace scribble
