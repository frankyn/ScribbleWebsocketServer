#include <array>
#include <cstdint>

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
    // How encode() writes a frame. The defaults give a server frame: final
    // and unmasked. A client must mask every frame it sends (section 5.3);
    // tests use that to build client input.
    struct FrameOptions {
        bool fin = true;
        bool mask = false;
        std::array<unsigned char, 4> maskKey{0x12, 0x34, 0x56, 0x78};
    };

    RFC_6455();
    ~RFC_6455() override;

    // WSHandshake
    int handshake(const std::string &input, WSAttributes *response) override;

    // WSFrameCodec. parseFrame reads frames as a server: unmasked frames,
    // reserved bits or opcodes, and fragmented or oversized control frames
    // are errors.
    WSParse parseFrame(std::string_view input, WSFrame &frame, size_t &consumed) override;
    std::string encode(const std::string &input, WSOpcode opcode = WSOpcode::Text) override;
    std::string encode(const std::string &input, WSOpcode opcode, const FrameOptions &options);

private:
    // The checks on a frame's first two bytes: RSV bits clear, a known
    // opcode, and the mask bit set (sections 5.1 and 5.2).
    static bool validHeader(unsigned char first, unsigned char second);
    static bool knownOpcode(unsigned char opcode);
    // Reads the 7-, 16- or 64-bit payload length. On Frame, `length` is set
    // and `offset` is where the masking key starts.
    static WSParse readLength(std::string_view input, uint64_t &length, size_t &offset);
    // Control frames are never fragmented and carry at most 125 bytes
    // (section 5.5).
    static bool validControlFrame(unsigned char opcode, bool fin, uint64_t length);
    // XORs `data` with the 4-byte `key` into `out` (section 5.3).
    static void applyMask(std::string_view data, std::string_view key, std::string &out);
    // Appends the 7-, 16- or 64-bit length field, with the mask bit if `mask`.
    static void appendLength(std::string &frame, uint64_t length, bool mask);
};

class RFC_6455_Factory : public WSProtocolFactory {
public:
    std::unique_ptr<WSProtocol> create() override { return std::make_unique<RFC_6455>(); }
};

}  // namespace scribble

#endif
