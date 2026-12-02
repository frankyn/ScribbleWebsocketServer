#ifndef SOCKET_CLASS_HEADER
#define SOCKET_CLASS_HEADER

#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <string>

#include "ILogger.h"

namespace scribble {

class SocketClass {
public:
    explicit SocketClass(ILogger& logger);
    SocketClass(int desc, ILogger& logger);
    virtual ~SocketClass();

    SocketClass(const SocketClass&) = delete;
    SocketClass& operator=(const SocketClass&) = delete;
    SocketClass(SocketClass&&) = delete;
    SocketClass& operator=(SocketClass&&) = delete;

    int close();

    [[nodiscard]] int getSocket() const noexcept;
    [[nodiscard]] std::string getSocket_str() const;
    [[nodiscard]] bool isOpen() const noexcept;

    bool setNonBlocking(bool enabled = true);
    bool setTimeout(std::chrono::milliseconds timeout);

protected:
    int tcpSocket();
    int tcpSocket(int socketFamily, int protocol);

    [[nodiscard]] ILogger& logger() const noexcept { return logger_; }
    void setSocketDesc(int desc) noexcept;

    int socketDesc = -1;
    sockaddr_in info{};

private:
    int newSocket(int socketFamily, int socketType, int protocol);

    ILogger& logger_;
};

}  // namespace scribble

#endif
