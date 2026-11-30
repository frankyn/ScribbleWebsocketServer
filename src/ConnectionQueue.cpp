#include <chrono>
#include "ConnectionQueue.h"

namespace scribble {

void ConnectionQueue::push(int desc) {
    {
        std::lock_guard<std::mutex> guard(lock);
        waiting.push_back(desc);
    }
    ready.notify_one();
}

bool ConnectionQueue::pop(int &desc, int timeoutMs) {
    std::unique_lock<std::mutex> guard(lock);
    if (!ready.wait_for(guard, std::chrono::milliseconds(timeoutMs),
                        [this] { return !waiting.empty(); })) {
        return false;
    }
    desc = waiting.front();
    waiting.pop_front();
    return true;
}

size_t ConnectionQueue::size() {
    std::lock_guard<std::mutex> guard(lock);
    return waiting.size();
}

}  // namespace scribble
