#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "../WSProtocol.h"
#include "RFC_6455.h"

using namespace scribble;

namespace {

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

void runProtocolTests() {
    const std::unique_ptr<WSProtocol> protocolTest =
        std::make_unique<RFC_6455>();
    WSAttributes attributes;

    const std::string exampleInput =
        "GET /chat HTTP/1.1\r\nHost: server.example.com\r\nUpgrade: "
        "websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: "
        "dGhlIHNhbXBsZSBub25jZQ==\r\nOrigin: "
        "http://example.com\r\nSec-WebSocket-Protocol: chat, "
        "superchat\r\nSec-WebSocket-Version: 13\r\n\r\n";
    const std::string exampleResponse =
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
        "Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";

    check(protocolTest->handshake(exampleInput, &attributes) == 0,
          "Version Check Failed");
    std::cout << "Version Check Passed...\n";
    check(attributes.channel == "chat", "Channel Check Failed");
    std::cout << "Channel Check Passed...\n";
    check(attributes.response == exampleResponse, "Handshake Failed");
    std::cout << "Handshake Passed...\n";

    // Malformed handshakes fail safely
    check(protocolTest->handshake("", &attributes) == -1,
          "Empty handshake must fail");
    check(protocolTest->handshake("GET /chat HTTP/1.1\r\nSec-WebSocket-Version: 8",
                                  &attributes) == -1,
          "Wrong version must fail");

    // A request split inside the last header must wait for the rest
    const std::string splitInput =
        "GET /chat HTTP/1.1\r\nSec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n";
    const std::size_t cut = splitInput.find("Key: ") + 13;
    check(protocolTest->handshake(splitInput.substr(0, cut), &attributes) == -1,
          "Handshake split mid-key must wait for the full request");
    check(protocolTest->handshake(splitInput, &attributes) == 0 &&
              attributes.response == exampleResponse,
          "Handshake after split must use the full key");
    std::cout << "Split Handshake Passed...\n";

    const std::string exampleWSMessageSmall("\x81\x05\x48\x65\x6c\x6c\x6f", 7);
    const std::string exampleWSMessageSmallPayload = "Hello";
    const std::string exampleWSMessageMasked(
        "\x81\x85\x37\xfa\x21\x3d\x7f\x9f\x4d\x51\x58", 11);

    const std::string exampleWSMessageSplit1("\x01\x02\x48\x65", 4);
    const std::string exampleWSMessageSplit2("\x00\x01\x6c", 3);
    const std::string exampleWSMessageSplit3("\x00\x01\x6c", 3);
    const std::string exampleWSMessageSplit4("\x80\x01\x6f", 3);
    const std::string exampleWSMessageIncompleteSplit1("\x01\x02\x48", 3);

    const std::string exampleWSMessageLongPayload =
        "data:image/webp;base64,"
        "UklGRrIDAABXRUJQVlA4IKYDAADwLwCdASosAZYAPm00k0emJKKhqNjpgMANiWdu2Tp7K8"
        "pV2noyyEzH6nD38iSAdaL9oMcEzHB8K9QAn7usMTDdUeE6EugYSm0wDRLIU3xLbexLLZce"
        "avkTuQclrdzGik0SNhHNH83brHV3INd08GfHXVhhX+"
        "D47ivsSs0iGx8G0Py6gAvFCS4gw/V1BHYc9XkbXleeBxeLOIe6xolDtv4tOsAYVMsDqwPG"
        "4pg3PX9sOjZSMp6x0qIAyyQ7lfqF6VdriPTl7UvH3lf/ol40wCnnWvrV7/"
        "lsLWe1VlqYbGkOX9OBIn354uFZpmQTPooMXRFZPuyjhmqUySbSgERm/"
        "qTSvMVVfG4ufWeUixl/LsXE/aZbE9PCJXeaxIEVXuYBCRcG2N5/"
        "Lk2I06Iwpd4ZRDpmQRCkOxn9RArxHH06npAbJW99XWFr5zYUmbPUKw+"
        "KYSsxD1TAIl4z34PxFeFhykvfsI+i3OED/+bNf/QKyf4o7bsQFlflPrhrwgBu7u92n4NWi"
        "uz7oFVpIAD+"
        "ykQk+nme47V7U8bq9xFC+Dh63c7KvTyu7rkuvMOVIV+"
        "J59ls8oNvUBdBmDv+Mk8iM9YX73uhljeEPU+vSWA5h6JvqHbK99TSrGTTKrsFjl0kdJkso"
        "C1Gzm6Tms3Vb4izqFc/0CPP3pRALZxJgTUtwbxdVZTY1anuVBMWcqEfBJrl7QmkBdw8Qty"
        "4YVIatc8jn7SnF5sWkJ5EknBVilEM297vyjlEaBvKwx7D58sMHJntaB9eGK57vopTBwWsw"
        "0XLLdHsBlst/v3aST1NhcTEpKD1NzeEOc6xMbOAZvx7vHcRYsIMAudkXJtSTZydQxxJJfA"
        "kp8De34fH5S2tzeLyc6AsdJAN7iyuuukqJgrwKx5F52vmDqhxDxZbuHG4Qr0Cxsyx/"
        "R4Y1P86HxuQqkvAQalafGxqZrxhJ3vbGmmp4PXqmBVVBYdeJ0VzmstYcKP3RO3dpqe94Yd"
        "QkqwjuSXFndhRjY2evUJcpfYn+"
        "ypx+elSVUtSklSCFRmJT5KvduKn5U3RyH6Ofj07krcS3s2nK/"
        "SIqqNkeaaf+qVPR/e+idfkVgA+G0lOyGDXqqpatT898AC/"
        "dVCmqrKyMajwyXO/wSGxbX6th0Ch7YBfS8oJDk0IuBw4ectwxMenNE+"
        "qIQZBvnYP4dH4x036uaOD1Qldz99ZHQc4XJiUojpj15jcmu/"
        "StkZoq97OGS5Az221t6/bDHnhdvMgebl0LgAA";

    std::cout << "Case 1...testing....decoding(SMALL)...";
    check(protocolTest->decode(exampleWSMessageSmall) ==
              exampleWSMessageSmallPayload,
          "Case 1 failed");
    check(protocolTest->decode(exampleWSMessageMasked) ==
              exampleWSMessageSmallPayload,
          "Case 1 masked failed");
    std::cout << "ok\n";

    std::cout << "Case 2...testing....encoding(SMALL)...";
    const std::string encodedSmall =
        protocolTest->encode(exampleWSMessageSmallPayload);
    check(protocolTest->decode(encodedSmall) == exampleWSMessageSmallPayload,
          "Case 2 failed");
    std::cout << "ok\n";

    std::cout << "Case 3...testing....encoding/decoding(MEDIUM 16-bit)...";
    const std::string encodedMedium =
        protocolTest->encode(exampleWSMessageLongPayload);
    check(protocolTest->decode(encodedMedium) == exampleWSMessageLongPayload,
          "Case 3 failed");
    std::cout << "ok\n";

    std::cout << "Case 4...testing....encoding/decoding(LARGE 64-bit)...";
    const std::string hugePayload(70000, 'A');
    const std::string encodedHuge = protocolTest->encode(hugePayload);
    check(static_cast<std::uint8_t>(encodedHuge[1]) == 127U,
          "Case 4 expected 64-bit length header");
    check(protocolTest->decode(encodedHuge) == hugePayload, "Case 4 failed");
    std::cout << "ok\n";

    std::cout << "Case 5-9...testing....fragmented packets...";
    check(!protocolTest->packetComplete(exampleWSMessageSplit1),
          "Split 1/4 should be incomplete");
    check(!protocolTest->packetComplete(exampleWSMessageSplit1 +
                                        exampleWSMessageSplit2),
          "Split 2/4 should be incomplete");
    check(!protocolTest->packetComplete(exampleWSMessageSplit1 +
                                        exampleWSMessageSplit2 +
                                        exampleWSMessageSplit3),
          "Split 3/4 should be incomplete");
    const std::string fullSplit = exampleWSMessageSplit1 +
                                  exampleWSMessageSplit2 +
                                  exampleWSMessageSplit3 +
                                  exampleWSMessageSplit4;
    check(protocolTest->packetComplete(fullSplit),
          "Split 4/4 should be complete");
    check(protocolTest->decode(fullSplit) == exampleWSMessageSmallPayload,
          "Split decode failed");
    check(!protocolTest->packetComplete(exampleWSMessageIncompleteSplit1),
          "Incomplete split must not be complete");
    std::cout << "ok\n";

    std::cout << "Case 10...testing....truncated & control frames...";
    check(!protocolTest->packetComplete(std::string("\x81", 1)),
          "1-byte frame must be incomplete");
    check(!protocolTest->packetComplete(std::string("\x81\x7E\x01", 3)),
          "Truncated 16-bit header must be incomplete");
    check(!protocolTest->packetComplete(std::string("\x81\x7F\x00\x00", 4)),
          "Truncated 64-bit header must be incomplete");
    const std::string ping = protocolTest->encode("hi", WSOpcode::Ping);
    check(protocolTest->packetOpcode(ping) == WSOpcode::Ping &&
              protocolTest->decode(ping) == "hi",
          "Ping frame failed");
    std::cout << "ok\n";
}

}  // namespace

int main() {
    try {
        runProtocolTests();
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Protocol unit test failed: " << ex.what() << '\n';
        return 1;
    }
}
