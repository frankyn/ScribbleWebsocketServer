#include <cerrno>
#include "TCPClient.h"

TCPClient::TCPClient() : isConnected(false) {

}

TCPClient::TCPClient(int desc) {
    socketDesc = desc;
    isConnected = true;
}

TCPClient::~TCPClient() {

}

void *TCPClient::get_in_addr(struct sockaddr *sa) {
    if (sa->sa_family == AF_INET) {
        return &(reinterpret_cast<sockaddr_in *>(sa)->sin_addr);
    }

    return &(reinterpret_cast<sockaddr_in6 *>(sa)->sin6_addr);
}

int TCPClient::connect(const char *ip, const char *port) {
    int rv;
    char s[INET6_ADDRSTRLEN];
    addrinfo hints{}, *servinfo, *p;
    try {
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        if ((rv = getaddrinfo(ip, port, &hints, &servinfo)) != 0) {
            throw "getaddrinfo: " + std::string(gai_strerror(rv));
        }

        // loop through all the results and connect to the first we can
        for (p = servinfo; p != NULL; p = p->ai_next) {
            if (tcpSocket(p->ai_family, p->ai_protocol) == -1) {
                continue;
            }
            if (::connect(socketDesc, p->ai_addr, p->ai_addrlen) == -1) {
                continue;
            }

            break;
        }

        if (p == NULL) {
            throw LogString("failed to connect");
        }

        inet_ntop(p->ai_family, get_in_addr(p->ai_addr), s, sizeof s);

        freeaddrinfo(servinfo); // all done with this structure

    } catch (LogString e) {

    }
    return 0;
}

int TCPClient::recv(void *buffer, size_t len, int flags) {
    return ::recv(socketDesc, buffer, len, flags);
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
        sent += n;
    }
    return static_cast<int>(sent);
}