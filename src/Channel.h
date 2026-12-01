#ifndef CHANNEL_HEADER
#define CHANNEL_HEADER

#include <atomic>
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>

#include "./common/EpollPoller.h"
#include "./common/ILogger.h"
#include "./scriptloader/IScriptLoader.h"
#include "Connection.h"

namespace scribble {

/*
Channel:
    Holds many connections
    Loads in script logic via IScriptLoader which handles interaction between
    clients
*/
class Channel final : public IScriptHost {
public:
    Channel(int channelId, std::string dbKey, std::string channelName,
            std::string script, std::unique_ptr<IScriptLoader> logicModule,
            std::unique_ptr<IEventPoller> poller, ILogger& logger,
            std::size_t maxConnections = 1000);
    ~Channel() override;

    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    Channel(Channel&&) = delete;
    Channel& operator=(Channel&&) = delete;

    void start();
    void stop();
    void setStatus(int status);

    // Adding / removing clients
    void addConnection(std::unique_ptr<Connection> conn);
    void removeConnection(std::string_view uid) override;

    // Events
    void doBeat();

    // Writing methods (IScriptHost)
    int sendTo(std::string_view uid, std::string_view buffer) override;
    int broadcast(std::string_view uid, std::string_view buffer) override;
    void logFromScript(std::string_view message) override;

    // Channel Information
    [[nodiscard]] std::size_t usersConnected() const noexcept;
    [[nodiscard]] const std::string& getName() const noexcept;
    [[nodiscard]] const std::string& getDBKey() const noexcept;
    [[nodiscard]] int getID() const noexcept;

    // Script Module Interaction
    [[nodiscard]] std::string currentScript() const;
    int updateScript(std::string script);

private:
    static void limitReached(Connection& conn);

    void runLoop();
    void drainPendingConnections();
    void applyPendingScriptUpdate();
    void handleConnectionEvent(const PollEvent& event);
    void processConnectionBuffer(Connection& conn);
    void handleConnectionBuffers();
    void flushPendingDisconnects();
    void closeAllConnections();

    int channelID_;
    std::string name_;
    std::string channelDBKey_;
    std::size_t maxConnections_;

    std::unique_ptr<IScriptLoader> logicModule_;
    std::unique_ptr<IEventPoller> poller_;
    ILogger& logger_;

    mutable std::mutex scriptMutex_;
    std::string scriptFile_;
    std::optional<std::string> scriptUpdate_;

    std::mutex pendingConnMutex_;
    std::deque<std::unique_ptr<Connection>> pendingConnections_;

    std::map<std::string, std::unique_ptr<Connection>> connections_;
    std::unordered_set<const Connection*> activeConnectionPtrs_;
    std::unordered_set<std::string> pendingDisconnects_;

    std::atomic<bool> status_{false};
    std::atomic<bool> beatRequested_{false};
    std::atomic<std::size_t> connectedCount_{0};
    std::thread worker_;
};

}  // namespace scribble

#endif
