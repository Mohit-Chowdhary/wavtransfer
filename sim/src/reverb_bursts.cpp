#include "stages.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace wt::sim::detail {

std::vector<double> reverbImpulse(double rt60Seconds, double drrDb, std::uint32_t seed) {
    const auto len = std::max<std::size_t>(2, static_cast<std::size_t>(std::lround(rt60Seconds * kFs)));
    std::vector<double> h(len, 0.0);
    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    const double decayPerSample = std::log(1000.0) / (rt60Seconds * kFs); // amplitude -60 dB at rt60
    double tailEnergy = 0.0;
    for (std::size_t n = 1; n < len; ++n) {
        h[n] = gauss(rng) * std::exp(-decayPerSample * static_cast<double>(n));
        tailEnergy += h[n] * h[n];
    }
    const double scale = std::sqrt(std::pow(10.0, -drrDb / 10.0) / tailEnergy);
    for (std::size_t n = 1; n < len; ++n) {
        h[n] *= scale;
    }
    h[0] = 1.0;
    return h;
}

// Bursts start on average every `period` samples: gaps between burst starts are uniform in
// [period/2, 3*period/2] (D-020: strictly periodic bursts can lock onto the carousel period and hit
// the same bits of every copy, which real dropouts do not do).
void bursts(std::vector<double>& x, std::size_t period, std::size_t length, std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<std::size_t> first(0, period - 1);
    std::uniform_int_distribution<std::size_t> gap(period / 2, period + period / 2);
    for (std::size_t start = first(rng); start < x.size(); start += std::max(gap(rng), length + 1)) {
        const std::size_t end = std::min(x.size(), start + length);
        std::fill(x.begin() + static_cast<std::ptrdiff_t>(start),
                  x.begin() + static_cast<std::ptrdiff_t>(end), 0.0);
    }
}

} // namespace wt::sim::detail
