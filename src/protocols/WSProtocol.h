#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#ifndef WSPROTOCOL_HEADER
#define WSPROTOCOL_HEADER

namespace scribble {

/*
    WebSocket protocol abstractions.

    The protocol is split by client need (Interface Segregation):

    WSHandshake:
        int handshake ( input, response ):
            Reads a new client's opening request, checks that it is a valid
            WebSocket upgrade and fills in the channel and the server response.
            (int) return will give status
                :  0 - protocol response was created
                : -1 - incorrect protocol input

    WSFrameCodec:
        WSParse parseFrame ( input, frame, consumed ):
            Reads one frame sent by a client from the start of input.
                Frame      - `frame` holds it (payload unmasked) and
                             `consumed` its size in bytes
                Incomplete - more bytes are needed
                Error      - input breaks the protocol; the connection
                             must be closed
            Joining fragments into messages is left to the caller, so
            control frames that arrive between fragments are seen on
            their own.

        string encode ( input, opcode ):
            Encodes a message from the server for a client (text by default).

    WSProtocol combines both: a connection needs one object that can
    perform the handshake and then frame messages.
*/
// Frame opcodes (RFC 6455 section 5.2). Close, Ping and Pong are control
// frames: the server answers them and never passes them to a channel script.
enum class WSOpcode : unsigned char {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA,
};

struct WSAttributes {
    std::string version;
    std::string channel;
    std::string response;
};

// One frame read from a client.
struct WSFrame {
    bool fin = true;  // last frame of its message
    WSOpcode opcode = WSOpcode::Text;
    std::string payload;
};

enum class WSParse { Incomplete, Frame, Error };

class WSHandshake {
public:
    virtual ~WSHandshake() {}

    virtual int handshake(const std::string &input, WSAttributes *response) = 0;
};

class WSFrameCodec {
public:
    virtual ~WSFrameCodec() {}

    virtual WSParse parseFrame(std::string_view input, WSFrame &frame, size_t &consumed) = 0;
    virtual std::string encode(const std::string &input, WSOpcode opcode = WSOpcode::Text) = 0;
};

class WSProtocol : public WSHandshake, public WSFrameCodec {
public:
    virtual ~WSProtocol() {}
};

/*
    WSProtocolFactory:
        Creates a protocol object for each new connection. Supporting another
        protocol version means adding a factory, not editing ChannelSelector.
*/
class WSProtocolFactory {
public:
    virtual ~WSProtocolFactory() {}

    virtual std::unique_ptr<WSProtocol> create() = 0;
};

}  // namespace scribble

#endif
