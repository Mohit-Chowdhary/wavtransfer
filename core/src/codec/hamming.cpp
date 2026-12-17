#include "codec/hamming.hpp"

namespace wt::codec {
namespace {

constexpr std::array<std::uint8_t, 16> makeCodebook() {
    std::array<std::uint8_t, 16> book{};
    for (std::size_t n = 0; n < book.size(); ++n) {
        book[n] = hammingEncode(static_cast<std::uint8_t>(n));
    }
    return book;
}

constexpr std::array<std::uint8_t, 16> kCodebook = makeCodebook();

} // namespace

std::uint8_t hammingDecodeSoft(const std::array<float, kCodewordBits>& soft) {
    std::size_t best = 0;
    float bestScore = 0.0f;
    for (std::size_t n = 0; n < kCodebook.size(); ++n) {
        float score = 0.0f;
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            score += codewordBit(kCodebook[n], j) ? soft[j] : -soft[j];
        }
        if (n == 0 || score > bestScore) { // strict '>' keeps the lowest nibble on ties
            best = n;
            bestScore = score;
        }
    }
    return static_cast<std::uint8_t>(best);
}

} // namespace wt::codec
