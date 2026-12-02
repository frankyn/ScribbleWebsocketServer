#ifndef BASE64_HEADER
#define BASE64_HEADER

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

[[nodiscard]] std::string base64_encode(std::span<const std::uint8_t> bytes);

[[nodiscard]] std::string base64_decode(std::string_view encoded);

#endif
