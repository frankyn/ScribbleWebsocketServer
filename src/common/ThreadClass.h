#ifndef THREAD_HEADER
#define THREAD_HEADER

#include <atomic>
#include <stop_token>
#include <thread>
#include "Logger.h"

namespace scribble {

/*
    ThreadClass:
        Base class for objects that run their work on a dedicated
        std::jthread (C++20).

        Subclasses implement Setup() and Execute(); owners call Start() once the
        object is fully constructed, RequestStop() to ask the loop to finish and
        Wait() to join it. Execute() loops should poll StopRequested(), which
        reads the jthread's std::stop_token.

        Subclass destructors must call Wait() (or stop the thread another way)
        before their members are destroyed. The jthread member also requests
        stop and joins when ThreadClass is destroyed, so a running thread is
        never leaked.
*/
class ThreadClass {
public:
    ThreadClass() = default;
    virtual ~ThreadClass() = default;
    ThreadClass(const ThreadClass &) = delete;
    ThreadClass &operator=(const ThreadClass &) = delete;

    // Starts the thread. Returns false if it is already started or could not
    // be created.
    bool Start();

    void Wait();
    void RequestStop();
    bool IsRunning() const;

protected:
    // For the worker thread (Setup/Execute) only.
    bool StopRequested() const;

    virtual void Setup() = 0;
    virtual void Execute() = 0;

private:
    void Run(std::stop_token token);

    std::jthread thread;
    std::stop_token stopToken;
    std::atomic<bool> running{false};
};

}  // namespace scribble

#endif
