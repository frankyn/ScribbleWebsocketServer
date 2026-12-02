/*
    Test doubles for the server core, used by unit_core.cpp. Each stands in
    for a collaborator through the interfaces in ChannelInterfaces.h and
    Logger.h and records what the code under test did with it.
*/
#ifndef FAKES_HEADER
#define FAKES_HEADER

#include <atomic>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../ChannelInterfaces.h"
#include "../common/Logger.h"
#include "../common/ThreadClass.h"
#include "../scriptloader/ScriptEngine.h"

namespace scribble {

class MemoryLogSink : public LogSink {
public:
    void write(const LogString &line) override { lines.push_back(line); }

    std::vector<LogString> lines;
};

class FakeChannel : public ManagedChannel {
public:
    explicit FakeChannel(ChannelRecord channelRecord)
            : record(std::move(channelRecord)) {}

    std::string getName() override { return record.name; }

    std::string currentScript() override { return pendingScript.empty() ? record.script : pendingScript; }

    void updateScript(const std::string &script) override { pendingScript = script; }

    void addConnection(std::unique_ptr<Connection> connection) override { connections.push_back(std::move(connection)); }

    void doBeat() override { ++beats; }

    int usersConnected() override { return static_cast<int>(connections.size()); }

    bool isFull() override { return full; }

    bool start() override {
        if (throwOnStart) {
            throw std::runtime_error("start failed");
        }
        started = true;
        return !failStart;
    }

    void stop() override { stopped = true; }

    ChannelRecord record;
    std::string pendingScript;
    std::vector<std::unique_ptr<Connection>> connections;
    bool started{false}, stopped{false}, full{false};
    // Set by FakeChannelFactory from its own flags.
    bool failStart{false}, throwOnStart{false};
    std::atomic<int> beats{0};  // beaten from the heartbeat thread
};

class FakeChannelFactory : public ChannelFactory {
public:
    std::unique_ptr<ManagedChannel> create(const ChannelRecord &record) override;

    std::vector<FakeChannel *> created;  // owned by the registry (if started)

    // Channels created from now on fail to start / throw from start().
    bool failStart{false}, throwOnStart{false};
};

// Fails every create(), like a channel whose resources can't be set up.
class ThrowingChannelFactory : public ChannelFactory {
public:
    std::unique_ptr<ManagedChannel> create(const ChannelRecord &) override;
};

class FakeChannelSource : public ChannelSource {
public:
    FakeChannelSource()  = default;

    bool loadAll(std::vector<ChannelRecord> &out) override;
    void put(int id, const std::string &name, const std::string &channel,
             const std::string &script);

    std::vector<ChannelRecord> records;
    bool available{true};
};

class FakeDirectory : public ChannelDirectory {
public:
    FakeDirectory()  = default;

    bool exists(const std::string &) override { return known; }
    bool hasRoom(const std::string &) override { return room; }
    bool route(const std::string &channel, std::unique_ptr<Connection> &connection) override;

    // Returned by exists(), which the selector asks before it upgrades a
    // connection. True by default, so every channel is known; a test sets it
    // to false to make the selector refuse the channel with a 404.
    bool known{true};

    // Returned by hasRoom(). True by default; a test sets it to false to
    // make the selector refuse a full channel with a 503.
    bool room{true};

    // Decides whether route() takes the connection. True by default; a test
    // sets it to false to act out a channel that was removed between the
    // exists() check and routing, so the selector must close the connection.
    bool accept{true};

    // Each (channel, connection) pair that route() accepted, in order.
    std::vector<std::pair<std::string, std::unique_ptr<Connection>>> routed;
};

// Counts Setup() calls and Execute() loop iterations.
class CountingThread : public ThreadClass {
public:
    CountingThread() : setups(0), loops(0) {}

    ~CountingThread() override { RequestStop(); Wait(); }

    std::atomic<int> setups, loops;

private:
    void Setup() override { ++setups; }

    void Execute() override;
};

// Records the events a Channel sends to its script. Called from the
// channel thread and read from the test thread, so it locks.
class RecordingScript : public ScriptEngine {
public:
    // Fails every load while `failLoads` is set.
    int loadText(const std::string &) override { return failLoads ? 1 : 0; }

    std::atomic<bool> failLoads{false};

    void call(const std::string &function) override { call(function, SLArg()); }

    void call(const std::string &function, const SLArg &args) override;

    // Number of calls to `function`.
    size_t count(const std::string &function);

    // Payloads of the onMessage calls, in order.
    std::vector<std::string> messages();

    // Connection IDs passed to onConnect, in order.
    std::vector<std::string> connected();

private:
    std::mutex lock;
    std::vector<std::string> calls;
};

}  // namespace scribble

#endif
