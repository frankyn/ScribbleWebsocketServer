#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <chrono>
#include <sstream>
#include "Logger.h"

#ifndef SOCKET_CLASS_HEADER
#define SOCKET_CLASS_HEADER

namespace scribble {

class SocketClass {
public:
    SocketClass();
    virtual ~SocketClass();
    int close();
    int getSocket();
    std::string getSocket_str();
    void setNonBlocking(int);
    void setTimeout(int, int, int);

    // Blocking recv() on this socket gives up after `timeout` (0 = never).
    bool setReceiveTimeout(std::chrono::milliseconds timeout);

protected:
    int tcpSocket();
    int tcpSocket(int, int);

    //void udpSocket ( );
    //void udpSocket ( int int );
    int socketDesc{-1};
    socklen_t tempLen;
    sockaddr tempInfo;
    sockaddr_in info;
private:;

    int newSocket(int, int, int);
};

}  // namespace scribble

#endif
