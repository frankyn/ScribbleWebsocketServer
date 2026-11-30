#ifndef WSPROTOCOL_HEADER
#define WSPROTOCOL_HEADER

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

enum class WSOpcode : std::uint8_t {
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

struct WSPacketLength {
    std::size_t packetLen = 0;
    std::size_t length = 0;
    std::size_t payloadOffset = 0;
};

class WSHandshake {
public:
    WSHandshake() = default;
    virtual ~WSHandshake() = default;

    WSHandshake(const WSHandshake&) = delete;
    WSHandshake& operator=(const WSHandshake&) = delete;
    WSHandshake(WSHandshake&&) = delete;
    WSHandshake& operator=(WSHandshake&&) = delete;

    [[nodiscard]] virtual int handshake(std::string_view input,
                                        WSAttributes* response) const = 0;
};

class WSFrameCodec {
public:
    WSFrameCodec() = default;
    virtual ~WSFrameCodec() = default;

    WSFrameCodec(const WSFrameCodec&) = delete;
    WSFrameCodec& operator=(const WSFrameCodec&) = delete;
    WSFrameCodec(WSFrameCodec&&) = delete;
    WSFrameCodec& operator=(WSFrameCodec&&) = delete;

    [[nodiscard]] virtual bool packetComplete(std::string_view input) const = 0;

    [[nodiscard]] virtual std::size_t packetRealLength(
        std::string_view input) const = 0;

    [[nodiscard]] virtual WSOpcode packetOpcode(
        std::string_view input) const = 0;

    [[nodiscard]] virtual std::string decode(std::string_view input) const = 0;

    [[nodiscard]] virtual std::string encode(
        std::string_view input, WSOpcode opcode = WSOpcode::Text) const = 0;
};

class WSProtocol : public WSHandshake, public WSFrameCodec {
public:
    WSProtocol() = default;
    ~WSProtocol() override = default;

    WSProtocol(const WSProtocol&) = delete;
    WSProtocol& operator=(const WSProtocol&) = delete;
    WSProtocol(WSProtocol&&) = delete;
    WSProtocol& operator=(WSProtocol&&) = delete;
};

class IProtocolFactory {
public:
    IProtocolFactory() = default;
    virtual ~IProtocolFactory() = default;

    IProtocolFactory(const IProtocolFactory&) = delete;
    IProtocolFactory& operator=(const IProtocolFactory&) = delete;
    IProtocolFactory(IProtocolFactory&&) = delete;
    IProtocolFactory& operator=(IProtocolFactory&&) = delete;

    [[nodiscard]] virtual std::unique_ptr<WSProtocol> create() const = 0;
};

#endif
