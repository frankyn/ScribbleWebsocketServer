#ifndef THREAD_HEADER
#define THREAD_HEADER

#include <pthread.h>
#include <atomic>
#include "Logger.h"

/*
    ThreadClass:
        Base class for objects that run their work on a dedicated thread.

        Subclasses implement Setup() and Execute(); owners call Start() once the
        object is fully constructed, RequestStop() to ask the loop to finish and
        Wait() to join it. Execute() loops should poll StopRequested().
*/
class ThreadClass {
public:
    ThreadClass();

    virtual ~ThreadClass();

    int Start(void *arg = NULL);

    void Wait();

    void RequestStop();

    bool StopRequested() const;

    bool IsRunning() const;

protected:
    virtual void Setup() = 0;

    virtual void Execute(void *) = 0;

private:
    static void *EntryPoint(void *);

    ThreadClass(const ThreadClass &);

    ThreadClass &operator=(const ThreadClass &);

    pthread_t threadID;
    pthread_attr_t threadAttributes;
    void *argument;
    bool started;
    std::atomic<bool> running;
    std::atomic<bool> stopRequested;
};

#endif
