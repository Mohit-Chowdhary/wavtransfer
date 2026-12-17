// codec module: CRCs (frame.md section 4) and the block encode/decode entry points (section 6).
#include "codec/codec.hpp"

#include "codec/hamming.hpp"

#include <array>

namespace wt::codec {

std::uint16_t crc16(std::span<const std::uint8_t> data) {
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : data) {
        crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(byte << 8));
        for (int bit = 0; bit < 8; ++bit) {
            const bool top = (crc & 0x8000U) != 0;
            crc = static_cast<std::uint16_t>(crc << 1);
            if (top) {
                crc = static_cast<std::uint16_t>(crc ^ 0x1021U);
            }
        }
    }
    return crc;
}

std::uint32_t crc32(std::span<const std::uint8_t> data) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::uint8_t byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const bool low = (crc & 1U) != 0;
            crc >>= 1;
            if (low) {
                crc ^= 0xEDB88320U; // 0x04C11DB7 reflected
            }
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

namespace {

// Whitening: PN sequence from a 9-bit LFSR (x^9 + x^5 + 1). +1 keeps, -1 flips. Balances 0s and 1s
// on every channel, which the receiver's per-channel slicer relies on (D-019). The seed depends on
// the scramble index (D-021); every seed is non-zero, so each is a different shift of the m-sequence.
unsigned lfsrSeed(std::uint8_t scramble) {
    const unsigned seed = (0x1FFU ^ (static_cast<unsigned>(scramble) * 0x6DU)) & 0x1FFU;
    return seed == 0 ? 0x1FFU : seed;
}

std::vector<float> whiteningSigns(std::size_t n, std::uint8_t scramble) {
    std::vector<float> signs(n);
    unsigned state = lfsrSeed(scramble);
    for (float& s : signs) {
        const unsigned bit = ((state >> 8) ^ (state >> 4)) & 1U;
        state = ((state << 1) | bit) & 0x1FFU;
        s = bit != 0 ? -1.0f : 1.0f;
    }
    return signs;
}

std::uint8_t nibbleAt(std::span<const std::uint8_t> bytes, std::size_t r) {
    if (r >= 2 * bytes.size()) {
        return 0; // padding codeword
    }
    const std::uint8_t byte = bytes[r / 2];
    return static_cast<std::uint8_t>(r % 2 == 0 ? (byte >> 4) : (byte & 0x0FU));
}

} // namespace

// Interleaver: R = interleaverRows(nBytes) codewords (rows); out[j * R + r] = cw[r][j]; then whitened.
std::vector<float> encodeBlock(std::span<const std::uint8_t> bytes, std::uint8_t scramble) {
    const std::size_t rows = interleaverRows(bytes.size());
    std::vector<float> out(rows * kCodewordBits);
    for (std::size_t r = 0; r < rows; ++r) {
        const std::uint8_t cw = hammingEncode(nibbleAt(bytes, r));
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            out[j * rows + r] = codewordBit(cw, j) ? 1.0f : -1.0f;
        }
    }
    descramble(out, scramble); // whitening is its own inverse
    return out;
}

void descramble(std::span<float> soft, std::uint8_t scramble) {
    const std::vector<float> signs = whiteningSigns(soft.size(), scramble);
    for (std::size_t i = 0; i < soft.size(); ++i) {
        soft[i] *= signs[i];
    }
}

std::optional<std::vector<std::uint8_t>> decodeBlock(std::span<const float> soft, std::size_t nBytes,
                                                     std::uint8_t scramble) {
    std::vector<float> plain(soft.begin(), soft.end());
    descramble(plain, scramble);
    return decodeDescrambled(plain, nBytes);
}

std::optional<std::vector<std::uint8_t>> decodeDescrambled(std::span<const float> soft, std::size_t nBytes) {
    const std::size_t rows = interleaverRows(nBytes);
    if (soft.size() != rows * kCodewordBits) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> out(nBytes, 0);
    std::array<float, kCodewordBits> row{};
    for (std::size_t r = 0; r < 2 * nBytes; ++r) { // padding rows carry no data
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            row[j] = soft[j * rows + r];
        }
        const std::uint8_t nibble = hammingDecodeSoft(row);
        if (r % 2 == 0) {
            out[r / 2] = static_cast<std::uint8_t>(nibble << 4);
        } else {
            out[r / 2] = static_cast<std::uint8_t>(out[r / 2] | nibble);
        }
    }
    return out;
}

} // namespace wt::codec
