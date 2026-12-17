#include "wav.hpp"

#include <cmath>
#include <cstdint>
#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string tempPath(const std::string& name) {
    const fs::path dir = fs::temp_directory_path() / "wtx-cli-tests";
    fs::create_directories(dir);
    return (dir / name).string();
}

struct Bytes {
    std::vector<std::uint8_t> b;
    void tag(const char* t) { b.insert(b.end(), t, t + 4); }
    void u16(std::uint16_t v) {
        b.push_back(static_cast<std::uint8_t>(v & 0xFF));
        b.push_back(static_cast<std::uint8_t>(v >> 8));
    }
    void u32(std::uint32_t v) {
        for (int s = 0; s < 32; s += 8) {
            b.push_back(static_cast<std::uint8_t>((v >> s) & 0xFF));
        }
    }
};

struct WavSpec {
    std::uint16_t format = 1;
    std::uint16_t channels = 1;
    std::uint32_t rate = 48000;
    std::uint16_t bits = 16;
    bool listChunk = false;
};

// Builds a WAV whose data chunk holds the given 16-bit samples (raw, regardless of spec.bits).
std::vector<std::uint8_t> buildWav(const WavSpec& s, std::initializer_list<std::int16_t> samples) {
    Bytes body;
    body.tag("WAVE");
    if (s.listChunk) {
        body.tag("LIST");
        body.u32(5); // odd size: one pad byte follows
        body.b.insert(body.b.end(), {'I', 'N', 'F', 'O', 'x', 0});
    }
    body.tag("fmt ");
    body.u32(16);
    body.u16(s.format);
    body.u16(s.channels);
    body.u32(s.rate);
    body.u32(s.rate * s.channels * s.bits / 8);
    body.u16(static_cast<std::uint16_t>(s.channels * s.bits / 8));
    body.u16(s.bits);
    body.tag("data");
    body.u32(static_cast<std::uint32_t>(samples.size() * 2));
    for (const auto v : samples) {
        body.u16(static_cast<std::uint16_t>(v));
    }
    Bytes file;
    file.tag("RIFF");
    file.u32(static_cast<std::uint32_t>(body.b.size()));
    file.b.insert(file.b.end(), body.b.begin(), body.b.end());
    return file.b;
}

std::string writeRaw(const std::string& name, const std::vector<std::uint8_t>& bytes) {
    const auto path = tempPath(name);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}

void checkRejected(const std::string& name, const std::vector<std::uint8_t>& bytes, const std::string& hint) {
    const auto path = writeRaw(name, bytes);
    try {
        (void)wtx::readWav(path);
        FAIL("expected readWav to throw for " << name);
    } catch (const std::runtime_error& e) {
        CHECK_MESSAGE(std::string(e.what()).find(hint) != std::string::npos, e.what());
    }
}

} // namespace

TEST_CASE("wav: write -> read round trip within 1/32767") {
    std::vector<float> in;
    for (int i = 0; i < 4800; ++i) {
        in.push_back(static_cast<float>(std::sin(0.01 * i)) * 0.9f);
    }
    in.push_back(1.0f);
    in.push_back(-1.0f);
    in.push_back(0.0f);
    const auto path = tempPath("roundtrip.wav");
    wtx::writeWav(path, in);
    const auto out = wtx::readWav(path);
    REQUIRE(out.size() == in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        REQUIRE(std::abs(out[i] - in[i]) <= 1.0f / 32767.0f);
    }
}

TEST_CASE("wav: write clamps out-of-range samples") {
    const std::vector<float> in{2.0f, -3.0f};
    const auto path = tempPath("clamp.wav");
    wtx::writeWav(path, in);
    const auto out = wtx::readWav(path);
    REQUIRE(out.size() == 2);
    CHECK(out[0] == 1.0f);
    CHECK(out[1] == -1.0f);
}

TEST_CASE("wav: skips a LIST chunk with odd size") {
    WavSpec s;
    s.listChunk = true;
    const auto path = writeRaw("list.wav", buildWav(s, {0, 16384, -32768, 32767}));
    const auto out = wtx::readWav(path);
    REQUIRE(out.size() == 4);
    CHECK(out[0] == 0.0f);
    CHECK(out[1] == doctest::Approx(0.5).epsilon(0.001));
    CHECK(out[2] == -1.0f);
    CHECK(out[3] == 1.0f);
}

TEST_CASE("wav: rejects unsupported formats with a clear message") {
    WavSpec stereo;
    stereo.channels = 2;
    checkRejected("stereo.wav", buildWav(stereo, {0, 0}), "2 channels");

    WavSpec rate;
    rate.rate = 44100;
    checkRejected("44k.wav", buildWav(rate, {0}), "44100 Hz");

    WavSpec eight;
    eight.bits = 8;
    checkRejected("8bit.wav", buildWav(eight, {0}), "8-bit");

    WavSpec flt;
    flt.format = 3;
    checkRejected("float.wav", buildWav(flt, {0}), "format tag 3");
}

TEST_CASE("wav: rejects truncated and malformed files") {
    auto good = buildWav({}, {1, 2, 3, 4});
    auto cut = good;
    cut.resize(cut.size() - 3); // data chunk shorter than declared
    checkRejected("truncated.wav", cut, "truncated");

    auto headerOnly = good;
    headerOnly.resize(36); // fmt chunk present, data chunk missing
    checkRejected("nodata.wav", headerOnly, "no data");

    checkRejected("tiny.wav", {'R', 'I', 'F', 'F'}, "not a RIFF/WAVE");

    CHECK_THROWS_AS((void)wtx::readWav(tempPath("does-not-exist.wav")), std::runtime_error);
}
