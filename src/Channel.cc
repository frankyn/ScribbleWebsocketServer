#include "Channel.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <utility>
#include <vector>

namespace scribble {

namespace {

constexpr std::size_t kMaxReceiveBufferBytes = std::size_t{16} * 1024U * 1024U;

}  // namespace

Channel::Channel(int channelId, std::string dbKey, std::string channelName,
                 std::string script, std::unique_ptr<IScriptLoader> logicModule,
                 std::unique_ptr<IEventPoller> poller, ILogger& logger,
                 std::size_t maxConnections)
    : channelID_(channelId),
      name_(std::move(channelName)),
      channelDBKey_(std::move(dbKey)),
      maxConnections_(maxConnections),
      logicModule_(std::move(logicModule)),
      poller_(std::move(poller)),
      logger_(logger),
      scriptFile_(std::move(script)) {}

Channel::~Channel() { stop(); }

void Channel::start() {
    bool expected = false;
    if (!status_.compare_exchange_strong(expected, true)) {
        return;
    }
    worker_ = std::thread(&Channel::runLoop, this);
}

void Channel::stop() {
    status_.store(false);
    if (poller_) {
        poller_->wake();
    }
    if (worker_.joinable()) {
        worker_.join();
    }
}

void Channel::setStatus(int status) {
    if (status == 0) {
        status_.store(false);
        if (poller_) {
            poller_->wake();
        }
    }
}

std::size_t Channel::usersConnected() const noexcept {
    return connectedCount_.load(std::memory_order_relaxed);
}

std::string Channel::currentScript() const {
    const std::scoped_lock lock(scriptMutex_);
    if (scriptUpdate_) {
        return *scriptUpdate_;
    }
    return scriptFile_;
}

int Channel::updateScript(std::string script) {
    {
        const std::scoped_lock lock(scriptMutex_);
        scriptUpdate_ = std::move(script);
    }
    if (poller_) {
        poller_->wake();
    }
    return 1;
}

void Channel::doBeat() {
    beatRequested_.store(true);
    if (poller_) {
        poller_->wake();
    }
}

void Channel::addConnection(std::unique_ptr<Connection> conn) {
    if (!conn) {
        return;
    }
    {
        const std::scoped_lock lock(pendingConnMutex_);
        pendingConnections_.push_back(std::move(conn));
    }
    if (poller_) {
        poller_->wake();
    }
}

void Channel::removeConnection(std::string_view uid) {
    pendingDisconnects_.emplace(uid);
}

int Channel::broadcast(std::string_view uid, std::string_view buffer) {
    for (const auto& [connId, conn] : connections_) {
        if (connId == uid || pendingDisconnects_.contains(connId)) {
            continue;
        }
        const std::string msg = conn->encode(buffer);
        if (!conn->send(msg)) {
            pendingDisconnects_.insert(connId);
        }
    }
    return 1;
}

int Channel::sendTo(std::string_view uid, std::string_view buffer) {
    const std::string targetId(uid);
    if (pendingDisconnects_.contains(targetId)) {
        return 0;
    }
    const auto it = connections_.find(targetId);
    if (it != connections_.end()) {
        const std::string msg = it->second->encode(buffer);
        if (!it->second->send(msg)) {
            pendingDisconnects_.insert(targetId);
        }
    }
    return 1;
}

void Channel::logFromScript(std::string_view message) {
    logger_.print("Lua: " + std::string(message));
}

const std::string& Channel::getName() const noexcept { return name_; }

int Channel::getID() const noexcept { return channelID_; }

const std::string& Channel::getDBKey() const noexcept { return channelDBKey_; }

void Channel::limitReached(Connection& conn) {
    const std::string msg = conn.encode("User limit reached!");
    conn.send(msg);
    conn.close();
}

void Channel::runLoop() {
    logger_.print("Channel " + name_ + " is being setup");

    if (logicModule_) {
        logicModule_->bindHost(*this);
        std::string initialScript;
        {
            const std::scoped_lock lock(scriptMutex_);
            initialScript = scriptFile_;
        }
        if (!initialScript.empty()) {
            logicModule_->loadText(initialScript);
            logicModule_->call("init");
        }
    }

    logger_.print("Channel " + name_ + " ready...");

    while (status_.load()) {
        drainPendingConnections();
        applyPendingScriptUpdate();

        if (beatRequested_.exchange(false)) {
            if (logicModule_) {
                logicModule_->call("onBeat");
            }
            handleConnectionBuffers();
        }

        flushPendingDisconnects();

        if (!poller_) {
            break;
        }

        const auto events = poller_->wait(std::chrono::milliseconds(30));
        for (const auto& ev : events) {
            handleConnectionEvent(ev);
            flushPendingDisconnects();
        }

        handleConnectionBuffers();
        flushPendingDisconnects();
    }

    closeAllConnections();
}

void Channel::drainPendingConnections() {
    std::deque<std::unique_ptr<Connection>> incoming;
    {
        const std::scoped_lock lock(pendingConnMutex_);
        incoming.swap(pendingConnections_);
    }

    for (auto& conn : incoming) {
        if (!conn) {
            continue;
        }
        if (connections_.size() >= maxConnections_) {
            limitReached(*conn);
            continue;
        }

        Connection* rawPtr = conn.get();
        if (!poller_ || !poller_->add(rawPtr->getSocket(), rawPtr)) {
            conn->close();
            continue;
        }

        const std::string connId = rawPtr->getID();
        connections_.emplace(connId, std::move(conn));
        activeConnectionPtrs_.insert(rawPtr);
        connectedCount_.store(connections_.size(), std::memory_order_relaxed);

        if (logicModule_) {
            const SLArg args{connId};
            logicModule_->call("onConnect", args);
        }
        logger_.print(name_ + ": Connection has been added");
        flushPendingDisconnects();
    }
}

void Channel::applyPendingScriptUpdate() {
    std::optional<std::string> updated;
    {
        const std::scoped_lock lock(scriptMutex_);
        if (scriptUpdate_) {
            updated = std::move(scriptUpdate_);
            scriptUpdate_.reset();
            scriptFile_ = *updated;
        }
    }

    if (updated && logicModule_) {
        logicModule_->loadText(*updated);
        logger_.print("Channel: Reloaded script");
    }
}

void Channel::handleConnectionEvent(const PollEvent& event) {
    auto* conn = static_cast<Connection*>(event.ptr);
    if (conn == nullptr || !activeConnectionPtrs_.contains(conn)) {
        return;
    }

    const std::string connId = conn->getID();
    if (pendingDisconnects_.contains(connId)) {
        return;
    }

    if (event.error || (event.hangup && !event.readable)) {
        logger_.print("User disconnected");
        pendingDisconnects_.insert(connId);
        return;
    }

    if (event.readable) {
        std::array<char, 4096> buffer{};
        const ssize_t bytes = conn->recv(buffer);
        if (bytes == 0) {
            logger_.print("User disconnected");
            pendingDisconnects_.insert(connId);
            return;
        }
        if (bytes < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                logger_.print("User disconnected");
                pendingDisconnects_.insert(connId);
            }
            return;
        }

        const auto count = static_cast<std::size_t>(bytes);
        if (conn->getBuffer().size() + count > kMaxReceiveBufferBytes) {
            pendingDisconnects_.insert(connId);
            return;
        }

        conn->appendBuffer(std::string_view(buffer.data(), count));
        processConnectionBuffer(*conn);
    }
}

