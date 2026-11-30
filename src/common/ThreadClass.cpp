#include "ThreadClass.h"
#include <cstring>

ThreadClass::ThreadClass()
        : argument(NULL), started(false), running(false), stopRequested(false) {
    pthread_attr_init(&threadAttributes);
    pthread_attr_setdetachstate(&threadAttributes, PTHREAD_CREATE_JOINABLE);
}

ThreadClass::~ThreadClass() {
    pthread_attr_destroy(&threadAttributes);
}

int ThreadClass::Start(void *arg) {
    if (started) {
        return 0;
    }
    argument = arg;
    stopRequested = false;
    int err = pthread_create(&threadID, &threadAttributes, EntryPoint, (void *) this);
    if (err != 0) {
        Log("Thread: unable to start thread: " + std::string(strerror(err)));
        return 0;
    }
    started = true;
    return 1;
}

void ThreadClass::Wait() {
    if (started) {
        pthread_join(threadID, 0);
        started = false;
    }
}

void ThreadClass::RequestStop() {
    stopRequested = true;
}

bool ThreadClass::StopRequested() const {
    return stopRequested;
}

bool ThreadClass::IsRunning() const {
    return running;
}

void *ThreadClass::EntryPoint(void *threadObject) {
    ThreadClass *self = (ThreadClass *) threadObject;
    self->running = true;
    self->Setup();
    self->Execute(self->argument);
    self->running = false;
    return NULL;
}
