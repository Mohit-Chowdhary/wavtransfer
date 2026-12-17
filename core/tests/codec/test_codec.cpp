#include "codec/codec.hpp"
#include "codec/hamming.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <doctest.h>
#include <random>
#include <string_view>
#include <vector>

using namespace wt::codec;

namespace {

std::vector<std::uint8_t> bytesOf(std::string_view s) {
    return {s.begin(), s.end()};
}

std::array<float, kCodewordBits> softOf(std::uint8_t cw) {
    std::array<float, kCodewordBits> s{};
    for (std::size_t j = 0; j < kCodewordBits; ++j) {
        s[j] = codewordBit(cw, j) ? 1.0f : -1.0f;
    }
    return s;
}

std::vector<std::uint8_t> randomBytes(std::mt19937& rng, std::size_t n) {
    std::uniform_int_distribution<int> dist(0, 255);
    std::vector<std::uint8_t> out(n);
    for (auto& b : out) {
        b = static_cast<std::uint8_t>(dist(rng));
    }
    return out;
}

} // namespace

TEST_CASE("CRC check values for \"123456789\"") {
    const auto data = bytesOf("123456789");
    CHECK(crc16(data) == 0x29B1);
    CHECK(crc32(data) == 0xCBF43926U);
}

TEST_CASE("CRCs of empty input") {
    CHECK(crc16({}) == 0xFFFF);
    CHECK(crc32({}) == 0x00000000U);
}

TEST_CASE("Hamming codeword layout [p1,p2,d1,p3,d2,d3,d4,p0]") {
    // nibble 0b1011: d1=1 d2=0 d3=1 d4=1 -> p1=0 p2=1 p3=0, p0 = parity of c0..c6 = 0
    const std::uint8_t cw = hammingEncode(0b1011);
    const std::array<bool, 8> expected{false, true, true, false, false, true, true, false};
    for (std::size_t j = 0; j < 8; ++j) {
        CHECK(codewordBit(cw, j) == expected[j]);
    }
    for (std::uint8_t n = 0; n < 16; ++n) { // every codeword has even weight
        CHECK(std::popcount(hammingEncode(n)) % 2 == 0);
    }
}

TEST_CASE("Hamming: every nibble round-trips") {
    for (std::uint8_t n = 0; n < 16; ++n) {
        CHECK(hammingDecodeSoft(softOf(hammingEncode(n))) == n);
    }
}

TEST_CASE("Hamming: every single bit flip is corrected") {
    for (std::uint8_t n = 0; n < 16; ++n) {
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            auto s = softOf(hammingEncode(n));
            s[j] = -s[j];
            CHECK(hammingDecodeSoft(s) == n);
        }
    }
}

TEST_CASE("Hamming: any two erasures decode correctly") {
    for (std::uint8_t n = 0; n < 16; ++n) {
        for (std::size_t a = 0; a < kCodewordBits; ++a) {
            for (std::size_t b = a + 1; b < kCodewordBits; ++b) {
                auto s = softOf(hammingEncode(n));
                s[a] = 0.0f;
                s[b] = 0.0f;
                CHECK(hammingDecodeSoft(s) == n);
            }
        }
    }
}

TEST_CASE("Hamming: all-erased codeword ties to nibble 0") {
    CHECK(hammingDecodeSoft(std::array<float, kCodewordBits>{}) == 0);
}

TEST_CASE("interleaverRows: padded so rows % 6 is 1 or 5") {
    CHECK(interleaverRows(0) == 0);
    for (std::size_t n = 1; n <= 300; ++n) {
        const std::size_t rows = interleaverRows(n);
        CHECK((rows % 6 == 1 || rows % 6 == 5));
        CHECK(rows >= 2 * n);
        CHECK(rows <= 2 * n + 3);
        CHECK(codedBits(n) == 8 * rows);
    }
    CHECK(codedBits(8) == 136); // header
}

TEST_CASE("encodeBlock: size, +-1 values and interleaver layout (after descrambling)") {
    const std::vector<std::uint8_t> bytes{0xB4, 0x7E};
    auto soft = encodeBlock(bytes, 3);
    REQUIRE(soft.size() == 40); // 4 codewords + 1 padding row
    descramble(soft, 3);
    const std::size_t rows = 5;
    const std::array<std::uint8_t, 5> nibbles{0xB, 0x4, 0x7, 0xE, 0x0};
    for (std::size_t r = 0; r < rows; ++r) {
        const std::uint8_t cw = hammingEncode(nibbles[r]);
        for (std::size_t j = 0; j < kCodewordBits; ++j) {
            CHECK(soft[j * rows + r] == (codewordBit(cw, j) ? 1.0f : -1.0f));
        }
    }
}

TEST_CASE("each codeword touches all 6 channels, at most 2 bits on any one") {
    for (std::size_t n = 1; n <= 68; ++n) {
        const std::size_t rows = interleaverRows(n);
        for (std::size_t r = 0; r < rows; ++r) {
            std::array<int, 6> perChannel{};
            for (std::size_t j = 0; j < kCodewordBits; ++j) {
                ++perChannel[(j * rows + r) % 6];
            }
            for (int c : perChannel) {
                CHECK(c >= 1);
                CHECK(c <= 2);
            }
        }
    }
}

TEST_CASE("scrambles differ on air and each decodes only with its own index") {
    const std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    for (std::uint8_t s = 0; s < 8; ++s) {
        const auto a = encodeBlock(bytes, s);
        CHECK(*decodeBlock(a, bytes.size(), s) == bytes);
        for (std::uint8_t t = 0; t < 8; ++t) {
            if (t != s) {
                CHECK(a != encodeBlock(bytes, t));
            }
        }
    }
}

TEST_CASE("Interleaver: encode -> decode identity for 1..68-byte blocks") {
    std::mt19937 rng(1234);
    for (std::size_t n = 1; n <= 68; ++n) {
        const auto bytes = randomBytes(rng, n);
        const auto decoded = decodeBlock(encodeBlock(bytes), n);
        REQUIRE(decoded.has_value());
        CHECK(*decoded == bytes);
    }
}

TEST_CASE("decodeBlock: larger-magnitude soft values (combined copies) still decode") {
    std::mt19937 rng(99);
    const auto bytes = randomBytes(rng, 20);
    auto soft = encodeBlock(bytes);
    for (auto& s : soft) {
        s *= 6.5f;
    }
    soft[3] = -soft[3]; // plus one flipped bit
    const auto decoded = decodeBlock(soft, bytes.size());
    REQUIRE(decoded.has_value());
    CHECK(*decoded == bytes);
}

TEST_CASE("decodeBlock: a burst of consecutive erasures is spread across codewords") {
    std::mt19937 rng(7);
    const auto bytes = randomBytes(rng, 10); // R = 20 rows
    auto soft = encodeBlock(bytes);
    for (std::size_t i = 40; i < 80; ++i) { // 40 consecutive bits -> 2 erasures per codeword
        soft[i] = 0.0f;
    }
    const auto decoded = decodeBlock(soft, bytes.size());
    REQUIRE(decoded.has_value());
    CHECK(*decoded == bytes);
}

TEST_CASE("decodeBlock: size mismatch -> nullopt") {
    const std::vector<float> soft(31, 1.0f);
    CHECK_FALSE(decodeBlock(soft, 2).has_value());
    CHECK(decodeBlock(std::vector<float>{}, 0).has_value());
}
