#include "SocketClass.h"

namespace scribble {

SocketClass::SocketClass()  {
    tempLen = sizeof(tempInfo);
}

SocketClass::~SocketClass() {
    close();
}

int SocketClass::close() {
    // Close once: a second close() could hit a descriptor the OS has
    // already handed to another connection.
    if (socketDesc >= 0) {
        int ret = ::close(socketDesc);
        socketDesc = -1;
        return ret;
    }
    return 0;
}

int SocketClass::tcpSocket() {
    //Alias
    return newSocket(AF_INET, SOCK_STREAM, 0);
}

int SocketClass::tcpSocket(int socket_family, int protocol) {
    return newSocket(socket_family, SOCK_STREAM, protocol);
}

int SocketClass::newSocket(int socket_family, int socket_type, int protocol) {
    try {
        socketDesc = ::socket(socket_family, socket_type, protocol);
        if (socketDesc < 0) {
            throw LogString("Unable to create a new socket");
        }
        return socketDesc;
    } catch (const LogString &e) {
        Log ("Socket: " + e);
        return -1;
    }
}

void SocketClass::setNonBlocking(int desc) {
    try {
        if (fcntl(desc, F_SETFL, O_NONBLOCK) < 0) {
            throw LogString("Unable to set non-blocking");
        }
    } catch (const LogString &e) {
        Log("Socket: " + e);
    }
}

void SocketClass::setTimeout(int desc, int sec, int usec) {
    try {
        struct timeval timeout;
        timeout.tv_sec = sec;
        timeout.tv_usec = usec;
        if (setsockopt(desc, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                       sizeof(timeout)) < 0)
            throw LogString("setsockopt failed");

        if (setsockopt(desc, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                       sizeof(timeout)) < 0)
            throw LogString("setsockopt failed");
    } catch (const LogString &e) {
        Log("Socket: " + e);
    }
}

bool SocketClass::setReceiveTimeout(std::chrono::milliseconds timeout) {
    timeval tv{};
    tv.tv_sec = timeout.count() / 1000;
    tv.tv_usec = (timeout.count() % 1000) * 1000;
    return setsockopt(socketDesc, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0;
}

int SocketClass::getSocket() {
    return socketDesc;
}

std::string SocketClass::getSocket_str() {
    std::stringstream stream;
    stream << socketDesc;
    return stream.str();
}

}  // namespace scribble
