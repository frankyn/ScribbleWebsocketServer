#ifndef SHA1_HEADER
#define SHA1_HEADER

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

class SHA1 {
public:
    using Digest = std::array<std::uint8_t, 20>;

    SHA1();

    void Reset();
    void Input(std::span<const std::uint8_t> bytes);
    void Input(std::string_view text);
    [[nodiscard]] bool Result(Digest& digest);

private:
    void ProcessMessageBlock();
    void PadMessage();

    std::array<std::uint32_t, 5> H_{};
    std::uint64_t bitLength_ = 0;
    std::array<std::uint8_t, 64> messageBlock_{};
    std::size_t messageBlockIndex_ = 0;
    bool computed_ = false;
    bool corrupted_ = false;
};

#endif
