#include <cstdint>
#include <string>
#include "TCPListener.h"

namespace scribble {

TCPListener::TCPListener()  {
    tcpSocket();
}

TCPListener::~TCPListener() = default;

void TCPListener::resetPort(int desc) {
    int yes = 1;
    try {
        if (setsockopt(desc, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int)) < 0)
            throw LogString("Unable to reuse port");
    } catch (const LogString &e) {
        Log("Socket: " + e);
    }
}

bool TCPListener::bind(int port) {
    if (port < 1 || port > 65535) {
        Log("Socket: port out of range: " + std::to_string(port));
        return false;
    }
    portNumber = port;
    if (!isBinded) {
        try {
            //setNonBlocking(socketDesc);
            resetPort(socketDesc);

            info = sockaddr_in{};
            info.sin_family = AF_INET;
            info.sin_port = htons(static_cast<std::uint16_t>(portNumber));
            info.sin_addr.s_addr = htonl(INADDR_ANY);
            if (::bind(socketDesc, reinterpret_cast<sockaddr *>(&info), sizeof(info)) == -1) {
                throw LogString("Unable to bind port");
            }
            isBinded = true;
        } catch (const LogString &e) {
            Log("Socket: " + e);
            return false;
        }
    }
    return true;
}

bool TCPListener::listen(int queue) {
    queueList = queue;
    if (isBinded && !isListening) {
        try {
            if (::listen(socketDesc, queue) == -1) {
                throw LogString("Unable to listen on port");
            }
            isListening = true;
        } catch (const LogString &e) {
            Log("Socket: " + e);
            return false;
        }
    }
    return true;
}

int TCPListener::accept() {
    return ::accept(socketDesc, &tempInfo, &tempLen);
}

}  // namespace scribble
