#include "phy/params.hpp"
#include "phy/phy.hpp"
#include "phy_test_util.hpp"

#include <doctest.h>

using namespace wt::phy;
using wt::Mode;

namespace {

std::function<std::size_t()> fixedChunk(std::size_t n) {
    return [n] { return n; };
}

std::vector<phytest::FrameBits> randomFrames(std::mt19937& rng, Mode mode) {
    std::uniform_int_distribution<std::size_t> count(1, 3);
    std::uniform_int_distribution<std::size_t> len(1, 64);
    std::vector<phytest::FrameBits> frames;
    const std::size_t n = count(rng);
    for (std::size_t i = 0; i < n; ++i) {
        frames.push_back(phytest::randomFrame(rng, mode, 16 * (len(rng) + 4)));
    }
    return frames;
}

void checkDecoded(const phytest::RxLog& log, const std::vector<phytest::FrameBits>& frames) {
    REQUIRE(log.syncs == static_cast<int>(frames.size()));
    REQUIRE(log.headers.size() == frames.size());
    REQUIRE(log.bodies.size() == frames.size());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        CHECK(log.headers[i].size() == kHeaderCodedBits);
        CHECK(phytest::signsMatch(log.headers[i], frames[i].header));
        CHECK(phytest::signsMatch(log.bodies[i], frames[i].body));
    }
}

} // namespace

TEST_CASE("round trip: random frames, offset, gain and light noise, both modes") {
    std::mt19937 rng(42);
    std::uniform_int_distribution<std::size_t> offset(0, 48000);
    std::uniform_real_distribution<float> gain(0.05f, 1.0f);
    for (int trial = 0; trial < 6; ++trial) {
        const Mode mode = trial % 2 == 0 ? Mode::Fast : Mode::Robust;
        CAPTURE(trial);
        const auto frames = randomFrames(rng, mode);
        const float sigma = trial % 3 == 0 ? 0.0f : 0.003f;
        const auto rx = phytest::channel(phytest::modulateFrames(frames), offset(rng), gain(rng), sigma, rng);
        checkDecoded(phytest::receive(rx, phytest::acceptAll(frames), fixedChunk(1024)), frames);
    }
}

TEST_CASE("random chunk sizes give soft values identical to a single push") {
    std::mt19937 rng(7);
    const auto frames =
        std::vector{phytest::randomFrame(rng, Mode::Fast, 200), phytest::randomFrame(rng, Mode::Robust, 97)};
    const auto rx = phytest::channel(phytest::modulateFrames(frames), 12345, 0.3f, 0.002f, rng);
    const auto whole = phytest::receive(rx, phytest::acceptAll(frames), fixedChunk(rx.size()));
    std::uniform_int_distribution<std::size_t> size(1, 5000);
    const auto pieces = phytest::receive(rx, phytest::acceptAll(frames), [&] { return size(rng); });
    checkDecoded(whole, frames);
    CHECK(pieces.syncs == whole.syncs);
    CHECK(pieces.headers == whole.headers);
    CHECK(pieces.bodies == whole.bodies);
    const auto single = phytest::receive(rx, phytest::acceptAll(frames), fixedChunk(1));
    CHECK(single.headers == whole.headers);
    CHECK(single.bodies == whole.bodies);
}

TEST_CASE("rejectHeader returns to search and the next frame is still found") {
    std::mt19937 rng(9);
    const auto frames =
        std::vector{phytest::randomFrame(rng, Mode::Fast, 300), phytest::randomFrame(rng, Mode::Fast, 160)};
    const auto rx = phytest::channel(phytest::modulateFrames(frames), 500, 0.5f, 0.002f, rng);
    const auto rejectFirst = [&frames](std::size_t i, Mode& mode, std::size_t& bits) {
        mode = frames[1].mode;
        bits = frames[1].body.size();
        return i != 0;
    };
    const auto log = phytest::receive(rx, rejectFirst, fixedChunk(2048));
    REQUIRE(log.syncs == 2);
    REQUIRE(log.headers.size() == 2);
    REQUIRE(log.bodies.size() == 1);
    CHECK(phytest::signsMatch(log.headers[1], frames[1].header));
    CHECK(phytest::signsMatch(log.bodies[0], frames[1].body));
}

TEST_CASE("an empty body yields BodyReady with no soft bits") {
    std::mt19937 rng(11);
    const auto frames = std::vector{phytest::randomFrame(rng, Mode::Robust, 0)};
    const auto rx = phytest::channel(phytest::modulateFrames(frames), 0, 1.0f, 0.0f, rng);
    const auto log = phytest::receive(rx, phytest::acceptAll(frames), fixedChunk(4096));
    REQUIRE(log.bodies.size() == 1);
    CHECK(log.bodies[0].empty());
}

TEST_CASE("10 s of white noise produce no Sync") {
    std::mt19937 rng(13);
    const std::vector<float> nothing;
    const auto noise = phytest::channel(nothing, 480000, 1.0f, 0.1f, rng);
    const auto log = phytest::receive(noise, phytest::acceptAll({}), fixedChunk(4800));
    CHECK(log.syncs == 0);
}

TEST_CASE("digital silence produces no Sync, and acceptHeader without a header throws") {
    const std::vector<float> silence(200000, 0.0f);
    Demodulator demod;
    demod.push(silence);
    CHECK(demod.poll() == Demodulator::Event::None);
    CHECK_THROWS_AS(demod.acceptHeader(Mode::Fast, 10), std::logic_error);
    CHECK_THROWS_AS(demod.rejectHeader(), std::logic_error);
}

TEST_CASE("reset discards a half-received frame") {
    std::mt19937 rng(17);
    const auto frames = std::vector{phytest::randomFrame(rng, Mode::Fast, 120)};
    const auto rx = phytest::modulateFrames(frames);
    Demodulator demod;
    demod.push(std::span<const float>(rx).first(rx.size() / 2));
    demod.reset();
    CHECK(demod.poll() == Demodulator::Event::None);
    demod.push(rx);
    phytest::RxLog log;
    phytest::drain(demod, log, phytest::acceptAll(frames));
    CHECK(log.bodies.size() == 1);
}
