#include "TCPListener.h"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>

namespace scribble {

TCPListener::TCPListener(ILogger& logger)
    : SocketClass(logger),
      wakeFd_(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {
    tcpSocket();
}

TCPListener::~TCPListener() {
    closeListener();
    if (wakeFd_ >= 0) {
        ::close(wakeFd_);
        wakeFd_ = -1;
    }
}

void TCPListener::resetPort() {
    const int yes = 1;
    if (::setsockopt(socketDesc, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) <
        0) {
        logger().print("Socket: Unable to reuse port");
    }
}

bool TCPListener::bind(std::uint16_t port) {
    if (socketDesc < 0) {
        return false;
    }
    if (!isBinded_) {
        resetPort();

        info = {};
        info.sin_family = AF_INET;
        info.sin_port = htons(port);
        info.sin_addr.s_addr = htonl(INADDR_ANY);

        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        if (::bind(socketDesc, reinterpret_cast<const sockaddr*>(&info),
                   sizeof(info)) < 0) {
            logger().print("Socket: Unable to bind port");
            return false;
        }

        sockaddr_in actualAddr{};
        socklen_t actualLen = sizeof(actualAddr);
        if (::getsockname(
                socketDesc,
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
                reinterpret_cast<sockaddr*>(&actualAddr), &actualLen) == 0) {
            portNumber_ = ntohs(actualAddr.sin_port);
        } else {
            portNumber_ = port;
        }

        isBinded_ = true;
    }
    return true;
}

bool TCPListener::listen(int queue) {
    if (socketDesc < 0 || !isBinded_) {
        return false;
    }
    if (!isListening_) {
        if (::listen(socketDesc, queue) < 0) {
            logger().print("Socket: Unable to listen on port");
            return false;
        }
        isListening_ = true;
    }
    return true;
}

std::unique_ptr<IClientSocket> TCPListener::accept(
    std::chrono::milliseconds timeout) {
    if (socketDesc < 0 || !isListening_) {
        return nullptr;
    }

    std::array<pollfd, 2> fds{};
    fds[0].fd = socketDesc;
    fds[0].events = POLLIN;

    nfds_t fdCount = 1;
    if (wakeFd_ >= 0) {
        fds[1].fd = wakeFd_;
        fds[1].events = POLLIN;
        fdCount = 2;
    }

    const int ready =
        ::poll(fds.data(), fdCount, static_cast<int>(timeout.count()));
    if (ready <= 0) {
        return nullptr;
    }

    if (fdCount == 2 && (fds[1].revents & POLLIN) != 0) {
        std::uint64_t counter = 0;
        const ssize_t drained = ::read(wakeFd_, &counter, sizeof(counter));
        static_cast<void>(drained);
        return nullptr;
    }

    if ((fds[0].revents & POLLIN) == 0) {
        return nullptr;
    }

    sockaddr_storage clientAddr{};
    socklen_t addrLen = sizeof(clientAddr);
    const int clientFd = ::accept4(
        socketDesc,
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        reinterpret_cast<sockaddr*>(&clientAddr), &addrLen, SOCK_CLOEXEC);
    if (clientFd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            logger().print("Socket: accept failed");
        }
        return nullptr;
    }

    return std::make_unique<TCPClient>(clientFd, logger());
}

std::uint16_t TCPListener::boundPort() const noexcept { return portNumber_; }

void TCPListener::wake() {
    if (wakeFd_ < 0) {
        return;
    }
    const std::uint64_t one = 1;
    const ssize_t written = ::write(wakeFd_, &one, sizeof(one));
    static_cast<void>(written);
}

void TCPListener::closeListener() {
    wake();
    close();
    isListening_ = false;
    isBinded_ = false;
}

}  // namespace scribble
