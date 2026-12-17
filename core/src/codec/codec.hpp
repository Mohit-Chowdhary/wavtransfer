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

// Hamming(8,4) + block interleave. Returns 16 * bytes.size() soft values:
// bit 1 -> +1.0f, bit 0 -> -1.0f, in on-air (interleaved) order.
std::vector<float> encodeBlock(std::span<const std::uint8_t> bytes);

// Inverse of encodeBlock: de-interleave, then soft ML-decode each codeword.
// soft values are in [-1, 1] (0 = erasure); larger magnitudes (combined copies) are allowed.
// Returns nullopt only if soft.size() != 16 * nBytes. No CRC check here.
std::optional<std::vector<std::uint8_t>> decodeBlock(std::span<const float> soft, std::size_t nBytes);

} // namespace wt::codec
