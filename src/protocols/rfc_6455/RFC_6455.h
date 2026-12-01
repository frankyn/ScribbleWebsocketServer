#ifndef RFC_6455_HEADER
#define RFC_6455_HEADER

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "../WSProtocol.h"

namespace scribble {

/*
    RFC_6455 - based on https://datatracker.ietf.org/doc/html/rfc6455
*/
class RFC_6455 final : public WSProtocol {
public:
    static constexpr std::size_t kDefaultMaxMessageSize =
        std::size_t{16} * 1024U * 1024U;

    explicit RFC_6455(std::size_t maxMessageSize = kDefaultMaxMessageSize);
    ~RFC_6455() override = default;

    RFC_6455(const RFC_6455&) = delete;
    RFC_6455& operator=(const RFC_6455&) = delete;
    RFC_6455(RFC_6455&&) = delete;
    RFC_6455& operator=(RFC_6455&&) = delete;

    void packetLength(std::string_view input,
                      WSPacketLength* pcktLen) const override;

    [[nodiscard]] std::size_t packetRealLength(
        std::string_view input) const override;

    [[nodiscard]] bool packetComplete(std::string_view input) const override;

    [[nodiscard]] bool packetFragmented(std::string_view input) const override;

    [[nodiscard]] int handshake(std::string_view input,
                                WSAttributes* response) const override;

    [[nodiscard]] bool hasMask(std::string_view input) const override;

    [[nodiscard]] WSOpcode packetOpcode(std::string_view input) const override;

    [[nodiscard]] std::string decode(std::string_view input) const override;

    [[nodiscard]] std::string encode(
        std::string_view input,
        WSOpcode opcode = WSOpcode::Text) const override;

private:
    std::size_t maxMessageSize_;
};

class RFC_6455Factory final : public IProtocolFactory {
public:
    explicit RFC_6455Factory(
        std::size_t maxMessageSize = RFC_6455::kDefaultMaxMessageSize);

    [[nodiscard]] std::unique_ptr<WSProtocol> create() const override;

private:
    std::size_t maxMessageSize_;
};

}  // namespace scribble

#endif
