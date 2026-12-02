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

FakeDirectory::~FakeDirectory() {
    for (size_t i = 0; i < routed.size(); ++i) {
        delete routed[i].second;
    }
}

bool FakeDirectory::route(const std::string &channel, Connection *connection) {
    if (!accept) {
        return false;
    }
    routed.push_back(std::make_pair(channel, connection));
    return true;
}
