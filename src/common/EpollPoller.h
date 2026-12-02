#ifndef EPOLL_POLLER_HEADER
#define EPOLL_POLLER_HEADER

#include <chrono>
#include <cstddef>
#include <memory>
#include <vector>

#include "ILogger.h"

namespace scribble {

struct PollEvent {
    void* ptr = nullptr;
    bool readable = false;
    bool hangup = false;
    bool error = false;
};

class IEventPoller {
public:
    IEventPoller() = default;
    virtual ~IEventPoller() = default;

    IEventPoller(const IEventPoller&) = delete;
    IEventPoller& operator=(const IEventPoller&) = delete;
    IEventPoller(IEventPoller&&) = delete;
    IEventPoller& operator=(IEventPoller&&) = delete;

    virtual bool add(int fd, void* ptr) = 0;
    virtual bool remove(int fd) = 0;
    [[nodiscard]] virtual std::vector<PollEvent> wait(
        std::chrono::milliseconds timeout) = 0;
    virtual void wake() = 0;
};

class IEventPollerFactory {
public:
    IEventPollerFactory() = default;
    virtual ~IEventPollerFactory() = default;

    IEventPollerFactory(const IEventPollerFactory&) = delete;
    IEventPollerFactory& operator=(const IEventPollerFactory&) = delete;
    IEventPollerFactory(IEventPollerFactory&&) = delete;
    IEventPollerFactory& operator=(IEventPollerFactory&&) = delete;

    [[nodiscard]] virtual std::unique_ptr<IEventPoller> create() = 0;
};

class EpollPoller final : public IEventPoller {
public:
    explicit EpollPoller(ILogger& logger, std::size_t maxEvents = 64);
    ~EpollPoller() override;

    EpollPoller(const EpollPoller&) = delete;
    EpollPoller& operator=(const EpollPoller&) = delete;
    EpollPoller(EpollPoller&&) = delete;
    EpollPoller& operator=(EpollPoller&&) = delete;

    bool add(int fd, void* ptr) override;
    bool remove(int fd) override;
    [[nodiscard]] std::vector<PollEvent> wait(
        std::chrono::milliseconds timeout) override;
    void wake() override;

private:
    ILogger& logger_;
    int epollFd_ = -1;
    int wakeFd_ = -1;
    std::size_t maxEvents_;
};

class EpollPollerFactory final : public IEventPollerFactory {
public:
    explicit EpollPollerFactory(ILogger& logger);

    [[nodiscard]] std::unique_ptr<IEventPoller> create() override;

private:
    ILogger& logger_;
};

}  // namespace scribble

#endif
