#include "RFC_6455.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <limits>
#include <optional>

#include "base64/base64.h"
#include "sha1/sha1.h"

namespace scribble {

namespace {

constexpr std::string_view kWebSocketGuid =
    "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
constexpr std::uint8_t kFinBit = 0x80U;
constexpr std::uint8_t kOpcodeMask = 0x0FU;
constexpr std::uint8_t kMaskBit = 0x80U;
constexpr std::uint8_t kPayloadLenMask = 0x7FU;
constexpr std::size_t kMaskKeySize = 4;

std::string_view trim(std::string_view s) {
    while (!s.empty() &&
           (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char lhs, char rhs) {
        return std::tolower(static_cast<unsigned char>(lhs)) ==
               std::tolower(static_cast<unsigned char>(rhs));
    });
}

std::optional<std::string_view> findHeader(std::string_view request,
                                           std::string_view name) {
    std::size_t pos = 0;
    while (pos < request.size()) {
        const std::size_t end = request.find('\n', pos);
        const std::string_view line = (end == std::string_view::npos)
                                          ? request.substr(pos)
                                          : request.substr(pos, end - pos);
        const std::size_t colon = line.find(':');
        if (colon != std::string_view::npos &&
            equalsIgnoreCase(trim(line.substr(0, colon)), name)) {
            return trim(line.substr(colon + 1));
        }
        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }
    return std::nullopt;
}

}  // namespace

RFC_6455::RFC_6455(std::size_t maxMessageSize)
    : maxMessageSize_(maxMessageSize) {}

int RFC_6455::handshake(std::string_view input, WSAttributes* response) const {
    if (input.empty() || response == nullptr) {
        return -1;
    }

    // Only parse a complete request: a header line still arriving (for
    // example a key cut off mid-value) would otherwise be read as final.
    constexpr std::string_view kHeaderEnd = "\r\n\r\n";
    const std::size_t headerEnd = input.find(kHeaderEnd);
    if (headerEnd == std::string_view::npos) {
        return -1;
    }
    input = input.substr(0, headerEnd + 2);

    const auto version = findHeader(input, "Sec-WebSocket-Version");
    if (!version || *version != "13") {
        return -1;
    }

    const auto key = findHeader(input, "Sec-WebSocket-Key");
    if (!key || key->empty()) {
        return -1;
    }

    const std::size_t firstLineEnd = input.find('\n');
    const std::string_view firstLine =
        trim(firstLineEnd == std::string_view::npos
                 ? input
                 : input.substr(0, firstLineEnd));

    constexpr std::string_view kGetPrefix = "GET /";
    constexpr std::string_view kHttpSuffix = " HTTP/1.1";
    if (!firstLine.starts_with(kGetPrefix) ||
        !firstLine.ends_with(kHttpSuffix)) {
        return -1;
    }

    response->version = std::string(*version);
    response->channel = std::string(firstLine.substr(
        kGetPrefix.size(),
        firstLine.size() - kGetPrefix.size() - kHttpSuffix.size()));

    std::string inputKey;
    inputKey.reserve(key->size() + kWebSocketGuid.size());
    inputKey.append(*key);
    inputKey.append(kWebSocketGuid);

    SHA1 sha1;
    sha1.Input(inputKey);
    SHA1::Digest digest{};
    if (!sha1.Result(digest)) {
        return -1;
    }

    response->response =
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: " +
        base64_encode(digest) + "\r\n\r\n";

    return 0;
}

bool RFC_6455::hasMask(std::string_view input) const {
    if (input.size() < 2) {
        return false;
    }
    return (static_cast<std::uint8_t>(input[1]) & kMaskBit) != 0;
}

bool RFC_6455::packetFragmented(std::string_view input) const {
    if (input.empty()) {
        return false;
    }
    return (static_cast<std::uint8_t>(input[0]) & kFinBit) == 0;
}

WSOpcode RFC_6455::packetOpcode(std::string_view input) const {
    if (input.empty()) {
        return WSOpcode::Continuation;
    }
    return static_cast<WSOpcode>(static_cast<std::uint8_t>(input[0]) &
                                 kOpcodeMask);
}

bool RFC_6455::packetComplete(std::string_view input) const {
    if (input.empty()) {
        return false;
    }
    const std::size_t len = packetRealLength(input);
    return len != 0 && len <= input.size();
}

std::size_t RFC_6455::packetRealLength(std::string_view input) const {
    if (input.empty()) {
        return 0;
    }

    std::size_t offset = 0;
    std::size_t totalPayload = 0;

    while (offset < input.size()) {
        const std::string_view slice = input.substr(offset);
        WSPacketLength pcktLen{};
        packetLength(slice, &pcktLen);
        if (pcktLen.packetLen == 0) {
            return 0;
        }
        if (pcktLen.packetLen > input.size() - offset) {
            return 0;
        }
        if (pcktLen.length > maxMessageSize_ - totalPayload) {
            return 0;
        }

        totalPayload += pcktLen.length;
        offset += pcktLen.packetLen;

        if (!packetFragmented(slice)) {
            return offset;
        }
    }

    return 0;
}

void RFC_6455::packetLength(std::string_view input,
                            WSPacketLength* pcktLen) const {
    if (pcktLen == nullptr) {
        return;
    }
    *pcktLen = {};
    if (input.size() < 2) {
        return;
    }

    const std::uint8_t len7 =
        static_cast<std::uint8_t>(input[1]) & kPayloadLenMask;
    const std::size_t maskBytes = hasMask(input) ? kMaskKeySize : 0;

    std::uint64_t payloadLen = 0;
    std::size_t headerOffset = 0;

    if (len7 == 126U) {
        if (input.size() < 4) {
            return;
        }
        payloadLen =
            (static_cast<std::uint64_t>(static_cast<std::uint8_t>(input[2]))
             << 8U) |
            static_cast<std::uint64_t>(static_cast<std::uint8_t>(input[3]));
        headerOffset = 4;
    } else if (len7 == 127U) {
        if (input.size() < 10) {
            return;
        }
        if ((static_cast<std::uint8_t>(input[2]) & 0x80U) != 0) {
            return;
        }
        for (std::size_t i = 0; i < 8; ++i) {
            payloadLen = (payloadLen << 8U) |
                         static_cast<std::uint64_t>(
                             static_cast<std::uint8_t>(input[2 + i]));
        }
        headerOffset = 10;
    } else {
        payloadLen = len7;
        headerOffset = 2;
    }

    if (payloadLen > maxMessageSize_) {
        return;
    }

    const auto length = static_cast<std::size_t>(payloadLen);
    if (length >
        std::numeric_limits<std::size_t>::max() - headerOffset - maskBytes) {
        return;
    }

    pcktLen->length = length;
    pcktLen->payloadOffset = headerOffset;
    pcktLen->packetLen = headerOffset + maskBytes + length;
}

std::string RFC_6455::decode(std::string_view input) const {
    std::string decodedInput;
    const std::size_t totalBytes = packetRealLength(input);
    if (totalBytes == 0) {
        return decodedInput;
    }

    std::size_t offset = 0;
    while (offset < totalBytes) {
        const std::string_view slice = input.substr(offset);
        WSPacketLength pcktLen{};
        packetLength(slice, &pcktLen);
        if (pcktLen.packetLen == 0) {
            return {};
        }

        if (hasMask(slice)) {
            const std::size_t maskOffset = pcktLen.payloadOffset;
            const std::size_t dataOffset = maskOffset + kMaskKeySize;
            std::array<std::uint8_t, kMaskKeySize> maskKey{};
            for (std::size_t i = 0; i < kMaskKeySize; ++i) {
                maskKey.at(i) =
                    static_cast<std::uint8_t>(slice[maskOffset + i]);
            }

            decodedInput.reserve(decodedInput.size() + pcktLen.length);
            for (std::size_t i = 0; i < pcktLen.length; ++i) {
                const auto byte =
                    static_cast<std::uint8_t>(slice[dataOffset + i]);
                decodedInput.push_back(
                    static_cast<char>(byte ^ maskKey.at(i % kMaskKeySize)));
            }
        } else {
            decodedInput.append(
                slice.substr(pcktLen.payloadOffset, pcktLen.length));
        }

        offset += pcktLen.packetLen;
        if (!packetFragmented(slice)) {
            break;
        }
    }

    return decodedInput;
}

std::string RFC_6455::encode(std::string_view input, WSOpcode opcode) const {
    std::string encodedInput;
    const std::size_t len = input.size();
    encodedInput.reserve(len + 10);

    encodedInput.push_back(static_cast<char>(
        kFinBit | (static_cast<std::uint8_t>(opcode) & kOpcodeMask)));

    if (len <= 125U) {
        encodedInput.push_back(static_cast<char>(len));
    } else if (len <= std::numeric_limits<std::uint16_t>::max()) {
        encodedInput.push_back(static_cast<char>(126U));
        encodedInput.push_back(static_cast<char>((len >> 8U) & 0xFFU));
        encodedInput.push_back(static_cast<char>(len & 0xFFU));
    } else {
        encodedInput.push_back(static_cast<char>(127U));
        const auto len64 = static_cast<std::uint64_t>(len);
        for (std::size_t i = 0; i < 8; ++i) {
            const auto shift = static_cast<unsigned>((7 - i) * 8);
            encodedInput.push_back(static_cast<char>((len64 >> shift) & 0xFFU));
        }
    }

    encodedInput.append(input);
    return encodedInput;
}

RFC_6455Factory::RFC_6455Factory(std::size_t maxMessageSize)
    : maxMessageSize_(maxMessageSize) {}

std::unique_ptr<WSProtocol> RFC_6455Factory::create() const {
    return std::make_unique<RFC_6455>(maxMessageSize_);
}

}  // namespace scribble
