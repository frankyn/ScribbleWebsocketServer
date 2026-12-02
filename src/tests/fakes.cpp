#include "fakes.h"

#include <chrono>
#include <stdexcept>
#include <thread>

#include "../Connection.h"

namespace scribble {

std::unique_ptr<ManagedChannel> FakeChannelFactory::create(const ChannelRecord &record) {
    auto channel = std::make_unique<FakeChannel>(record);
    channel->failStart = failStart;
    channel->throwOnStart = throwOnStart;
    created.push_back(channel.get());
    return channel;
}

std::unique_ptr<ManagedChannel> ThrowingChannelFactory::create(const ChannelRecord &) {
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

bool FakeDirectory::route(const std::string &channel, std::unique_ptr<Connection> &connection) {
    if (!accept) {
        return false;
    }
    routed.emplace_back(channel, std::move(connection));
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

size_t RecordingScript::count(const std::string &function) {
    std::lock_guard<std::mutex> guard(lock);
    size_t n = 0;
    for (const std::string &line : calls) {
        if (line == function || line.starts_with(function + "|")) {
            ++n;
        }
    }
    return n;
}

std::vector<std::string> RecordingScript::connected() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<std::string> out;
    for (const std::string &line : calls) {
        if (line.starts_with("onConnect|")) {
            out.push_back(line.substr(10));
        }
    }
    return out;
}

std::vector<std::string> RecordingScript::messages() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<std::string> out;
    for (const std::string &line : calls) {
        if (line.starts_with("onMessage|")) {
            out.push_back(line.substr(line.find('|', 10) + 1));
        }
    }
    return out;
}

}  // namespace scribble
