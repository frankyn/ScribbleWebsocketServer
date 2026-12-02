#include "fakes.h"

#include "../Connection.h"

FakeChannel::~FakeChannel() {
    for (size_t i = 0; i < connections.size(); ++i) {
        delete connections[i];
    }
}

ManagedChannel *FakeChannelFactory::create(const ChannelRecord &record) {
    FakeChannel *channel = new FakeChannel(record);
    created.push_back(channel);
    return channel;
}

bool FakeChannelSource::loadAll(std::vector<ChannelRecord> &out) {
    if (!available) {
        return false;
    }
    out = records;
    return true;
}

void FakeChannelSource::put(int id, const std::string &name, const std::string &channel,
                            const std::string &script) {
    ChannelRecord record = {id, name, channel, script};
    records.push_back(record);
}
