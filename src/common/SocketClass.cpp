#include "SocketClass.h"

#include <fcntl.h>
#include <sys/time.h>
#include <unistd.h>

namespace scribble {

SocketClass::SocketClass(ILogger& logger) : logger_(logger) {}

SocketClass::SocketClass(int desc, ILogger& logger)
    : socketDesc(desc), logger_(logger) {}

SocketClass::~SocketClass() { close(); }

int SocketClass::close() {
    if (socketDesc >= 0) {
        const int result = ::close(socketDesc);
        socketDesc = -1;
        return result;
    }
    return 0;
}

int SocketClass::tcpSocket() { return newSocket(AF_INET, SOCK_STREAM, 0); }

int SocketClass::tcpSocket(int socketFamily, int protocol) {
    return newSocket(socketFamily, SOCK_STREAM, protocol);
}

int SocketClass::newSocket(int socketFamily, int socketType, int protocol) {
    close();
    socketDesc = ::socket(socketFamily, socketType | SOCK_CLOEXEC, protocol);
    if (socketDesc < 0) {
        logger_.print("Socket: Unable to create a new socket");
        return -1;
    }
    return socketDesc;
}

void SocketClass::setSocketDesc(int desc) noexcept {
    close();
    socketDesc = desc;
}

bool SocketClass::setNonBlocking(bool enabled) {
    if (socketDesc < 0) {
        return false;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    const int flags = ::fcntl(socketDesc, F_GETFL, 0);
    if (flags < 0) {
        logger_.print("Socket: Unable to read socket flags");
        return false;
    }
    const int updated = enabled ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    if (::fcntl(socketDesc, F_SETFL, updated) < 0) {
        logger_.print("Socket: Unable to set non-blocking");
        return false;
    }
    return true;
}

bool SocketClass::setTimeout(std::chrono::milliseconds timeout) {
    if (socketDesc < 0) {
        return false;
    }

    const auto sec = std::chrono::duration_cast<std::chrono::seconds>(timeout);
    const auto usec =
        std::chrono::duration_cast<std::chrono::microseconds>(timeout - sec);

    timeval tv{};
    tv.tv_sec = static_cast<time_t>(sec.count());
    tv.tv_usec = static_cast<suseconds_t>(usec.count());

    if (::setsockopt(socketDesc, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) <
        0) {
        logger_.print("Socket: setsockopt SO_RCVTIMEO failed");
        return false;
    }
    if (::setsockopt(socketDesc, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) <
        0) {
        logger_.print("Socket: setsockopt SO_SNDTIMEO failed");
        return false;
    }
    return true;
}

int SocketClass::getSocket() const noexcept { return socketDesc; }

std::string SocketClass::getSocket_str() const {
    return std::to_string(socketDesc);
}

bool SocketClass::isOpen() const noexcept { return socketDesc >= 0; }

}  // namespace scribble
