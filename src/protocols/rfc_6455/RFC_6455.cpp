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
