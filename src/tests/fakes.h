/*
    Test doubles for the server core, used by unit_core.cpp. Each stands in
    for a collaborator through the interfaces in ChannelInterfaces.h and
    Logger.h and records what the code under test did with it.
*/
#ifndef FAKES_HEADER
#define FAKES_HEADER

#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../ChannelInterfaces.h"
#include "../common/Logger.h"
#include "../common/ThreadClass.h"
#include "../scriptloader/ScriptEngine.h"

class MemoryLogSink : public LogSink {
public:
    void write(const LogString &line) { lines.push_back(line); }

    std::vector<LogString> lines;
};

class FakeChannel : public ManagedChannel {
public:
    explicit FakeChannel(const ChannelRecord &record)
            : record(record), started(false), stopped(false), beats(0) {}

    ~FakeChannel();
    std::string getName() { return record.name; }

    std::string currentScript() { return pendingScript.empty() ? record.script : pendingScript; }

    void updateScript(const std::string &script) { pendingScript = script; }

    void addConnection(Connection *connection) { connections.push_back(connection); }

    void doBeat() { ++beats; }

    int usersConnected() { return connections.size(); }

    void start() { started = true; }

    void stop() { stopped = true; }

    ChannelRecord record;
    std::string pendingScript;
    std::vector<Connection *> connections;
    bool started, stopped;
    int beats;
};

class FakeChannelFactory : public ChannelFactory {
public:
    ManagedChannel *create(const ChannelRecord &record);

    std::vector<FakeChannel *> created;  // owned by the registry
};

// Fails every create(), like a channel whose resources can't be set up.
class ThrowingChannelFactory : public ChannelFactory {
public:
    ManagedChannel *create(const ChannelRecord &);
};

class FakeChannelSource : public ChannelSource {
public:
    FakeChannelSource() : available(true) {}

    bool loadAll(std::vector<ChannelRecord> &out);
    void put(int id, const std::string &name, const std::string &channel,
             const std::string &script);

    std::vector<ChannelRecord> records;
    bool available;
};

class FakeDirectory : public ChannelDirectory {
public:
    FakeDirectory() : accept(true) {}

    ~FakeDirectory();
    bool route(const std::string &channel, Connection *connection);

    // route() result: true hands the connection over and records it in
    // `routed`; tests set it false to act as a directory with no such channel.
    bool accept;
    std::vector<std::pair<std::string, Connection *> > routed;
};

// Counts Setup() calls and Execute() loop iterations.
class CountingThread : public ThreadClass {
public:
    CountingThread() : setups(0), loops(0) {}

    ~CountingThread() { RequestStop(); Wait(); }

    std::atomic<int> setups, loops;

private:
    void Setup() { ++setups; }

    void Execute();
};

// Records the events a Channel sends to its script. Called from the
// channel thread and read from the test thread, so it locks.
class RecordingScript : public ScriptEngine {
public:
    int loadText(const std::string &) override { return 0; }

    void call(const std::string &function) override { call(function, SLArg()); }

    void call(const std::string &function, const SLArg &args) override;

    // Payloads of the onMessage calls, in order.
    std::vector<std::string> messages();

private:
    std::mutex lock;
    std::vector<std::string> calls;
};

#endif
