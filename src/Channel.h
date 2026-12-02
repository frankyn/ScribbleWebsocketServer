#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <sys/epoll.h>
#include "./common/ThreadClass.h"
#include "./scriptloader/ScriptEngine.h"
#include "ChannelInterfaces.h"
#include "Connection.h"

#ifndef CHANNEL_HEADER
#define CHANNEL_HEADER

namespace scribble {

/*

Channel:
	Holds many connections, reads their messages on its own thread and passes
	channel events to a script (init, onConnect, onMessage, onDisconnect,
	onBeat). The script can act on the channel through ChannelActions.

	The script engine is injected, so Channel does not depend on Lua.

Thread safety:
	addConnection() is called from selector threads, doBeat()/updateScript()
	from the listener thread, and message handling runs on the channel's own
	thread. All of them take stateLock, so the script and the connection map
	are used by one thread at a time.

	Sends never block while stateLock is held: what a socket cannot take is
	queued on the Connection and sent when epoll reports the socket writable.
	A client with more than Connection::maxPendingBytes queued is not
	reading and is disconnected.

Todo:
	Add in the ability to check to see if settings were updated for channel.
*/
class Channel : public ThreadClass, public ManagedChannel, public ChannelActions {
public:
    Channel(const ChannelRecord &record, std::unique_ptr<ScriptEngine> script,
            unsigned connectionLimit = 1000);

    ~Channel() override;

    // ManagedChannel
    std::string getName() override;

    std::string currentScript() override;
    void updateScript(const std::string &script) override;
    void addConnection(std::unique_ptr<Connection> connection) override;
    void doBeat() override;
    int usersConnected() override;
    bool isFull() override;
    bool start() override;
    void stop() override;

    // ChannelActions
    int broadcast(const std::string &fromID, const std::string &message) override;

    int sendTo(const std::string &connectionID, const std::string &message) override;
    void disconnect(const std::string &connectionID) override;

    // Channel information
    std::string getDBKey();

    int getID();

private:
    // Thread Polymorphism
    void Setup() override;

    void Execute() override;
    void readFrom(Connection *);
    void send(Connection *);
    void deliver(Connection &conn, const std::string &message, WSOpcode opcode = WSOpcode::Text);
    bool dispatchMessages(Connection *);
    void removeConnection(const std::string &connectionID);
    void processPendingRemovals();
    void rejectConnection(std::unique_ptr<Connection> connection);

    int channelID;
    std::string name;
    std::string channelDBKey;
    std::string scriptFile, scriptUpdate;
    // The last script that failed to load, so the same broken script is
    // not queued and retried on every sync.
    std::string failedScript;
    unsigned maxConnections;
    // A client whose unfinished message grows past this is disconnected.
    static constexpr size_t maxBufferedBytes = size_t{16} * 1024 * 1024;
    int eventFD;
    std::vector<epoll_event> eventsList;
    std::unique_ptr<ScriptEngine> logicModule;
    std::recursive_mutex stateLock;
    std::map<std::string, std::unique_ptr<Connection>> connections;
    // Disconnects requested by scripts or detected on read. Applied by the
    // channel thread after each batch of events, never mid-iteration.
    std::vector<std::string> pendingRemovals;
};

}  // namespace scribble

#endif
