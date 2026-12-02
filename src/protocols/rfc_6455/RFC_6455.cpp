#include <cctype>
#include <map>
#include <vector>
#include "RFC_6455.h"

namespace scribble {

RFC_6455::RFC_6455() = default;

RFC_6455::~RFC_6455() = default;

namespace {
    std::string lowercase(std::string text) {
        for (char &c : text) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return text;
    }

    std::string trim(const std::string &text) {
        const char *space = " \t";
        std::string::size_type first = text.find_first_not_of(space);
        if (first == std::string::npos) {
            return {};
        }
        return text.substr(first, text.find_last_not_of(space) - first + 1);
    }

    // Whether a comma-separated header value lists `token` (case-insensitive),
    // as in "Connection: keep-alive, Upgrade".
    bool listsToken(const std::string &value, const std::string &token) {
        std::string::size_type start = 0;
        while (start <= value.size()) {
            std::string::size_type comma = value.find(',', start);
            std::string item = value.substr(start, comma == std::string::npos ? std::string::npos
                                                                               : comma - start);
            if (lowercase(trim(item)) == token) {
                return true;
            }
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        return false;
    }

    // The opening request: method line and headers (names lowercased).
    struct Request {
        std::string method, target, httpVersion;
        std::map<std::string, std::string> headers;
    };

    // Splits an HTTP request head into lines. The final line may lack its
    // CRLF. Returns false if the request line is malformed.
    bool parseRequest(const std::string &input, Request &request) {
        std::vector<std::string> lines;
        std::string::size_type start = 0;
        while (start < input.size()) {
            std::string::size_type end = input.find("\r\n", start);
            if (end == start) {
                break;  // blank line: end of headers
            }
            lines.push_back(input.substr(start, end == std::string::npos ? std::string::npos
                                                                          : end - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 2;
        }
        if (lines.empty()) {
            return false;
        }
        // "GET /chat HTTP/1.1"
        const std::string &first = lines[0];
        std::string::size_type space1 = first.find(' ');
        std::string::size_type space2 = first.rfind(' ');
        if (space1 == std::string::npos || space1 == space2) {
            return false;
        }
        request.method = first.substr(0, space1);
        request.target = first.substr(space1 + 1, space2 - space1 - 1);
        request.httpVersion = first.substr(space2 + 1);
        for (size_t i = 1; i < lines.size(); ++i) {
            std::string::size_type colon = lines[i].find(':');
            if (colon == std::string::npos) {
                continue;
            }
            request.headers[lowercase(trim(lines[i].substr(0, colon)))] =
                    trim(lines[i].substr(colon + 1));
        }
        return true;
    }

    std::string header(const Request &request, const std::string &name) {
        auto it = request.headers.find(name);
        return it == request.headers.end() ? std::string() : it->second;
    }
}

int RFC_6455::handshake(const std::string &input, WSAttributes *response) {
    // RFC 6455 section 4.2.1: a GET over HTTP/1.1 or later that asks to
    // upgrade to websocket, version 13, with a key. Header names are
    // case-insensitive.
    Request request;
    if (!parseRequest(input, request) || request.method != "GET" ||
        !request.httpVersion.starts_with("HTTP/1.") || request.httpVersion == "HTTP/1.0" ||
        request.target.empty() || request.target[0] != '/') {
        return -1;
    }
    if (!listsToken(header(request, "upgrade"), "websocket") ||
        !listsToken(header(request, "connection"), "upgrade")) {
        return -1;
    }
    response->version = header(request, "sec-websocket-version");
    if (response->version != "13") return -1;
    std::string clientKey = header(request, "sec-websocket-key");
    if (clientKey.empty()) return -1;
    // The channel is the path without its leading "/" or any query string.
    response->channel = request.target.substr(1, request.target.find('?') - 1);
    /*Create Server Response*/
    const std::string GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    std::string handshake = "HTTP/1.1 101 Switching Protocols\r\n";
    handshake += "Upgrade: websocket\r\n";
    handshake += "Connection: Upgrade\r\n";
    handshake += "Sec-WebSocket-Accept: ";
    std::string inputKey = clientKey + GUID;
    unsigned digest[5];
    unsigned char longDigest[20];
    SHA1 sha1;
    sha1.Reset();
    sha1.Input(inputKey.c_str(), static_cast<unsigned>(inputKey.length()));  // a short header value
    if (!sha1.Result(digest)) {
        return -1;  // the caller logs the failed handshake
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
        Check if the packet has the MASK bit turned on.
*/
int RFC_6455::hasMask(const std::string &input) {
    if (input.empty()) return 0;
    const unsigned char *inputBytes = reinterpret_cast<const unsigned char *>(input.c_str());
    return (inputBytes[1] & 0x80);
}

/*
        Check if the packet is fragmented state
*/

int RFC_6455::packetFragmented(const std::string &input) {
    if (input.empty()) return 0;
    const unsigned char *inputBytes = reinterpret_cast<const unsigned char *>(input.c_str());
    return !(inputBytes[0] & 0x80);
}

/*
        Opcode of the first frame: the type of the whole message, since
        continuation frames carry opcode 0.
*/
WSOpcode RFC_6455::packetOpcode(const std::string &input) {
    if (input.empty()) return WSOpcode::Continuation;
    return static_cast<WSOpcode>(static_cast<unsigned char>(input[0]) & 0x0F);
}

/*
        Check if the packet is complete.
*/

int RFC_6455::packetComplete(const std::string &input) {
    if (input.empty()) return 0;
    const std::string& tmp = input;
    int completed = 0;
    //Using a loop instead of using recursion.
    unsigned long len = packetRealLength(tmp);
    if (len != 0 && len <= input.size()) {
        completed = 1;
    }
    return completed;
}

/*
        Get full size of packet even if it's fragged.
*/

unsigned long RFC_6455::packetRealLength(const std::string &input) {
    unsigned long sizeOfPacket = 0;
    //Using a loop instead of using recursion.
    while (sizeOfPacket < input.size()) {
        std::string frame = input.substr(sizeOfPacket);
        WSPacketLength pcktLen;
        packetLength(frame, &pcktLen);
        if (pcktLen.packetLen == 0 || pcktLen.packetLen > frame.size()) {
            //Header or payload not fully received yet
            return 0;
        }
        sizeOfPacket += pcktLen.packetLen;
        if (!packetFragmented(frame)) {
            //FIN bit set: the message ends with this frame
            return sizeOfPacket;
        }
        //Not final: the rest of the message must follow before we allow decoding.
    }
    //Ran out of input before the final fragment arrived
    return 0;
}

/*
        Check packet length:
                There are 3 different cases for large packet sizes.
*/
void RFC_6455::packetLength(const std::string &input, WSPacketLength *pcktLen) {
    pcktLen->length = 0;
    pcktLen->payloadOffset = 0;
    pcktLen->packetLen = 0;
    if (input.empty()) {
        return;
    }
    /*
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
    */
    // packetLen stays 0 until the whole header (including the mask) has
    // arrived, so callers never read past the end of a partial frame.
    if (input.size() < 2) {
        return;
    }
    const unsigned char *inputBytes = reinterpret_cast<const unsigned char *>(input.c_str());
    unsigned long length = inputBytes[1] & 0x7F;
    unsigned payloadOffset = 2;
    if (length == 126) {
        //126 - 16-bit length in bytes 2-3
        if (input.size() < 4) return;
        length = static_cast<unsigned long>(inputBytes[2]) << 8 | inputBytes[3];
        payloadOffset = 4;
    } else if (length == 127) {
        //127 - 64-bit length in bytes 2-9 (most significant bit must be 0)
        if (input.size() < 10) return;
        length = 0;
        for (int i = 2; i < 10; ++i) {
            length = length << 8 | inputBytes[i];
        }
        // Reject lengths that could overflow the frame size below.
        if (length > (1UL << 62)) return;
        payloadOffset = 10;
    }
    unsigned maskBytes = hasMask(input) ? 4 : 0;
    if (input.size() < payloadOffset + maskBytes) {
        return;
    }
    pcktLen->length = length;
    pcktLen->payloadOffset = payloadOffset;
    pcktLen->packetLen = payloadOffset + maskBytes + length;
}

std::string RFC_6455::decode(const std::string &input) {
    std::string decodedInput = "";
    /*
       A single-frame unmasked text message
     0x81 0x05 0x48 0x65 0x6c 0x6c 0x6f (contains "Hello")
    A single-frame masked text message
     0x81 0x85 0x37 0xfa 0x21 0x3d 0x7f 0x9f 0x4d 0x51 0x58
     (contains "Hello")
    */
    //If packet isn't complete fail decoding.
    if (!packetComplete(input)) return decodedInput;
    std::string unknownPacket = input;
    do {
        //std::cout << "LOOP" << std::endl;
        const char *inputBytes = unknownPacket.c_str();
        WSPacketLength pcktLen;
        packetLength(unknownPacket, &pcktLen);
        //std::cout << "STARTING DECODING" << std::endl;
        //std::cout << "INPUT LENGTH: " << input.size() << std::endl;
        //std::cout << "LENGTH: " << pcktLen.packetLen << std::endl;
        //std::cout << "LENGTH: " << input.size()  << std::endl;
        if (hasMask(unknownPacket)) {
            //std::cout<<"MASKED"<<std::endl;
            //Masked Input
            unsigned long byteCounter = 0;
            unsigned long maskCounter = 0;
            unsigned long maskOffset = pcktLen.payloadOffset;
            unsigned long offset = 4 + pcktLen.payloadOffset;
            //printf ( "---------%X\n", inputBytes[offset] );
            while (byteCounter < pcktLen.length) {
                //std::cout << (byteCounter);
                //printf ( "--0x%X--" , inputBytes[byteCounter+offset] );
                //std::cout << " " << input.at ( byteCounter ) << " ";
                //std::cout << " " << (unsigned long)(inputBytes[byteCounter+offset] ^ inputBytes[(maskCounter)+maskOffset]) << std::endl;
                decodedInput += static_cast<char>(inputBytes[byteCounter + offset] ^ inputBytes[((maskCounter++) % 4) + maskOffset]);
                byteCounter++;
            }
        } else {
            //Not Masked
            //std::cout<<"NOT MASKED"<<std::endl;
            unsigned long byteCounter = 0;
            unsigned long offset = pcktLen.payloadOffset;
            while (byteCounter < pcktLen.length) {
                decodedInput += inputBytes[byteCounter + offset];
                byteCounter++;
            }
        }
        //std::cout << "ENDING DECODING" << std::endl;
        //std::cout << "Length of unknownPacket: " << unknownPacket.size() << std::endl;
        //std::cout << "REMOVING LENGTH: " << pcktLen.packetLen << std::endl;
        unknownPacket = unknownPacket.substr(pcktLen.packetLen);
        //std::cout << "AFTER SUBSTR" << std::endl;
    } while (!unknownPacket.empty());
    return decodedInput;
}

std::string RFC_6455::encode(const std::string &input, WSOpcode opcode) {
    std::string encodedInput;
    unsigned long len = input.length();
    // FIN + opcode; server frames are never masked.
    encodedInput += static_cast<char>(0x80 | static_cast<unsigned char>(opcode));
    if (len <= 125) {
        encodedInput += static_cast<char>(len);
    } else if (len <= 65535) {
        encodedInput += static_cast<char>(126);
        encodedInput += static_cast<char>(len >> 8);
        encodedInput += static_cast<char>(len);
    } else {
        // 64-bit big-endian length
        encodedInput += static_cast<char>(127);
        for (int shift = 56; shift >= 0; shift -= 8) {
            encodedInput += static_cast<char>(len >> shift);
        }
    }
    encodedInput += input;
    return encodedInput;
}

}  // namespace scribble
