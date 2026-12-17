// framing module: header format (frame.md section 2), body format (section 3) and the transmit
// carousel (section 7). The receive side lives in assembler.cpp.
#include "framing/framing.hpp"

#include "codec/codec.hpp"
#include "framing/body.hpp"

#include <algorithm>
#include <stdexcept>

namespace wt::framing {
namespace {

constexpr int kMinRepeats = 1;
constexpr int kMaxRepeats = 8;
constexpr std::uint8_t kMaxPass = kMaxRepeats - 1;

void validate(std::span<const std::uint8_t> message, const TxConfig& cfg) {
    if (message.empty()) {
        throw std::invalid_argument("message is empty");
    }
    if (message.size() > kMaxMessageBytes) {
        throw std::invalid_argument("message is longer than kMaxMessageBytes");
    }
    if (cfg.repeats < kMinRepeats || cfg.repeats > kMaxRepeats) {
        throw std::invalid_argument("repeats must be in 1..8");
    }
    if (cfg.mode != Mode::Fast && cfg.mode != Mode::Robust) {
        throw std::invalid_argument("invalid mode");
    }
}

FrameTx buildFrame(const FrameHeader& h, std::span<const std::uint8_t> payload) {
    const auto header = serializeHeader(h);
    const std::vector<std::uint8_t> body = makeBody(header, payload);
    return FrameTx{h.mode, codec::encodeBlock(header, h.pass), codec::encodeBlock(body, h.pass)};
}

} // namespace

std::array<std::uint8_t, kHeaderBytes> serializeHeader(const FrameHeader& h) {
    std::array<std::uint8_t, kHeaderBytes> out{};
    out[0] = static_cast<std::uint8_t>((kVersion << 4) | static_cast<std::uint8_t>(h.mode));
    out[1] = h.msgId;
    out[2] = h.seq;
    out[3] = h.total;
    out[4] = h.payloadLen;
    out[5] = h.pass;
    const std::uint16_t crc = codec::crc16(std::span<const std::uint8_t>(out).first(kHeaderCrcSpan));
    out[6] = static_cast<std::uint8_t>(crc >> 8);
    out[7] = static_cast<std::uint8_t>(crc & 0xFFU);
    return out;
}

std::optional<FrameHeader> parseHeader(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != kHeaderBytes) {
        return std::nullopt;
    }
    const auto crc = static_cast<std::uint16_t>((bytes[6] << 8) | bytes[7]);
    if (codec::crc16(bytes.first(kHeaderCrcSpan)) != crc) {
        return std::nullopt;
    }
    const auto version = static_cast<std::uint8_t>(bytes[0] >> 4);
    const auto mode = static_cast<std::uint8_t>(bytes[0] & 0x0FU);
    const std::uint8_t seq = bytes[2];
    const std::uint8_t total = bytes[3];
    const std::uint8_t len = bytes[4];
    if (version != kVersion || mode > 1 || total == 0 || seq >= total || len == 0 || len > kMaxPayload ||
        bytes[5] > kMaxPass) {
        return std::nullopt;
    }
    return FrameHeader{static_cast<Mode>(mode), bytes[1], seq, total, len, bytes[5]};
}

std::vector<FrameTx> packetize(std::span<const std::uint8_t> message, const TxConfig& cfg,
                               std::uint8_t msgId) {
    validate(message, cfg);
    const std::size_t total = (message.size() + kMaxPayload - 1) / kMaxPayload;
    std::vector<FrameTx> frames;
    frames.reserve(total * static_cast<std::size_t>(cfg.repeats));
    for (int pass = 0; pass < cfg.repeats; ++pass) {
        for (std::size_t seq = 0; seq < total; ++seq) {
            const std::span<const std::uint8_t> chunk =
                message.subspan(seq * kMaxPayload, std::min(kMaxPayload, message.size() - seq * kMaxPayload));
            const FrameHeader h{cfg.mode,
                                msgId,
                                static_cast<std::uint8_t>(seq),
                                static_cast<std::uint8_t>(total),
                                static_cast<std::uint8_t>(chunk.size()),
                                static_cast<std::uint8_t>(pass)};
            frames.push_back(buildFrame(h, chunk));
        }
    }
    return frames;
}

} // namespace wt::framing
