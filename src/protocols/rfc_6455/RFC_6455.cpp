#include <cstdint>
#include <iostream>
#include "RFC_6455.h"

namespace scribble {

RFC_6455::RFC_6455() = default;

RFC_6455::~RFC_6455() = default;

namespace {
    // Text between `start` and the next `end` (or the end of input), or ""
    // if `start` does not occur.
    std::string between(const std::string &input, const std::string &start,
                        const std::string &end) {
        std::string::size_type from = input.find(start);
        if (from == std::string::npos) {
            return {};
        }
        from += start.length();
        std::string::size_type to = input.find(end, from);
        return to == std::string::npos ? input.substr(from) : input.substr(from, to - from);
    }
}

int RFC_6455::handshake(const std::string &input, WSAttributes *response) {
    /*Grab Version*/
    if (input.empty()) return -1;
    response->version = between(input, "Sec-WebSocket-Version: ", "\r\n");
    if (response->version != "13") return -1;
    /*Grab Channel Name*/
    response->channel = between(input, "GET /", " HTTP/1.1");
    /*Create Server Response*/
    const std::string GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    std::string handshake = "HTTP/1.1 101 Switching Protocols\r\n";
    handshake += "Upgrade: websocket\r\n";
    handshake += "Connection: Upgrade\r\n";
    handshake += "Sec-WebSocket-Accept: ";
    std::string clientKey = between(input, "Sec-WebSocket-Key: ", "\r\n");
    if (clientKey.empty()) return -1;
    std::string inputKey = clientKey + GUID;
    unsigned digest[5];
    unsigned char longDigest[20];
    SHA1 sha1;
    sha1.Reset();
    sha1.Input(inputKey.c_str(), static_cast<unsigned>(inputKey.length()));  // a short header value
    if (!sha1.Result(digest)) {
        std::cout << "Sha1: Error ocurred creating the digest" << std::endl;
        return -1;
    }
    for (int i = 0, j = 0; i < 5; i++) {
        longDigest[j++] = static_cast<unsigned char>(digest[i] >> 24);
        longDigest[j++] = static_cast<unsigned char>(digest[i] >> 16);
        longDigest[j++] = static_cast<unsigned char>(digest[i] >> 8);
        longDigest[j++] = static_cast<unsigned char>(digest[i]);
    }
    response->response = handshake;
    response->response += base64_encode(longDigest, 20);
    response->response += "\r\n\r\n";
    return 0;
}

/*
        Reads one client frame from the start of `input`.

          0                   1                   2                   3
  0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
 +-+-+-+-+-------+-+-------------+-------------------------------+
 |F|R|R|R| opcode|M| Payload len |    Extended payload length    |
 |I|S|S|S|  (4)  |A|     (7)     |             (16/64)           |
 |N|V|V|V|       |S|             |   (if payload len==126/127)   |
 | |1|2|3|       |K|             |                               |
 +-+-+-+-+-------+-+-------------+ - - - - - - - - - - - - - - - +
 |     Extended payload length continued, if payload len == 127  |
 + - - - - - - - - - - - - - - - +-------------------------------+
 |                               |Masking-key, if MASK set to 1  |
 +-------------------------------+-------------------------------+
 | Masking-key (continued)       |          Payload Data         |
 +-------------------------------- - - - - - - - - - - - - - - - +
 :                     Payload Data continued ...                :
 + - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - +
 |                     Payload Data continued ...                |
 +---------------------------------------------------------------+

        Only the bytes of this one frame are read, so the cost of reading a
        message is proportional to its size however it is split.
*/
WSParse RFC_6455::parseFrame(std::string_view input, WSFrame &frame, size_t &consumed) {
    if (input.size() < 2) {
        return WSParse::Incomplete;
    }
    const auto first = static_cast<unsigned char>(input[0]);
    if (!validHeader(first, static_cast<unsigned char>(input[1]))) {
        return WSParse::Error;
    }
    uint64_t length = 0;
    size_t maskOffset = 0;
    const WSParse lengthRead = readLength(input, length, maskOffset);
    if (lengthRead != WSParse::Frame) {
        return lengthRead;
    }
    const bool fin = (first & 0x80) != 0;
    const unsigned char opcode = first & 0x0F;
    if (!validControlFrame(opcode, fin, length)) {
        return WSParse::Error;
    }
    const size_t payloadOffset = maskOffset + 4;
    if (input.size() < payloadOffset || input.size() - payloadOffset < length) {
        return WSParse::Incomplete;
    }
    frame.fin = fin;
    frame.opcode = static_cast<WSOpcode>(opcode);
    applyMask(input.substr(payloadOffset, static_cast<size_t>(length)),
              input.substr(maskOffset, 4), frame.payload);
    consumed = payloadOffset + static_cast<size_t>(length);
    return WSParse::Frame;
}

bool RFC_6455::validHeader(unsigned char first, unsigned char second) {
    // RSV1-3 must be 0: no extensions are negotiated (section 5.2).
    if ((first & 0x70) != 0) {
        return false;
    }
    if (!knownOpcode(first & 0x0F)) {
        return false;
    }
    // Every frame from a client must be masked (section 5.1).
    return (second & 0x80) != 0;
}

bool RFC_6455::knownOpcode(unsigned char opcode) {
    switch (opcode) {
    case static_cast<unsigned char>(WSOpcode::Continuation):
    case static_cast<unsigned char>(WSOpcode::Text):
    case static_cast<unsigned char>(WSOpcode::Binary):
    case static_cast<unsigned char>(WSOpcode::Close):
    case static_cast<unsigned char>(WSOpcode::Ping):
    case static_cast<unsigned char>(WSOpcode::Pong):
        return true;
    default:
        // The other values are reserved.
        return false;
    }
}

WSParse RFC_6455::readLength(std::string_view input, uint64_t &length, size_t &offset) {
    const auto byte = [&input](size_t i) { return static_cast<unsigned char>(input[i]); };
    length = byte(1) & 0x7F;
    offset = 2;
    if (length == 126) {
        if (input.size() < 4) {
            return WSParse::Incomplete;
        }
        length = static_cast<uint64_t>(byte(2)) << 8 | byte(3);
        offset = 4;
    } else if (length == 127) {
        if (input.size() < 10) {
            return WSParse::Incomplete;
        }
        length = 0;
        for (size_t i = 2; i < 10; ++i) {
            length = length << 8 | byte(i);
        }
        // The most significant bit must be 0.
        if ((length >> 63) != 0) {
            return WSParse::Error;
        }
        offset = 10;
    }
    return WSParse::Frame;
}

bool RFC_6455::validControlFrame(unsigned char opcode, bool fin, uint64_t length) {
    const bool control = (opcode & 0x08) != 0;
    return !control || (fin && length <= 125);
}

void RFC_6455::applyMask(std::string_view data, std::string_view key, std::string &out) {
    out.resize(data.size());
    for (size_t i = 0; i < data.size(); ++i) {
        out[i] = static_cast<char>(static_cast<unsigned char>(data[i]) ^
                                   static_cast<unsigned char>(key[i % 4]));
    }
}

void RFC_6455::appendLength(std::string &frame, uint64_t length, bool mask) {
    const unsigned char maskBit = mask ? 0x80 : 0x00;
    if (length <= 125) {
        frame += static_cast<char>(maskBit | length);
    } else if (length <= 65535) {
        frame += static_cast<char>(maskBit | 126);
        frame += static_cast<char>(length >> 8);
        frame += static_cast<char>(length);
    } else {
        // 64-bit big-endian length
        frame += static_cast<char>(maskBit | 127);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame += static_cast<char>(length >> shift);
        }
    }
}

std::string RFC_6455::encode(const std::string &input, WSOpcode opcode) {
    return encode(input, opcode, FrameOptions{});
}

std::string RFC_6455::encode(const std::string &input, WSOpcode opcode,
                             const FrameOptions &options) {
    std::string frame(1, static_cast<char>((options.fin ? 0x80 : 0x00) |
                                           static_cast<unsigned char>(opcode)));
    appendLength(frame, input.length(), options.mask);
    if (!options.mask) {
        return frame + input;
    }
    const std::string_view key(reinterpret_cast<const char *>(options.maskKey.data()),
                               options.maskKey.size());
    frame += key;
    std::string payload;
    applyMask(input, key, payload);
    return frame + payload;
}

}  // namespace scribble
