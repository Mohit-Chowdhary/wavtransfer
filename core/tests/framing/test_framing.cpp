#include "codec/codec.hpp"
#include "framing/framing.hpp"

#include <cstdint>
#include <doctest.h>
#include <random>
#include <stdexcept>
#include <vector>

using namespace wt;
using namespace wt::framing;

namespace {

std::vector<std::uint8_t> randomBytes(std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dist(0, 255);
    std::vector<std::uint8_t> out(n);
    for (auto& b : out) {
        b = static_cast<std::uint8_t>(dist(rng));
    }
    return out;
}

std::array<std::uint8_t, kHeaderBytes> withCrc(std::array<std::uint8_t, kHeaderBytes> b) {
    const std::uint16_t crc = codec::crc16(std::span<const std::uint8_t>(b).first(6));
    b[6] = static_cast<std::uint8_t>(crc >> 8);
    b[7] = static_cast<std::uint8_t>(crc & 0xFF);
    return b;
}

} // namespace

TEST_CASE("header: serialize layout and round trip") {
    const FrameHeader h{Mode::Robust, 0xA5, 3, 7, 42};
    const auto b = serializeHeader(h);
    CHECK(b[0] == 0x11);
    CHECK(b[1] == 0xA5);
    CHECK(b[2] == 3);
    CHECK(b[3] == 7);
    CHECK(b[4] == 42);
    CHECK(b[5] == 0);
    const std::uint16_t crc = codec::crc16(std::span<const std::uint8_t>(b).first(6));
    CHECK(b[6] == (crc >> 8));
    CHECK(b[7] == (crc & 0xFF));

    const auto parsed = parseHeader(b);
    REQUIRE(parsed.has_value());
    CHECK(parsed->mode == Mode::Robust);
    CHECK(parsed->msgId == 0xA5);
    CHECK(parsed->seq == 3);
    CHECK(parsed->total == 7);
    CHECK(parsed->payloadLen == 42);
    CHECK(serializeHeader(FrameHeader{Mode::Fast, 0, 0, 1, 1})[0] == 0x10);
}

TEST_CASE("header: rejections") {
    const auto good = serializeHeader(FrameHeader{Mode::Fast, 9, 0, 2, 64});
    REQUIRE(parseHeader(good).has_value());

    auto badCrc = good;
    badCrc[7] ^= 0x01;
    CHECK_FALSE(parseHeader(badCrc).has_value());

    auto mutate = [&](std::size_t i, std::uint8_t v) {
        auto b = good;
        b[i] = v;
        return parseHeader(withCrc(b)).has_value();
    };
    CHECK(mutate(1, 200));        // sanity: other msgId with fixed CRC parses
    CHECK_FALSE(mutate(0, 0x20)); // version 2
    CHECK_FALSE(mutate(0, 0x00)); // version 0
    CHECK_FALSE(mutate(0, 0x12)); // mode 2
    CHECK_FALSE(mutate(3, 0));    // total 0
    CHECK_FALSE(mutate(4, 0));    // payloadLen 0
    CHECK_FALSE(mutate(4, 65));   // payloadLen > 64
    CHECK_FALSE(mutate(2, 2));    // seq == total
    CHECK(mutate(5, 7));          // pass 7 is valid
    CHECK_FALSE(mutate(5, 8));    // pass > 7
    CHECK_FALSE(parseHeader(std::span<const std::uint8_t>(good).first(7)).has_value());
}

TEST_CASE("header: pass byte round-trips") {
    const FrameHeader h{Mode::Fast, 1, 0, 1, 10, 5};
    const auto b = serializeHeader(h);
    CHECK(b[5] == 5);
    REQUIRE(parseHeader(b).has_value());
    CHECK(parseHeader(b)->pass == 5);
}

TEST_CASE("packetize: copies of a frame differ on air (per-pass scrambling) but decode the same") {
    std::vector<std::uint8_t> msg(30, 0x42);
    const auto frames = packetize(msg, TxConfig{Mode::Fast, 3}, 9);
    REQUIRE(frames.size() == 3);
    CHECK(frames[0].bodyBits != frames[1].bodyBits);
    CHECK(frames[1].bodyBits != frames[2].bodyBits);
    for (std::size_t p = 0; p < 3; ++p) {
        const auto body =
            codec::decodeBlock(frames[p].bodyBits, msg.size() + kBodyCrcBytes, static_cast<std::uint8_t>(p));
        REQUIRE(body.has_value());
        CHECK(std::equal(msg.begin(), msg.end(), body->begin()));
    }
}

TEST_CASE("packetize: frame count, pass-major order, sizes, constant msgId") {
    const auto msg = randomBytes(130, 1); // 3 frames: 64, 64, 2
    const TxConfig cfg{Mode::Robust, 3};
    const auto frames = packetize(msg, cfg, 77);
    REQUIRE(frames.size() == 9);
    Assembler a;
    const std::array<std::size_t, 3> lens{64, 64, 2};
    for (std::size_t i = 0; i < frames.size(); ++i) {
        CHECK(frames[i].bodyMode == Mode::Robust);
        CHECK(frames[i].headerBits.size() == kHeaderCodedBits);
        const auto h = a.onHeader(frames[i].headerBits);
        REQUIRE(h.has_value());
        CHECK(h->msgId == 77);
        CHECK(h->seq == i % 3);
        CHECK(h->total == 3);
        CHECK(h->payloadLen == lens[i % 3]);
        CHECK(frames[i].bodyBits.size() == bodyCodedBits(lens[i % 3]));
        // Copies carry the same seq but a different pass, so they differ on air (D-021).
        const auto hi = parseHeader(
            *codec::decodeBlock(frames[i].headerBits, kHeaderBytes, static_cast<std::uint8_t>(i / 3)));
        const auto h0 = parseHeader(*codec::decodeBlock(frames[i % 3].headerBits, kHeaderBytes, 0));
        REQUIRE(hi.has_value());
        REQUIRE(h0.has_value());
        CHECK(hi->seq == h0->seq);
        CHECK(hi->pass == i / 3);
        CHECK(frames[i].bodyBits.size() == frames[i % 3].bodyBits.size());
    }
    CHECK(packetize(msg, TxConfig{Mode::Fast, 1}, 0)[0].bodyMode == Mode::Fast);
}

TEST_CASE("packetize: validation") {
    const std::vector<std::uint8_t> one{1};
    CHECK_THROWS_AS(packetize({}, TxConfig{}, 0), std::invalid_argument);
    CHECK_THROWS_AS(packetize(std::vector<std::uint8_t>(kMaxMessageBytes + 1), TxConfig{}, 0),
                    std::invalid_argument);
    CHECK_NOTHROW(packetize(std::vector<std::uint8_t>(kMaxMessageBytes), TxConfig{Mode::Fast, 1}, 0));
    CHECK_THROWS_AS(packetize(one, TxConfig{Mode::Fast, 0}, 0), std::invalid_argument);
    CHECK_THROWS_AS(packetize(one, TxConfig{Mode::Fast, 9}, 0), std::invalid_argument);
    CHECK_NOTHROW(packetize(one, TxConfig{Mode::Fast, 8}, 0));
    CHECK_THROWS_AS(packetize(one, TxConfig{static_cast<Mode>(2), 1}, 0), std::invalid_argument);
}
