#include "phy/params.hpp"

#include <cmath>
#include <doctest.h>

using namespace wt::phy;

TEST_CASE("every tone is an integer multiple of 125 Hz") {
    for (int k = 0; k < kChannels; ++k) {
        CHECK(std::fmod(kF0[static_cast<std::size_t>(k)], 125.0) == 0.0);
        CHECK(std::fmod(kF1[static_cast<std::size_t>(k)], 125.0) == 0.0);
    }
}

TEST_CASE("band plan: f1 = f0 + 500 and channel bands do not overlap") {
    for (std::size_t k = 0; k < kF0.size(); ++k) {
        CHECK(kF1[k] - kF0[k] == 500.0);
        if (k + 1 < kF0.size()) {
            CHECK(kF0[k + 1] - kF1[k] == 750.0); // guard band
        }
    }
}

TEST_CASE("analysis windows give 125 Hz (FAST) and 62.5 Hz (ROBUST) resolution") {
    CHECK(kFastTiming.window * 125 == kSampleRate);
    CHECK(kRobustTiming.window * 62.5 == static_cast<double>(kSampleRate));
    CHECK(kFastTiming.symbol == kFastTiming.guard + kFastTiming.window);
    CHECK(kRobustTiming.symbol == kRobustTiming.guard + kRobustTiming.window);
    CHECK(&timing(wt::Mode::Fast) == &kFastTiming);
    CHECK(&timing(wt::Mode::Robust) == &kRobustTiming);
}

TEST_CASE("tones complete whole cycles in both analysis windows") {
    for (std::size_t k = 0; k < kF0.size(); ++k) {
        for (double f : {kF0[k], kF1[k]}) {
            const double cyclesFast = f * kFastTiming.window / kSampleRate;
            const double cyclesRobust = f * kRobustTiming.window / kSampleRate;
            CHECK(cyclesFast == std::floor(cyclesFast));
            CHECK(cyclesRobust == std::floor(cyclesRobust));
        }
    }
}
