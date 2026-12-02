#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <system_error>
#include <utility>
#include <unistd.h>
#include "Channel.h"

namespace scribble {

using StateGuard = std::lock_guard<std::recursive_mutex>;

namespace {
    // Text for the current errno, without C's strerror().
    std::string errnoMessage() {
        return std::generic_category().message(errno);
    }
}

Channel::Channel(const ChannelRecord &record, std::unique_ptr<ScriptEngine> script,
                 unsigned connectionLimit)
        : channelID(record.id),
          name(record.name),
          channelDBKey(record.channel),
          scriptFile(record.script),
          maxConnections(connectionLimit),
          eventsList(10),
          logicModule(std::move(script)) {
    // Created here rather than on the channel thread so connections can be
    // added as soon as the channel exists.
    eventFD = epoll_create1(0);
    if (eventFD == -1) {
        throw std::system_error(errno, std::generic_category(), "epoll_create1");
    }
}

Channel::~Channel() {
    // Not stop(): virtual dispatch does not apply in a destructor.
    RequestStop();
    Wait();

    for (auto &[id, connection] : connections) {
        connection->close();
    }
    connections.clear();
    ::close(eventFD);
}

bool Channel::start() {
    Log("Channel " + this->name + " is being setup");
    {
        StateGuard guard(stateLock);
        if (logicModule->loadText(this->scriptFile) != 0) {
            Log("Channel " + this->name + ": script failed to load; channel not started");
            return false;
        }
        logicModule->call("init");
    }
    return ThreadClass::Start();
}

void Channel::stop() {
    RequestStop();
    Wait();
}

int Channel::usersConnected() {
    StateGuard guard(stateLock);
    return static_cast<int>(connections.size());
}

bool Channel::isFull() {
    StateGuard guard(stateLock);
    return connections.size() >= maxConnections;
}

std::string Channel::currentScript() {
    StateGuard guard(stateLock);
    if (!scriptUpdate.empty()) {
        return scriptUpdate;
    }
    return failedScript.empty() ? scriptFile : failedScript;
}

void Channel::updateScript(const std::string &script) {
    StateGuard guard(stateLock);
    scriptUpdate = script;
}

void Channel::Setup() {
}

void Channel::Execute() {
    Log("Channel " + this->name + " ready...");
    while (!StopRequested()) {
        int eventsOccuring = epoll_wait(eventFD, eventsList.data(), static_cast<int>(eventsList.size()), 30);
        if (eventsOccuring == -1) {
            if (errno == EINTR) {
                continue;
            }
            Log("Channel " + this->name + " stopped: epoll_wait failed: " + errnoMessage());
            return;
        }
        // Removals requested from onBeat/onConnect are also applied here
        // when no file descriptor became ready.
        StateGuard guard(stateLock);
        for (size_t ce = 0; ce < static_cast<size_t>(eventsOccuring); ++ce) {
            auto *conn = static_cast<Connection *>(eventsList[ce].data.ptr);
            if ((eventsList[ce].events & EPOLLOUT) != 0) {
                send(conn);
            }
            if ((eventsList[ce].events & ~static_cast<uint32_t>(EPOLLOUT)) != 0) {
                readFrom(conn);
            }
        }
        processPendingRemovals();
    }
}

// Sends queued data now that the socket has room.
void Channel::send(Connection *conn) {
    if (!conn->flush()) {
        pendingRemovals.push_back(conn->getID());
    }
}

// Sends one message to one connection without blocking. A client that has
// gone, or is not reading, is queued for removal.
void Channel::deliver(Connection &conn, const std::string &message, WSOpcode opcode) {
    if (conn.sendMessage(message, opcode) < 0) {
        Log(getName() + ": client is gone or not reading, disconnecting");
        pendingRemovals.push_back(conn.getID());
    }
}

void Channel::readFrom(Connection *conn) {
    // Skip connections a script already asked to remove.
    if (std::find(pendingRemovals.begin(), pendingRemovals.end(),
                  conn->getID()) != pendingRemovals.end()) {
        return;
    }
    // Sockets are registered edge-triggered: epoll reports new data once,
    // so read until the socket would block or everything after this event
    // would wait for the client's next send.
    char buffer[4096];
    while (true) {
        int buffer_len = conn->recvNonBlocking(buffer, sizeof(buffer));
        if (buffer_len > 0) {
            // Add incoming data for Connection to its own personal buffer.
            conn->appendIncoming(std::string(buffer, static_cast<size_t>(buffer_len)));
            if (conn->bufferedBytes() > maxBufferedBytes) {
                // Deliver complete messages first: only a message still
                // arriving counts towards the limit.
                if (!dispatchMessages(conn)) {
                    return;
                }
                if (conn->bufferedBytes() > maxBufferedBytes) {
                    Log(getName() + ": message over the 16 MB limit, disconnecting user");
                    pendingRemovals.push_back(conn->getID());
                    return;
                }
            }
            continue;
        }
        if (buffer_len < 0 && errno == EINTR) {
            continue;
        }
        if (buffer_len < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        }
        // 0: orderly shutdown by the client; other errors: connection lost.
        Log("User disconnected");
        // Deliver anything that arrived first; a Close queues the removal.
        if (dispatchMessages(conn)) {
            pendingRemovals.push_back(conn->getID());
        }
        return;
    }
    dispatchMessages(conn);
}

// Passes complete text and binary messages to the script and answers
// control frames, whose payloads never reach the script. Returns false once
// the client has sent Close or broken the protocol: the connection is then
// queued for removal and nothing after that is read.
bool Channel::dispatchMessages(Connection *conn) {
    IncomingMessage message;
    while (conn->nextMessage(message)) {
        switch (message.opcode) {
        case WSOpcode::Text:
        case WSOpcode::Binary:
            if (!message.payload.empty()) {
                SLArg args;
                args.push_back(conn->getID());
                args.push_back(message.payload);
                logicModule->call("onMessage", args);
            }
            break;
        case WSOpcode::Ping:
            deliver(*conn, message.payload, WSOpcode::Pong);
            break;
        case WSOpcode::Close:
            // Echo the status code, as RFC 6455 section 5.5.1 requires, then
            // close; the removal runs onDisconnect.
            conn->sendMessage(message.payload.substr(0, 2), WSOpcode::Close);
            pendingRemovals.push_back(conn->getID());
            return false;
        default:
            // Pong: an answer to nothing we send.
            break;
        }
    }
    if (conn->protocolError()) {
        // Close with 1002 (protocol error), as RFC 6455 section 7.4.1 asks.
        Log(getName() + ": protocol error from client, disconnecting");
        conn->sendMessage(std::string("\x03\xea", 2), WSOpcode::Close);
        pendingRemovals.push_back(conn->getID());
        return false;
    }
    return true;
}

void Channel::doBeat() {
    StateGuard guard(stateLock);
    if (!scriptUpdate.empty()) {
        // Reloads run in the same Lua state, so globals the script keeps
        // (and init's work) carry over. A failed reload keeps the old script.
        std::string update = std::move(scriptUpdate);
        scriptUpdate.clear();
        if (logicModule->loadText(update) == 0) {
            scriptFile = std::move(update);
            failedScript.clear();
            Log("Channel " + this->name + ": reloaded script");
        } else {
            failedScript = std::move(update);
            Log("Channel " + this->name + ": new script failed to load; still running the old one");
        }
    }
    /*
      Giving LUA Module onBeat method will give it life more
      often without giving a user the commanding control.
    */
    logicModule->call("onBeat");
}

int Channel::broadcast(const std::string &fromID, const std::string &message) {
    StateGuard guard(stateLock);
    for (auto &[id, connection] : connections) {
        // encode message for every connection because the
        //   connection version could be different.
        if (id != fromID) {
            deliver(*connection, message);
        }
    }
    return 1;
}

int Channel::sendTo(const std::string &connectionID, const std::string &message) {
    StateGuard guard(stateLock);
    auto conn = connections.find(connectionID);
    if (conn != connections.end()) {
        deliver(*conn->second, message);
    }
    return 1;
}

void Channel::disconnect(const std::string &connectionID) {
    StateGuard guard(stateLock);
    pendingRemovals.push_back(connectionID);
}

void Channel::rejectConnection(std::unique_ptr<Connection> conn) {
    // The selector refuses full channels with 503 before upgrading; this
    // covers a channel that filled up after that check. Close with 1013
    // (Try Again Later) so the client knows why.
    conn->sendMessage(std::string("\x03\xf5", 2) + "channel is full", WSOpcode::Close);
    conn->close();
}

void Channel::addConnection(std::unique_ptr<Connection> conn) {
    StateGuard guard(stateLock);
    //Check to see if max connections has been reached.
    if (this->maxConnections <= connections.size()) {
        //If so then disconnect user.
        rejectConnection(std::move(conn));
        return;
    }
    // The map owns the connection; epoll keeps a non-owning pointer, so the
    // connection must be in the map before epoll can report it.
    const std::string id = conn->getID();
    Connection *watched = conn.get();
    // try_emplace leaves `conn` untouched when the ID is already taken.
    auto [entry, added] = connections.try_emplace(id, std::move(conn));
    if (!added) {
        Log(getName() + ": connection ID " + id + " already in use, disconnecting");
        conn->close();
        return;
    }
    epoll_event ev{};
    // EPOLLOUT (edge-triggered) reports when a full socket has room again,
    // so queued data can be sent.
    ev.events = EPOLLIN | EPOLLOUT | EPOLLET;
    ev.data.ptr = watched;
    if (epoll_ctl(eventFD, EPOLL_CTL_ADD, watched->getSocket(), &ev) == -1) {
        Log(getName() + ": unable to watch connection: " + errnoMessage());
        watched->close();
        connections.erase(entry);
        return;
    }
    SLArg args;
    args.push_back(id);
    logicModule->call("onConnect", args);
    Log(getName() + ": Connection has been added");
}

// Runs only on the channel thread, so a Connection pointer returned by
// epoll_wait cannot be freed by another thread before it is read.
void Channel::processPendingRemovals() {
    // Handlers called below may queue further removals.
    while (!pendingRemovals.empty()) {
        std::string id = pendingRemovals.back();
        pendingRemovals.pop_back();
        removeConnection(id);
    }
}

void Channel::removeConnection(const std::string &uid) {
    auto it = connections.find(uid);
    if (it == connections.end()) {
        return;
    }
    std::unique_ptr<Connection> conn = std::move(it->second);
    connections.erase(it);
    SLArg args;
    args.push_back(uid);
    logicModule->call("onDisconnect", args);

    epoll_ctl(eventFD, EPOLL_CTL_DEL, conn->getSocket(), nullptr);
    conn->close();
}

std::string Channel::getName() {
    return this->name;
}

int Channel::getID() {
    return this->channelID;
}

std::string Channel::getDBKey() {
    return this->channelDBKey;
}

}  // namespace scribble
