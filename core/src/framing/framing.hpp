// framing module: message <-> frames, header/body format, reassembly with soft combining.
// Spec: docs/specs/frame.md. Depends only on codec and the public API types.
#pragma once

#include "wavtransfer/wavtransfer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace wt::framing {

inline constexpr std::uint8_t kVersion = 1;
inline constexpr std::size_t kHeaderBytes = 8;
inline constexpr std::size_t kMaxPayload = 64;
inline constexpr std::size_t kBodyCrcBytes = 4;

struct FrameHeader {
    Mode mode = Mode::Fast; // mode of the BODY (header itself is always ROBUST)
    std::uint8_t msgId = 0;
    std::uint8_t seq = 0;
    std::uint8_t total = 1;      // 1..255
    std::uint8_t payloadLen = 1; // 1..64
};

// 8 bytes including CRC-16 (frame.md section 2).
std::array<std::uint8_t, kHeaderBytes> serializeHeader(const FrameHeader& h);
// Validates CRC, version and field ranges; nullopt if anything is wrong.
std::optional<FrameHeader> parseHeader(std::span<const std::uint8_t> bytes);

// Number of coded body bits for a payload length: 16 * (len + 4).
constexpr std::size_t bodyCodedBits(std::size_t payloadLen) {
    return 16 * (payloadLen + kBodyCrcBytes);
}

// One frame ready for the modulator: coded, interleaved soft bits (+1/-1).
struct FrameTx {
    Mode bodyMode = Mode::Fast;
    std::vector<float> headerBits; // phy::kHeaderCodedBits values
    std::vector<float> bodyBits;   // bodyCodedBits(payloadLen) values
};

// All frames to transmit, in carousel (pass-major) order. Validates input like wt::encode.
std::vector<FrameTx> packetize(std::span<const std::uint8_t> message, const TxConfig& cfg,
                               std::uint8_t msgId);

// Receive-side reassembly (frame.md section 8).
class Assembler {
public:
    Assembler();
    ~Assembler();
    Assembler(Assembler&&) noexcept;
    Assembler& operator=(Assembler&&) noexcept;

    // Decode + validate header soft bits. nullopt => header bad (caller emits FrameBad, seq -1).
    std::optional<FrameHeader> onHeader(std::span<const float> soft);
    // Body soft bits for a previously accepted header. Returns FrameOk/FrameBad/MessageComplete events.
    std::vector<RxEvent> onBody(const FrameHeader& h, std::span<const float> soft);
    // Tell the assembler how much audio passed (for the 60 s completed-msg suppression).
    void advance(std::size_t samples);
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wt::framing
