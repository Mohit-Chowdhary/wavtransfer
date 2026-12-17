#include "phy/params.hpp"
#include "phy/phy.hpp"
#include "phy_test_util.hpp"

#include <cmath>
#include <doctest.h>
#include <numbers>

using namespace wt::phy;
using wt::Mode;

TEST_CASE("modulate size equals frameSamples + transmissionOverheadSamples") {
    std::mt19937 rng(1);
    CHECK(modulate({}).size() == transmissionOverheadSamples());
    for (Mode mode : {Mode::Fast, Mode::Robust}) {
        for (std::size_t bodyBits :
             {std::size_t{0}, std::size_t{1}, std::size_t{6}, std::size_t{100}, std::size_t{1088}}) {
            const auto frames = std::vector{phytest::randomFrame(rng, mode, bodyBits),
                                            phytest::randomFrame(rng, mode, bodyBits)};
            const std::size_t expected = transmissionOverheadSamples() + 2 * frameSamples(mode, bodyBits);
            CHECK(phytest::modulateFrames(frames).size() == expected);
        }
    }
}

TEST_CASE("frameSamples matches the phy.md reference sizes for a 64-byte frame") {
    CHECK(frameSamples(Mode::Fast, 16 * 68) == 120000);
    // phy.md §5 lists 205 440 for ROBUST, but its own formula gives 31 680 + 182 * 960 = 206 400.
    CHECK(frameSamples(Mode::Robust, 16 * 68) == 207360);
    CHECK(transmissionOverheadSamples() == 4800);
}

TEST_CASE("modulate rejects a header of the wrong size") {
    const std::vector<float> header(10, 1.0f);
    const std::vector<TxFrame> frames{TxFrame{Mode::Fast, header, {}}};
    CHECK_THROWS_AS(modulate(frames), std::invalid_argument);
}

TEST_CASE("output stays in [-1, 1] and starts/ends with silence") {
    std::mt19937 rng(2);
    const auto audio = phytest::modulateFrames(
        {phytest::randomFrame(rng, Mode::Fast, 500), phytest::randomFrame(rng, Mode::Robust, 333)});
    for (float s : audio) {
        REQUIRE(std::abs(s) <= 1.0f);
    }
    for (int i = 0; i < kLeadInSamples; ++i) {
        REQUIRE(audio[static_cast<std::size_t>(i)] == 0.0f);
    }
    CHECK(audio.back() == 0.0f);
}

TEST_CASE("CPFSK body has continuous phase (no jump beyond the pure-tone slope bound)") {
    std::mt19937 rng(3);
    for (Mode mode : {Mode::Fast, Mode::Robust}) {
        const auto frame = phytest::randomFrame(rng, mode, 600);
        const auto audio = phytest::modulateFrames({frame});
        double bound = 0.0;
        for (std::size_t k = 0; k < kF1.size(); ++k) {
            bound += kToneAmp * 2.0 * std::numbers::pi * kF1[k] / kSampleRate;
        }
        const std::size_t headerStart = static_cast<std::size_t>(kLeadInSamples + kChirpSamples +
                                                                 kPostChirpGap + 3 * kRobustTiming.symbol);
        const std::size_t end = audio.size() - static_cast<std::size_t>(kTrailSamples + kInterFrameGap);
        double maxJump = 0.0;
        for (std::size_t i = headerStart + 1; i < end; ++i) {
            maxJump = std::max(maxJump, static_cast<double>(std::abs(audio[i] - audio[i - 1])));
        }
        CHECK(maxJump <= bound + 1e-4);
    }
}
