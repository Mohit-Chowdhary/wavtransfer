#include "fft_conv.hpp"
#include "stages.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace wt::sim::detail {
namespace {

struct Biquad {
    double b0, b1, b2, a1, a2; // normalised by a0
};

struct ShelfTerms {
    double a;     // amplitude A = 10^(dB/40)
    double cosw;  // cos(w0)
    double twoSa; // 2 sqrt(A) alpha
};

ShelfTerms shelfTerms(double gainDb, double hz) {
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * std::numbers::pi * hz / kFs;
    const double alpha = std::sin(w0) / 2.0 * std::sqrt(2.0); // S = 1
    return {a, std::cos(w0), 2.0 * std::sqrt(a) * alpha};
}

Biquad lowShelfCoeffs(double gainDb, double hz) {
    const auto [a, c, s] = shelfTerms(gainDb, hz);
    const double a0 = (a + 1) + (a - 1) * c + s;
    return {a * ((a + 1) - (a - 1) * c + s) / a0, 2 * a * ((a - 1) - (a + 1) * c) / a0,
            a * ((a + 1) - (a - 1) * c - s) / a0, -2 * ((a - 1) + (a + 1) * c) / a0,
            ((a + 1) + (a - 1) * c - s) / a0};
}

Biquad highShelfCoeffs(double gainDb, double hz) {
    const auto [a, c, s] = shelfTerms(gainDb, hz);
    const double a0 = (a + 1) - (a - 1) * c + s;
    return {a * ((a + 1) + (a - 1) * c + s) / a0, -2 * a * ((a - 1) + (a + 1) * c) / a0,
            a * ((a + 1) + (a - 1) * c - s) / a0, 2 * ((a - 1) - (a + 1) * c) / a0,
            ((a + 1) - (a - 1) * c - s) / a0};
}

void runBiquad(std::vector<double>& x, const Biquad& f) {
    double z1 = 0.0;
    double z2 = 0.0;
    for (double& v : x) { // transposed direct form II
        const double y = f.b0 * v + z1;
        z1 = f.b1 * v - f.a1 * y + z2;
        z2 = f.b2 * v - f.a2 * y;
        v = y;
    }
}

constexpr std::size_t kStopFft = 8192;
constexpr std::size_t kStopHalf = 2047; // FIR length 2 * kStopHalf + 1

std::vector<double> bandStopKernel(double loHz, double hiHz, double gainDb) {
    // 0.1 dB design margin: window leakage from the pass band would otherwise leave the band centre
    // a hair short of the requested attenuation.
    const double g = std::pow(10.0, (gainDb - 0.1) / 20.0);
    std::vector<double> spectrum(kStopFft, 1.0);
    for (std::size_t k = 0; k < kStopFft; ++k) {
        const std::size_t mirrored = std::min(k, kStopFft - k);
        const double hz = static_cast<double>(mirrored) * kFs / static_cast<double>(kStopFft);
        if (hz >= loHz && hz <= hiHz) {
            spectrum[k] = g;
        }
    }
    const std::vector<double> circ = inverseRealSpectrum(spectrum);
    std::vector<double> h(2 * kStopHalf + 1);
    const double span = static_cast<double>(h.size() - 1);
    for (std::size_t i = 0; i < h.size(); ++i) {
        const double x = 2.0 * std::numbers::pi * static_cast<double>(i) / span;
        const double blackman = 0.42 - 0.5 * std::cos(x) + 0.08 * std::cos(2.0 * x);
        const std::size_t src = (i + kStopFft - kStopHalf) % kStopFft;
        h[i] = circ[src] * blackman;
    }
    return h;
}

} // namespace

void lowShelf(std::vector<double>& x, double gainDb, double hz) {
    if (gainDb != 0.0) {
        runBiquad(x, lowShelfCoeffs(gainDb, hz));
    }
}

void highShelf(std::vector<double>& x, double gainDb, double hz) {
    if (gainDb != 0.0) {
        runBiquad(x, highShelfCoeffs(gainDb, hz));
    }
}

std::vector<double> bandStop(std::span<const double> x, double loHz, double hiHz, double gainDb) {
    const std::vector<double> h = bandStopKernel(loHz, hiHz, gainDb);
    std::vector<double> full = convolve(x, h);
    if (full.empty()) {
        return {x.begin(), x.end()};
    }
    const auto first = full.begin() + static_cast<std::ptrdiff_t>(kStopHalf);
    return {first, first + static_cast<std::ptrdiff_t>(x.size())};
}

} // namespace wt::sim::detail
