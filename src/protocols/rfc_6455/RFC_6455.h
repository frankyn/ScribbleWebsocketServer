#include "../WSProtocol.h"
#include "./sha1/sha1.h"
#include "./base64/base64.h"

#ifndef RFC_6455_HEADER
#define RFC_6455_HEADER

namespace scribble {

/*
    RFC_6455 - based on http://tools.ietf.org/html/rfc6455

*/

class RFC_6455 : public WSProtocol {
public:
    RFC_6455();
    ~RFC_6455() override;

    // WSHandshake
    int handshake(const std::string &input, WSAttributes *response) override;

    // WSFrameCodec
    unsigned long packetRealLength(const std::string &) override;

    int packetComplete(const std::string &input) override;
    WSOpcode packetOpcode(const std::string &input) override;
    std::string decode(const std::string &input) override;
    std::string encode(const std::string &input, WSOpcode opcode = WSOpcode::Text) override;

    // RFC 6455 frame helpers
    void packetLength(const std::string &input, WSPacketLength *);

    int packetFragmented(const std::string &input);
    int hasMask(const std::string &input);
};

class RFC_6455_Factory : public WSProtocolFactory {
public:
    std::unique_ptr<WSProtocol> create() override { return std::make_unique<RFC_6455>(); }
};

}  // namespace scribble

#endif
