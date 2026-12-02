#include <string>
#include <memory>
#include "./common/TCPClient.h"
#include "./protocols/WSProtocol.h"

#ifndef CONNECTION_HEADER
#define CONNECTION_HEADER

namespace scribble {

// One complete message from a client and its type.
struct IncomingMessage {
    WSOpcode opcode = WSOpcode::Text;
    std::string payload;
};

/*
    Connection:
        One client socket plus the protocol that frames its messages.
        Incoming bytes are buffered here until a full message is available.
*/
class Connection {
public:
    Connection(int desc, std::unique_ptr<WSProtocol> protocol);

    // With a chosen ID instead of a random one (for tests).
    Connection(int desc, std::unique_ptr<WSProtocol> protocol, std::string id);

    ~Connection();
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;
    int getSocket();
    std::string getSocket_str();
    std::string getID();
    int recv(void *data, size_t len);

    // Like recv() but returns -1 with errno EAGAIN instead of blocking.
    int recvNonBlocking(void *data, size_t len);

    // Blocking recv() gives up after `timeout` (0 = never).
    bool setReceiveTimeout(std::chrono::milliseconds timeout);

    int send(const void *data, size_t len);

    // Encode a message with this connection's protocol and send what the
    // socket takes now without blocking; the rest is queued and sent by
    // flush(). Returns -1 once the client is gone or has more than
    // maxPendingBytes waiting (it should then be disconnected), else the
    // size of the encoded message.
    //
    // Not thread-safe: the owner (a Channel, under its lock) serializes
    // sendMessage() and flush().
    int sendMessage(const std::string &message, WSOpcode opcode = WSOpcode::Text);

    // Sends as much queued data as the socket takes without blocking.
    // Returns false once sending has failed.
    bool flush();

    // Bytes queued for the client but not yet sent.
    size_t pendingBytes() const;

    // A client that lets more than this pile up is not reading.
    static constexpr size_t maxPendingBytes = size_t{16} * 1024 * 1024;

    int close();
    int handshake(const std::string &, WSAttributes *);

    // Add bytes read from the socket to the incoming buffer.
    void appendIncoming(const std::string &data);

    // Bytes received but not yet taken by nextMessage(), including the
    // fragments of a message that has not finished.
    size_t bufferedBytes() const;

    // If the buffer holds a complete message or a control frame, remove it,
    // decode it into `message` and return true. Returns false when nothing
    // complete is waiting, or once the client has broken the protocol (see
    // protocolError()). Control frames are returned as they arrive, even
    // between the fragments of a message. A decoded payload can be empty.
    bool nextMessage(IncomingMessage &message);

    // True once the client has sent something the protocol forbids; no
    // further messages are read and the connection should be closed.
    bool protocolError() const;

private:
    static std::string generateID(int len);

    // Drops the bytes before readPos once nothing more can be read.
    void compact();

    std::string uniqueID;
    // Received bytes; those before readPos have been parsed.
    std::string buffer;
    size_t readPos = 0;
    // The message whose fragments are arriving, if any.
    bool inMessage = false;
    WSOpcode messageOpcode = WSOpcode::Text;
    std::string messagePayload;
    bool failed = false;
    // Encoded frames waiting to be sent; bytes before outPos were sent.
    std::string outbox;
    size_t outPos = 0;
    bool sendFailed = false;
    TCPClient socket;
    std::unique_ptr<WSProtocol> protocol;
};

}  // namespace scribble

#endif
