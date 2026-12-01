#include "ConnectionsWaiting.h"

#include <utility>

namespace scribble {

ConnectionsWaiting::~ConnectionsWaiting() { shutdown(); }

bool ConnectionsWaiting::insert(std::unique_ptr<IClientSocket> socket) {
    if (!socket) {
        return false;
    }
    {
        const std::scoped_lock lock(mutex_);
        if (stopped_) {
            return false;
        }
        connectionsWaiting_.push_back(std::move(socket));
    }
    cv_.notify_one();
    return true;
}

std::optional<std::unique_ptr<IClientSocket>> ConnectionsWaiting::pop() {
    std::unique_lock lock(mutex_);
    cv_.wait(lock,
             [this]() { return stopped_ || !connectionsWaiting_.empty(); });

    if (connectionsWaiting_.empty()) {
        return std::nullopt;
    }

    auto socket = std::move(connectionsWaiting_.front());
    connectionsWaiting_.pop_front();
    return socket;
}

void ConnectionsWaiting::shutdown() {
    {
        const std::scoped_lock lock(mutex_);
        stopped_ = true;
    }
    cv_.notify_all();
}

}  // namespace scribble
