#ifndef CHANNEL_INTERFACES_HEADER
#define CHANNEL_INTERFACES_HEADER

#include <memory>
#include <string>
#include <vector>

namespace scribble {

class Connection;

/*
    Abstractions shared by the channel components. Each consumer depends
    only on the interface it needs:

        ChannelSelector     -> ChannelDirectory (route a new connection)
        ChannelSynchronizer -> ChannelSource, ChannelFactory
        Lua bindings        -> ChannelActions
        ChannelRegistry     -> ManagedChannel
*/

// One row of the `apps` table: a channel and the script that drives it.
struct ChannelRecord {
    int id;
    std::string name;     // display name
    std::string channel;  // key clients connect with: ws://host:port/<channel>
    std::string script;   // Lua source
};

// Where channel definitions come from (the database, a file, a test).
class ChannelSource {
public:
    virtual ~ChannelSource() = default;

    // Fills `records`; returns false if the source could not be read.
    virtual bool loadAll(std::vector<ChannelRecord> &records) = 0;
};

// Operations a channel script may perform.
class ChannelActions {
public:
    virtual ~ChannelActions() = default;

    // Send to every connection except `fromID`.
    virtual int broadcast(const std::string &fromID, const std::string &message) = 0;

    virtual int sendTo(const std::string &connectionID, const std::string &message) = 0;
    virtual void disconnect(const std::string &connectionID) = 0;
};

// A running channel, as the registry and server see it.
class ManagedChannel {
public:
    virtual ~ManagedChannel() = default;
    virtual std::string getName() = 0;
    virtual std::string currentScript() = 0;

    // Queue a new script; it is loaded on the next beat.
    virtual void updateScript(const std::string &script) = 0;

    // Takes ownership of the connection.
    virtual void addConnection(std::unique_ptr<Connection> connection) = 0;

    virtual void doBeat() = 0;
    virtual int usersConnected() = 0;

    // Whether the channel is at its connection limit.
    virtual bool isFull() = 0;

    // Loads the script and starts the channel. Returns false, leaving the
    // channel stopped, if the script fails to load.
    virtual bool start() = 0;

    // Ask the channel to stop and wait for it.
    virtual void stop() = 0;
};

// Builds a channel from its record.
class ChannelFactory {
public:
    virtual ~ChannelFactory() = default;
    virtual std::unique_ptr<ManagedChannel> create(const ChannelRecord &record) = 0;
};

// Finds the channel a new connection asked for.
class ChannelDirectory {
public:
    virtual ~ChannelDirectory() = default;

    // Whether a channel with this key exists, so unknown channels can be
    // refused before the connection is upgraded.
    virtual bool exists(const std::string &channel) = 0;

    // Whether the channel can take another connection, so a full channel
    // can be refused before the connection is upgraded.
    virtual bool hasRoom(const std::string &channel) = 0;

    // Moves the connection into the channel and returns true, or returns
    // false and leaves `connection` with the caller if no such channel exists.
    virtual bool route(const std::string &channel, std::unique_ptr<Connection> &connection) = 0;
};

}  // namespace scribble

#endif
