#include "sha1.h"

#include <bit>

SHA1::SHA1() { Reset(); }

void SHA1::Reset() {
    H_ = {0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U, 0xC3D2E1F0U};
    bitLength_ = 0;
    messageBlock_.fill(0);
    messageBlockIndex_ = 0;
    computed_ = false;
    corrupted_ = false;
}

void SHA1::Input(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return;
    }
    if (computed_ || corrupted_) {
        corrupted_ = true;
        return;
    }

    for (const std::uint8_t byte : bytes) {
        messageBlock_.at(messageBlockIndex_++) = byte;
        bitLength_ += 8U;
        if (messageBlockIndex_ == messageBlock_.size()) {
            ProcessMessageBlock();
        }
    }
}

void SHA1::Input(std::string_view text) {
    if (text.empty()) {
        return;
    }
    if (computed_ || corrupted_) {
        corrupted_ = true;
        return;
    }

    for (const char ch : text) {
        messageBlock_.at(messageBlockIndex_++) =
            static_cast<std::uint8_t>(ch);
        bitLength_ += 8U;
        if (messageBlockIndex_ == messageBlock_.size()) {
            ProcessMessageBlock();
        }
    }
}

bool SHA1::Result(Digest& digest) {
    if (corrupted_) {
        return false;
    }
    if (!computed_) {
        PadMessage();
        computed_ = true;
    }

    for (std::size_t i = 0; i < H_.size(); ++i) {
        const std::uint32_t word = H_.at(i);
        digest.at(i * 4) = static_cast<std::uint8_t>((word >> 24U) & 0xFFU);
        digest.at(i * 4 + 1) =
            static_cast<std::uint8_t>((word >> 16U) & 0xFFU);
        digest.at(i * 4 + 2) = static_cast<std::uint8_t>((word >> 8U) & 0xFFU);
        digest.at(i * 4 + 3) = static_cast<std::uint8_t>(word & 0xFFU);
    }
    return true;
}

void SHA1::ProcessMessageBlock() {
    std::array<std::uint32_t, 80> W{};
    for (std::size_t t = 0; t < 16; ++t) {
        W.at(t) =
            (static_cast<std::uint32_t>(messageBlock_.at(t * 4)) << 24U) |
            (static_cast<std::uint32_t>(messageBlock_.at(t * 4 + 1)) << 16U) |
            (static_cast<std::uint32_t>(messageBlock_.at(t * 4 + 2)) << 8U) |
            static_cast<std::uint32_t>(messageBlock_.at(t * 4 + 3));
    }

    for (std::size_t t = 16; t < 80; ++t) {
        W.at(t) = std::rotl(
            W.at(t - 3) ^ W.at(t - 8) ^ W.at(t - 14) ^ W.at(t - 16), 1);
    }

    std::uint32_t A = H_[0];
    std::uint32_t B = H_[1];
    std::uint32_t C = H_[2];
    std::uint32_t D = H_[3];
    std::uint32_t E = H_[4];

    for (std::size_t t = 0; t < 80; ++t) {
        std::uint32_t f = 0;
        std::uint32_t k = 0;
        if (t < 20) {
            f = (B & C) | ((~B) & D);
            k = 0x5A827999U;
        } else if (t < 40) {
            f = B ^ C ^ D;
            k = 0x6ED9EBA1U;
        } else if (t < 60) {
            f = (B & C) | (B & D) | (C & D);
            k = 0x8F1BBCDCU;
        } else {
            f = B ^ C ^ D;
            k = 0xCA62C1D6U;
        }

        const std::uint32_t temp = std::rotl(A, 5) + f + E + k + W.at(t);
        E = D;
        D = C;
        C = std::rotl(B, 30);
        B = A;
        A = temp;
    }

    H_[0] += A;
    H_[1] += B;
    H_[2] += C;
    H_[3] += D;
    H_[4] += E;
    messageBlockIndex_ = 0;
}

void SHA1::PadMessage() {
    messageBlock_.at(messageBlockIndex_++) = 0x80U;
    if (messageBlockIndex_ > 56) {
        while (messageBlockIndex_ < 64) {
            messageBlock_.at(messageBlockIndex_++) = 0;
        }
        ProcessMessageBlock();
    }

    while (messageBlockIndex_ < 56) {
        messageBlock_.at(messageBlockIndex_++) = 0;
    }

    for (std::size_t i = 0; i < 8; ++i) {
        const auto shift = static_cast<unsigned>((7 - i) * 8);
        messageBlock_.at(56 + i) =
            static_cast<std::uint8_t>((bitLength_ >> shift) & 0xFFU);
    }
    ProcessMessageBlock();
}
