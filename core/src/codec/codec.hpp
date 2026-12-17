// codec module: CRCs, Hamming(8,4) soft decoding, block interleaver.
// Spec: docs/specs/frame.md sections 4-6. Never sees samples.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wt::codec {

// CRC-16/CCITT-FALSE. crc16("123456789") == 0x29B1.
std::uint16_t crc16(std::span<const std::uint8_t> data);

// CRC-32 (ISO-HDLC). crc32("123456789") == 0xCBF43926.
std::uint32_t crc32(std::span<const std::uint8_t> data);

// Interleaver rows for a block of nBytes: 2 * nBytes codewords padded with 1 or 3 dummy codewords
// so rows % 6 is 1 or 5 (coprime to the 6 PHY channels): the 8 bits of a codeword then land on all
// 6 channels, at most 2 per channel (frame.md 6, D-019).
constexpr std::size_t interleaverRows(std::size_t nBytes) {
    if (nBytes == 0) {
        return 0;
    }
    const std::size_t rows = 2 * nBytes;
    return rows + (rows % 6 == 2 ? 3 : 1);
}

// Coded soft values per block of nBytes: 8 * interleaverRows(nBytes).
constexpr std::size_t codedBits(std::size_t nBytes) {
    return 8 * interleaverRows(nBytes);
}

// Hamming(8,4) + block interleave + whitening. Returns codedBits(bytes.size()) soft values:
// bit 1 -> +1.0f, bit 0 -> -1.0f, in on-air order. `scramble` (0..7) selects the whitening sequence:
// each carousel pass uses its own, so repeated copies differ on air and their echo/ISI errors are
// independent (D-021). Header and body of a frame both use the frame's pass index.
std::vector<float> encodeBlock(std::span<const std::uint8_t> bytes, std::uint8_t scramble = 0);

// Undo the whitening of `scramble` in place (for soft combining copies sent with different ones).
void descramble(std::span<float> soft, std::uint8_t scramble);

// decodeBlock on soft values that were already descrambled.
std::optional<std::vector<std::uint8_t>> decodeDescrambled(std::span<const float> soft, std::size_t nBytes);

// Inverse of encodeBlock: de-whiten, de-interleave, then soft ML-decode each codeword.
// soft values are in [-1, 1] (0 = erasure); larger magnitudes (combined copies) are allowed.
// Returns nullopt only if soft.size() != codedBits(nBytes). No CRC check here.
std::optional<std::vector<std::uint8_t>> decodeBlock(std::span<const float> soft, std::size_t nBytes,
                                                     std::uint8_t scramble = 0);

} // namespace wt::codec
