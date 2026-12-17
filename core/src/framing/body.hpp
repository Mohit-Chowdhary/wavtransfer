// Private to the framing module: body build/verify (frame.md section 3).
// Body = payload || CRC-32(header bytes 0..5 with byte 5 (pass) as 0 || payload), CRC big-endian.
#pragma once

#include "framing/framing.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wt::framing {

inline constexpr std::size_t kHeaderCrcSpan = 6; // header bytes covered by CRC-16 / tied into CRC-32

std::vector<std::uint8_t> makeBody(const std::array<std::uint8_t, kHeaderBytes>& header,
                                   std::span<const std::uint8_t> payload);

// Returns the payload if body (payload || crc32) matches header h; nullopt otherwise.
std::optional<std::vector<std::uint8_t>> verifyBody(const FrameHeader& h, std::span<const std::uint8_t> body);

} // namespace wt::framing
