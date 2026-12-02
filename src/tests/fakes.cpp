#include "fakes.h"

#include <chrono>
#include <stdexcept>
#include <thread>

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

ManagedChannel *ThrowingChannelFactory::create(const ChannelRecord &) {
    throw std::runtime_error("no epoll for you");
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

void CountingThread::Execute() {
    while (!StopRequested()) {
        ++loops;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void RecordingScript::call(const std::string &function, const SLArg &args) {
    std::lock_guard<std::mutex> guard(lock);
    std::string line = function;
    for (const std::string &arg : args) {
        line += "|" + arg;
    }
    calls.push_back(line);
}

std::vector<std::string> RecordingScript::messages() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<std::string> out;
    for (const std::string &line : calls) {
        if (line.rfind("onMessage|", 0) == 0) {
            out.push_back(line.substr(line.find('|', 10) + 1));
        }
    }
    return out;
}
