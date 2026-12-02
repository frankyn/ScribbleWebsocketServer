/*
   base64.cpp and base64.h

   Original implementation Copyright (C) 2004-2008 René Nyffenegger.
   Modernized for C++20 span/string_view safety.
*/

#include "base64.h"

#include <array>
#include <cstddef>

namespace {

constexpr std::string_view kBase64Chars =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "abcdefghijklmnopqrstuvwxyz"
    "0123456789+/";

constexpr std::array<std::int8_t, 256> buildDecodeTable() {
    std::array<std::int8_t, 256> table{};
    table.fill(-1);
    for (std::size_t i = 0; i < kBase64Chars.size(); ++i) {
        table.at(static_cast<unsigned char>(kBase64Chars[i])) =
            static_cast<std::int8_t>(i);
    }
    return table;
}

constexpr std::array<std::int8_t, 256> kDecodeTable = buildDecodeTable();

}  // namespace

std::string base64_encode(std::span<const std::uint8_t> bytes) {
    std::string ret;
    ret.reserve(((bytes.size() + 2) / 3) * 4);

    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const std::uint32_t triple =
            (static_cast<std::uint32_t>(bytes[i]) << 16U) |
            (static_cast<std::uint32_t>(bytes[i + 1]) << 8U) |
            static_cast<std::uint32_t>(bytes[i + 2]);

        ret.push_back(kBase64Chars[(triple >> 18U) & 0x3FU]);
        ret.push_back(kBase64Chars[(triple >> 12U) & 0x3FU]);
        ret.push_back(kBase64Chars[(triple >> 6U) & 0x3FU]);
        ret.push_back(kBase64Chars[triple & 0x3FU]);
        i += 3;
    }

    const std::size_t remaining = bytes.size() - i;
    if (remaining == 1) {
        const std::uint32_t val = static_cast<std::uint32_t>(bytes[i]) << 16U;
        ret.push_back(kBase64Chars[(val >> 18U) & 0x3FU]);
        ret.push_back(kBase64Chars[(val >> 12U) & 0x3FU]);
        ret.push_back('=');
        ret.push_back('=');
    } else if (remaining == 2) {
        const std::uint32_t val =
            (static_cast<std::uint32_t>(bytes[i]) << 16U) |
            (static_cast<std::uint32_t>(bytes[i + 1]) << 8U);
        ret.push_back(kBase64Chars[(val >> 18U) & 0x3FU]);
        ret.push_back(kBase64Chars[(val >> 12U) & 0x3FU]);
        ret.push_back(kBase64Chars[(val >> 6U) & 0x3FU]);
        ret.push_back('=');
    }

    return ret;
}

std::string base64_decode(std::string_view encoded) {
    std::string ret;
    ret.reserve((encoded.size() / 4) * 3);

    std::uint32_t accumulator = 0;
    int bits = 0;

    for (const char ch : encoded) {
        if (ch == '=') {
            break;
        }
        const std::int8_t val =
            kDecodeTable.at(static_cast<unsigned char>(ch));
        if (val < 0) {
            break;
        }
        accumulator = (accumulator << 6U) | static_cast<std::uint32_t>(val);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            ret.push_back(static_cast<char>(
                (accumulator >> static_cast<unsigned>(bits)) & 0xFFU));
        }
    }

    return ret;
}
