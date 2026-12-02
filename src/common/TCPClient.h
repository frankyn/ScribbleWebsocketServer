#include "SocketClass.h"

#ifndef TCP_CLIENT_HEADER
#define TCP_CLIENT_HEADER

namespace scribble {

class TCPClient : public SocketClass {
public:
    TCPClient();
    TCPClient(int);
    ~TCPClient() override;
    int connect(const char *, const char *);
    int recv(void *, size_t len, int flags = 0);
    int send(const void *, size_t len);

    // Sends what the socket can take now without blocking. Returns the bytes
    // sent, or -1 with errno set (EAGAIN/EWOULDBLOCK when none fit).
    long sendNonBlocking(const void *, size_t len);
    void *get_in_addr(struct sockaddr *);

private:
    bool isConnected;
};

}  // namespace scribble

#endif
