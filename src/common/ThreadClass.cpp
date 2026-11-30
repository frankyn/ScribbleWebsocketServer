#include "ThreadClass.h"
#include <system_error>
#include <utility>

namespace scribble {

bool ThreadClass::Start() {
    if (thread.joinable()) {
        return false;
    }
    try {
        thread = std::jthread([this](std::stop_token token) { Run(std::move(token)); });
    } catch (const std::system_error &e) {
        Log("Thread: unable to start thread: " + std::string(e.what()));
        return false;
    }
    return true;
}

void ThreadClass::Wait() {
    if (thread.joinable() && thread.get_id() != std::this_thread::get_id()) {
        thread.join();
    }
}

void ThreadClass::RequestStop() {
    thread.request_stop();
}

bool ThreadClass::StopRequested() const {
    return stopToken.stop_requested();
}

bool ThreadClass::IsRunning() const {
    return running;
}

void ThreadClass::Run(std::stop_token token) {
    // Stored by the worker thread itself, which is the only reader.
    stopToken = std::move(token);
    running = true;
    Setup();
    Execute();
    running = false;
}

}  // namespace scribble
