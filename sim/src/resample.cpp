#include "stages.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace wt::sim::detail {
namespace {

constexpr int kHalfTaps = 16;      // 32-tap kernel
constexpr int kPhases = 512;       // fractional-delay table resolution
constexpr double kBeta = 8.0;      // Kaiser beta (~80 dB stop band)
constexpr double kCutoff = 0.4167; // cycles/sample (20 kHz at 48 kHz), before ratio scaling

double besselI0(double x) {
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 40; ++k) {
        const double f = x / (2.0 * k);
        term *= f * f;
        sum += term;
    }
    return sum;
}

double kernel(double t, double cutoff) {
    const double r = t / kHalfTaps;
    if (std::abs(r) >= 1.0) {
        return 0.0;
    }
    const double window = besselI0(kBeta * std::sqrt(1.0 - r * r)) / besselI0(kBeta);
    const double arg = 2.0 * cutoff * t;
    const double sinc =
        std::abs(arg) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * arg) / (std::numbers::pi * arg);
    return 2.0 * cutoff * sinc * window;
}

// table[p][k]: weight of in[i0 - kHalfTaps + 1 + k] for fractional position p / kPhases.
using Table = std::vector<std::array<double, 2 * kHalfTaps>>;

Table buildTable(double cutoff) {
    Table table(kPhases + 1);
    for (std::size_t p = 0; p <= kPhases; ++p) {
        const double frac = static_cast<double>(p) / kPhases;
        for (int k = 0; k < 2 * kHalfTaps; ++k) {
            const double t = static_cast<double>(k - kHalfTaps + 1) - frac;
            table[p][static_cast<std::size_t>(k)] = kernel(t, cutoff);
        }
    }
    return table;
}

double interpolate(std::span<const double> in, const Table& table, double pos) {
    const double base = std::floor(pos);
    const double phase = (pos - base) * kPhases;
    const auto p = static_cast<std::size_t>(phase);
    const double mix = phase - static_cast<double>(p);
    const auto& w0 = table[p];
    const auto& w1 = table[std::min<std::size_t>(p + 1, kPhases)];
    const auto first = static_cast<long long>(base) - kHalfTaps + 1;
    double acc = 0.0;
    for (int k = 0; k < 2 * kHalfTaps; ++k) {
        const long long i = first + k;
        if (i < 0 || i >= static_cast<long long>(in.size())) {
            continue;
        }
        const auto kk = static_cast<std::size_t>(k);
        acc += in[static_cast<std::size_t>(i)] * (w0[kk] + mix * (w1[kk] - w0[kk]));
    }
    return acc;
}

} // namespace

std::vector<double> resample(std::span<const double> in, double ratio) {
    if (in.empty() || ratio <= 0.0) {
        return {};
    }
    const Table table = buildTable(kCutoff * std::min(1.0, 1.0 / ratio));
    const auto n = static_cast<std::size_t>(std::floor(static_cast<double>(in.size() - 1) / ratio)) + 1;
    std::vector<double> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = interpolate(in, table, static_cast<double>(i) * ratio);
    }
    return out;
}

} // namespace wt::sim::detail
