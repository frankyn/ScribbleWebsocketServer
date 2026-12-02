#include "EpollPoller.h"

#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>

namespace scribble {

EpollPoller::EpollPoller(ILogger& logger, std::size_t maxEvents)
    : logger_(logger),
      epollFd_(::epoll_create1(EPOLL_CLOEXEC)),
      wakeFd_(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)),
      maxEvents_(maxEvents > 0 ? maxEvents : 64) {
    if (epollFd_ < 0) {
        logger_.print("EpollPoller: epoll_create1 failed");
        return;
    }
    if (wakeFd_ >= 0) {
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.ptr = &wakeFd_;
        if (::epoll_ctl(epollFd_, EPOLL_CTL_ADD, wakeFd_, &ev) < 0) {
            logger_.print("EpollPoller: failed to register wakeFd");
        }
    }
}

EpollPoller::~EpollPoller() {
    if (wakeFd_ >= 0) {
        ::close(wakeFd_);
        wakeFd_ = -1;
    }
    if (epollFd_ >= 0) {
        ::close(epollFd_);
        epollFd_ = -1;
    }
}

bool EpollPoller::add(int fd, void* ptr) {
    if (epollFd_ < 0 || fd < 0) {
        return false;
    }
    epoll_event ev{};
    ev.events = EPOLLIN | EPOLLRDHUP;
    ev.data.ptr = ptr;
    if (::epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd, &ev) < 0) {
        logger_.print("EpollPoller: epoll_ctl ADD failed");
        return false;
    }
    return true;
}

bool EpollPoller::remove(int fd) {
    if (epollFd_ < 0 || fd < 0) {
        return false;
    }
    if (::epoll_ctl(epollFd_, EPOLL_CTL_DEL, fd, nullptr) < 0) {
        if (errno != ENOENT && errno != EBADF) {
            logger_.print("EpollPoller: epoll_ctl DEL failed");
        }
        return false;
    }
    return true;
}

std::vector<PollEvent> EpollPoller::wait(std::chrono::milliseconds timeout) {
    std::vector<PollEvent> events;
    if (epollFd_ < 0) {
        return events;
    }

    std::vector<epoll_event> raw(maxEvents_);
    int count = 0;
    while (true) {
        count = ::epoll_wait(epollFd_, raw.data(), static_cast<int>(raw.size()),
                             static_cast<int>(timeout.count()));
        if (count >= 0 || errno != EINTR) {
            break;
        }
    }

    if (count <= 0) {
        return events;
    }

    events.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const auto& ev = raw[static_cast<std::size_t>(i)];
        if (ev.data.ptr == &wakeFd_) {
            std::uint64_t counter = 0;
            const ssize_t drained = ::read(wakeFd_, &counter, sizeof(counter));
            static_cast<void>(drained);
            continue;
        }

        PollEvent result;
        result.ptr = ev.data.ptr;
        result.readable = (ev.events & EPOLLIN) != 0;
        result.hangup = (ev.events & (EPOLLHUP | EPOLLRDHUP)) != 0;
        result.error = (ev.events & EPOLLERR) != 0;
        events.push_back(result);
    }

    return events;
}

void EpollPoller::wake() {
    if (wakeFd_ < 0) {
        return;
    }
    const std::uint64_t one = 1;
    const ssize_t written = ::write(wakeFd_, &one, sizeof(one));
    static_cast<void>(written);
}

EpollPollerFactory::EpollPollerFactory(ILogger& logger) : logger_(logger) {}

std::unique_ptr<IEventPoller> EpollPollerFactory::create() {
    return std::make_unique<EpollPoller>(logger_);
}

}  // namespace scribble
