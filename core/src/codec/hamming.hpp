// Private to the codec module: extended Hamming(8,4) (frame.md section 5).
// Codeword bit order c0..c7 = [p1, p2, d1, p3, d2, d3, d4, p0]; bit j of the returned byte is c_j.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace wt::codec {

inline constexpr std::size_t kCodewordBits = 8;

constexpr bool codewordBit(std::uint8_t cw, std::size_t j) {
    return ((cw >> j) & 1U) != 0;
}

constexpr std::uint8_t hammingEncode(std::uint8_t nibble) {
    const unsigned d1 = (nibble >> 3) & 1U;
    const unsigned d2 = (nibble >> 2) & 1U;
    const unsigned d3 = (nibble >> 1) & 1U;
    const unsigned d4 = nibble & 1U;
    const unsigned p1 = d1 ^ d2 ^ d4;
    const unsigned p2 = d1 ^ d3 ^ d4;
    const unsigned p3 = d2 ^ d3 ^ d4;
    const unsigned p0 = p1 ^ p2 ^ d1 ^ p3 ^ d2 ^ d3 ^ d4;
    const std::array<unsigned, kCodewordBits> bits{p1, p2, d1, p3, d2, d3, d4, p0};
    unsigned cw = 0;
    for (std::size_t j = 0; j < kCodewordBits; ++j) {
        cw |= bits[j] << j;
    }
    return static_cast<std::uint8_t>(cw);
}

// Maximum-likelihood soft decode: maximize sum s_j * (2 c_j - 1); ties go to the lowest nibble.
std::uint8_t hammingDecodeSoft(const std::array<float, kCodewordBits>& soft);

} // namespace wt::codec
