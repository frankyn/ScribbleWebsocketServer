#ifndef CONNECTION_QUEUE_HEADER
#define CONNECTION_QUEUE_HEADER

#include <condition_variable>
#include <deque>
#include <mutex>

namespace scribble {

/*
    ConnectionQueue:
        Thread-safe hand-off of accepted socket descriptors from the listener
        thread to the channel selector threads. Locking and signalling are
        internal, so callers only push and pop.
*/
class ConnectionQueue {
public:
    // Add an accepted socket descriptor and wake one waiting consumer.
    void push(int desc);

    // Wait up to timeoutMs for a descriptor. Returns false on timeout so
    // consumers can check whether they have been asked to stop.
    bool pop(int &desc, int timeoutMs);

    size_t size();

private:
    std::mutex lock;
    std::condition_variable ready;
    std::deque<int> waiting;
};

}  // namespace scribble

#endif
