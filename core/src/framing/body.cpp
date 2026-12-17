#include "framing/body.hpp"

#include "codec/codec.hpp"

namespace wt::framing {
namespace {

std::uint32_t bodyCrc(const std::array<std::uint8_t, kHeaderBytes>& header,
                      std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> covered(header.begin(), header.begin() + kHeaderCrcSpan);
    covered[5] = 0; // the pass byte is excluded so every copy carries identical body bytes (D-021)
    covered.insert(covered.end(), payload.begin(), payload.end());
    return codec::crc32(covered);
}

} // namespace

std::vector<std::uint8_t> makeBody(const std::array<std::uint8_t, kHeaderBytes>& header,
                                   std::span<const std::uint8_t> payload) {
    std::vector<std::uint8_t> body(payload.begin(), payload.end());
    const std::uint32_t crc = bodyCrc(header, payload);
    for (int shift = 24; shift >= 0; shift -= 8) {
        body.push_back(static_cast<std::uint8_t>((crc >> shift) & 0xFFU));
    }
    return body;
}

std::optional<std::vector<std::uint8_t>> verifyBody(const FrameHeader& h,
                                                    std::span<const std::uint8_t> body) {
    if (body.size() != static_cast<std::size_t>(h.payloadLen) + kBodyCrcBytes) {
        return std::nullopt;
    }
    const std::span<const std::uint8_t> payload = body.first(h.payloadLen);
    std::uint32_t received = 0;
    for (std::size_t i = h.payloadLen; i < body.size(); ++i) {
        received = (received << 8) | body[i];
    }
    if (bodyCrc(serializeHeader(h), payload) != received) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(payload.begin(), payload.end());
}

} // namespace wt::framing