void Channel::processConnectionBuffer(Connection& conn) {
    const std::string connId = conn.getID();
    while (!pendingDisconnects_.contains(connId)) {
        const std::string& buf = conn.getBuffer();
        const std::size_t msgLength = conn.packetLength(buf);
        if (msgLength == 0 || !conn.packetComplete(buf)) {
            break;
        }

        const std::string rawFrame = buf.substr(0, msgLength);
        const WSOpcode opcode = conn.packetOpcode(rawFrame);
        const std::string decoded = conn.decode(rawFrame);
        conn.setBuffer(buf.substr(msgLength));

        if (opcode == WSOpcode::Close) {
            pendingDisconnects_.insert(connId);
            break;
        }
        if (opcode == WSOpcode::Ping) {
            const std::string pong = conn.encode(decoded, WSOpcode::Pong);
            if (!conn.send(pong)) {
                pendingDisconnects_.insert(connId);
                break;
            }
            continue;
        }
        if (opcode == WSOpcode::Pong) {
            continue;
        }

        if (!decoded.empty() && logicModule_) {
            const SLArg args{connId, decoded};
            logicModule_->call("onMessage", args);
        }
    }
}

void Channel::handleConnectionBuffers() {
    std::vector<std::string> ids;
    ids.reserve(connections_.size());
    for (const auto& [uid, _] : connections_) {
        ids.push_back(uid);
    }

    for (const auto& uid : ids) {
        if (pendingDisconnects_.contains(uid)) {
            continue;
        }
        const auto it = connections_.find(uid);
        if (it != connections_.end()) {
            processConnectionBuffer(*it->second);
        }
    }
}

void Channel::flushPendingDisconnects() {
    while (!pendingDisconnects_.empty()) {
        const std::vector<std::string> toRemove(pendingDisconnects_.begin(),
                                                pendingDisconnects_.end());
        pendingDisconnects_.clear();

        for (const auto& uid : toRemove) {
            const auto it = connections_.find(uid);
            if (it == connections_.end()) {
                continue;
            }

            auto conn = std::move(it->second);
            activeConnectionPtrs_.erase(conn.get());
            connections_.erase(it);
            connectedCount_.store(connections_.size(),
                                  std::memory_order_relaxed);

            if (logicModule_) {
                const SLArg args{uid};
                logicModule_->call("onDisconnect", args);
            }

            if (poller_) {
                poller_->remove(conn->getSocket());
            }
            conn->close();
        }
    }
}

void Channel::closeAllConnections() {
    for (auto& [_, conn] : connections_) {
        if (poller_) {
            poller_->remove(conn->getSocket());
        }
        conn->close();
    }
    connections_.clear();
    activeConnectionPtrs_.clear();
    pendingDisconnects_.clear();

    {
        const std::scoped_lock lock(pendingConnMutex_);
        for (auto& conn : pendingConnections_) {
            if (conn) {
                conn->close();
            }
        }
        pendingConnections_.clear();
    }
    connectedCount_.store(0, std::memory_order_relaxed);
}

}  // namespace scribble
