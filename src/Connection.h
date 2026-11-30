#include <string>
#include "./common/TCPClient.h"
#include "./protocols/WSProtocol.h"

#ifndef CONNECTION_HEADER
#define CONNECTION_HEADER

namespace scribble {

/*
    Connection:
        One client socket plus the protocol that frames its messages.
        Incoming bytes are buffered here until a full message is available.
        Takes ownership of the protocol object.
*/
class Connection {
public:
    Connection(int, WSProtocol *);
    ~Connection();
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;
    int getSocket();
    std::string getSocket_str();
    std::string getID();
    int recv(void *buffer, size_t len);

    // Like recv() but returns -1 with errno EAGAIN instead of blocking.
    int recvNonBlocking(void *buffer, size_t len);

    // Blocking recv() gives up after `timeout` (0 = never).
    bool setReceiveTimeout(std::chrono::milliseconds timeout);

    int send(const void *buffer, size_t len);

    // Encode a message with this connection's protocol and send it.
    int sendMessage(const std::string &message);

    int close();
    int handshake(const std::string &, WSAttributes *);

    // Add bytes read from the socket to the incoming buffer.
    void appendIncoming(const std::string &data);

    // If the buffer holds a complete message, remove it, decode it into
    // `message` and return true. Returns false when no complete message is
    // waiting. A decoded message can be empty (e.g. a control frame).
    bool nextMessage(std::string &message);

private:
    static std::string generateID(int len);

    std::string uniqueID;
    std::string buffer;
    TCPClient socket;
    WSProtocol *protocol;
};

}  // namespace scribble

#endif
