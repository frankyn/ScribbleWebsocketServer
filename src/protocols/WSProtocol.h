#include <string>
#include <iostream>

#ifndef WSPROTOCOL_HEADER
#define WSPROTOCOL_HEADER

namespace scribble {

/*
    WebSocket protocol abstractions.

    The protocol is split by client need (Interface Segregation):

    WSHandshake:
        int handshake ( input, response ):
            Reads a new client's opening request, checks the WebSocket version
            and fills in the channel and the server response.
            (int) return will give status
                :  0 - protocol response was created
                : -1 - incorrect protocol input

    WSFrameCodec:
        unsigned long packetRealLength ( input ):
            Length of the first complete message in input (all fragments), or
            0 if input does not yet hold a complete message.

        int packetComplete ( input ):
            Non-zero when input starts with a complete message.

        string decode ( input ):
            Decodes one complete message received from a client.

        string encode ( input ):
            Encodes a message from the server for a client.

    WSProtocol combines both: a connection needs one object that can
    perform the handshake and then frame messages. Frame-parsing helpers
    (masks, fragments, header lengths) are implementation details of each
    protocol and are not part of these interfaces.
*/
struct WSAttributes {
    std::string version;
    std::string channel;
    std::string response;
};

struct WSPacketLength {
    unsigned long packetLen;
    unsigned long length;
    unsigned payloadOffset;
};

class WSHandshake {
public:
    virtual ~WSHandshake() {}

    virtual int handshake(const std::string &input, WSAttributes *response) = 0;
};

class WSFrameCodec {
public:
    virtual ~WSFrameCodec() {}

    virtual int packetComplete(const std::string &input) = 0;
    virtual unsigned long packetRealLength(const std::string &) = 0;
    virtual std::string decode(const std::string &input) = 0;
    virtual std::string encode(const std::string &input) = 0;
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

    virtual WSProtocol *create() = 0;
};

}  // namespace scribble

#endif
