#ifndef CONNECTIONS_WAITING_HEADER
#define CONNECTIONS_WAITING_HEADER

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>

#include "./common/TCPClient.h"

namespace scribble {

class ConnectionsWaiting {
public:
    ConnectionsWaiting() = default;
    ~ConnectionsWaiting();

    ConnectionsWaiting(const ConnectionsWaiting&) = delete;
    ConnectionsWaiting& operator=(const ConnectionsWaiting&) = delete;
    ConnectionsWaiting(ConnectionsWaiting&&) = delete;
    ConnectionsWaiting& operator=(ConnectionsWaiting&&) = delete;

    bool insert(std::unique_ptr<IClientSocket> socket);
    [[nodiscard]] std::optional<std::unique_ptr<IClientSocket>> pop();
    void shutdown();

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::unique_ptr<IClientSocket>> connectionsWaiting_;
    bool stopped_ = false;
};

}  // namespace scribble

#endif
