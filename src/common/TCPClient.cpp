#include <cerrno>
#include "TCPClient.h"
#include <memory>

namespace scribble {

TCPClient::TCPClient() : isConnected(false) {
}

TCPClient::TCPClient(int desc) {
    socketDesc = desc;
    isConnected = true;
}

TCPClient::~TCPClient() = default;

void *TCPClient::get_in_addr(struct sockaddr *sa) {
    if (sa->sa_family == AF_INET) {
        return &(reinterpret_cast<sockaddr_in *>(sa)->sin_addr);
    }
    return &(reinterpret_cast<sockaddr_in6 *>(sa)->sin6_addr);
}

int TCPClient::connect(const char *ip, const char *port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *found = nullptr;
    int rv = getaddrinfo(ip, port, &hints, &found);
    if (rv != 0) {
        Log("Socket: getaddrinfo: " + std::string(gai_strerror(rv)));
        return 0;
    }
    // Freed on every return path.
    std::unique_ptr<addrinfo, void (*)(addrinfo *)> servinfo(found, freeaddrinfo);
    // loop through all the results and connect to the first we can
    for (addrinfo *p = servinfo.get(); p != nullptr; p = p->ai_next) {
        if (tcpSocket(p->ai_family, p->ai_protocol) == -1) {
            continue;
        }
        if (::connect(socketDesc, p->ai_addr, p->ai_addrlen) == 0) {
            isConnected = true;
            return 1;
        }
        close();  // don't leak the socket from a failed attempt
    }
    Log("Socket: failed to connect");
    return 0;
}

int TCPClient::recv(void *buffer, size_t len, int flags) {
    return static_cast<int>(::recv(socketDesc, buffer, len, flags));
}

int TCPClient::send(const void *buffer, size_t len) {
    // Send everything: a short write would leave a partial WebSocket frame.
    // MSG_NOSIGNAL: writing to a client that already disconnected must
    // return EPIPE, not raise SIGPIPE (which would kill the server).
    const char *bytes = static_cast<const char *>(buffer);
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::send(socketDesc, bytes + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return -1;
        }
        sent += static_cast<size_t>(n);
    }
    return static_cast<int>(sent);  // callers send single frames, far below INT_MAX
}

long TCPClient::sendNonBlocking(const void *buffer, size_t len) {
    return static_cast<long>(::send(socketDesc, buffer, len, MSG_NOSIGNAL | MSG_DONTWAIT));
}

}  // namespace scribble
