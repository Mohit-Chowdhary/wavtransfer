#include "phy/correlator.hpp"
#include "phy/dsp.hpp"
#include "phy_test_util.hpp"

#include <algorithm>
#include <doctest.h>

using wt::phy::detail::SyncCorrelator;

namespace {

// Max rho over all blocks of `x`, and the chirp-start position where it occurs.
std::pair<float, std::size_t> maxRho(const std::vector<float>& x) {
    SyncCorrelator corr;
    std::vector<float> rho;
    std::pair<float, std::size_t> best{-1.0f, 0};
    for (std::size_t s = 0; s + SyncCorrelator::kBlock <= x.size(); s += SyncCorrelator::outputsPerBlock()) {
        corr.compute(std::span<const float>(x).subspan(s, SyncCorrelator::kBlock), rho);
        const auto it = std::max_element(rho.begin(), rho.end());
        if (*it > best.first) {
            best = {*it, s + static_cast<std::size_t>(it - rho.begin())};
        }
    }
    return best;
}

} // namespace

TEST_CASE("correlator: clean chirp peaks near 1 at its exact start") {
    const auto chirp = wt::phy::detail::chirpTemplate();
    std::vector<float> x(40000, 0.0f);
    std::copy(chirp.begin(), chirp.end(), x.begin() + 13000);
    const auto [peak, pos] = maxRho(x);
    MESSAGE("clean chirp rho peak = " << peak);
    CHECK(peak > 0.99f);
    CHECK(pos == 13000);
}

TEST_CASE("correlator: modulated first frame peaks well above threshold") {
    std::mt19937 rng(5);
    const auto audio = phytest::modulateFrames({phytest::randomFrame(rng, wt::Mode::Fast, 300)});
    const auto [peak, pos] = maxRho(audio);
    MESSAGE("modulated frame rho peak = " << peak << " at " << pos);
    CHECK(peak > 0.9f);
    CHECK(pos == static_cast<std::size_t>(wt::phy::kLeadInSamples));
}

TEST_CASE("correlator: white noise stays far below the sync threshold") {
    std::mt19937 rng(21);
    const auto noise = phytest::channel({}, 480000, 1.0f, 0.1f, rng);
    const auto [peak, pos] = maxRho(noise);
    MESSAGE("max rho on 10 s white noise = " << peak);
    CHECK(peak < 0.5 * wt::phy::kSyncThreshold);
}
