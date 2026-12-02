#include "TCPClient.h"

#include <netdb.h>
#include <sys/socket.h>

#include <cerrno>
#include <memory>
#include <string>

namespace scribble {

namespace {

struct AddrInfoDeleter {
    void operator()(addrinfo* info) const noexcept {
        if (info != nullptr) {
            ::freeaddrinfo(info);
        }
    }
};

using UniqueAddrInfo = std::unique_ptr<addrinfo, AddrInfoDeleter>;

}  // namespace

TCPClient::TCPClient(ILogger& logger) : SocketClass(logger) {}

TCPClient::TCPClient(int desc, ILogger& logger)
    : SocketClass(desc, logger), connected_(desc >= 0) {}

bool TCPClient::connect(std::string_view ip, std::string_view port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* rawServInfo = nullptr;
    const std::string ipStr(ip);
    const std::string portStr(port);
    const int rv =
        ::getaddrinfo(ipStr.c_str(), portStr.c_str(), &hints, &rawServInfo);
    if (rv != 0) {
        logger().print(std::string("TCPClient: getaddrinfo: ") +
                       ::gai_strerror(rv));
        return false;
    }

    const UniqueAddrInfo servInfo(rawServInfo);
    for (const addrinfo* p = servInfo.get(); p != nullptr; p = p->ai_next) {
        if (tcpSocket(p->ai_family, p->ai_protocol) < 0) {
            continue;
        }
        if (::connect(socketDesc, p->ai_addr, p->ai_addrlen) == 0) {
            connected_ = true;
            return true;
        }
        close();
    }

    logger().print("TCPClient: failed to connect");
    connected_ = false;
    return false;
}

ssize_t TCPClient::recv(std::span<char> buffer) {
    if (socketDesc < 0 || buffer.empty()) {
        return -1;
    }
    while (true) {
        const ssize_t bytes =
            ::recv(socketDesc, buffer.data(), buffer.size(), 0);
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        return bytes;
    }
}

bool TCPClient::send(std::span<const char> data) {
    if (socketDesc < 0) {
        return false;
    }
    std::size_t totalSent = 0;
    while (totalSent < data.size()) {
        const auto remaining = data.subspan(totalSent);
        const ssize_t sent = ::send(socketDesc, remaining.data(),
                                    remaining.size(), MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (sent == 0) {
            return false;
        }
        totalSent += static_cast<std::size_t>(sent);
    }
    return true;
}

int TCPClient::closeSocket() {
    connected_ = false;
    return close();
}

bool TCPClient::setSocketNonBlocking(bool enabled) {
    return setNonBlocking(enabled);
}

bool TCPClient::setSocketTimeout(std::chrono::milliseconds timeout) {
    return setTimeout(timeout);
}

int TCPClient::getFd() const noexcept { return getSocket(); }

std::string TCPClient::getFdString() const { return getSocket_str(); }

bool TCPClient::isConnected() const noexcept { return connected_ && isOpen(); }

}  // namespace scribble
