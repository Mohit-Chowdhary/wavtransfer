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

// Interleaver: R = 2 * nBytes codewords (rows); out[j * R + r] = cw[r][j].
std::vector<float> encodeBlock(std::span<const std::uint8_t> bytes) {
    const std::size_t rows = 2 * bytes.size();
    std::vector<float> out(rows * kCodewordBits);
    for (std::size_t r = 0; r < rows; ++r) {
        const std::uint8_t byte = bytes[r / 2];
        const auto nibble = static_cast<std::uint8_t>(r % 2 == 0 ? (byte >> 4) : (byte & 0x0FU));
        const std::uint8_t cw = hammingEncode(nibble);
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            out[j * rows + r] = codewordBit(cw, j) ? 1.0f : -1.0f;
        }
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> decodeBlock(std::span<const float> soft, std::size_t nBytes) {
    const std::size_t rows = 2 * nBytes;
    if (soft.size() != rows * kCodewordBits) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> out(nBytes, 0);
    std::array<float, kCodewordBits> row{};
    for (std::size_t r = 0; r < rows; ++r) {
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
