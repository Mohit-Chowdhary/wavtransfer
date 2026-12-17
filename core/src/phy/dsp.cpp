#include "phy/dsp.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace wt::phy::detail {
namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

double tukey(int i, int n) {
    const double edge = kChirpTukeyAlpha * static_cast<double>(n - 1) / 2.0;
    const double fromEnd = static_cast<double>(n - 1 - i);
    const double fromStart = static_cast<double>(i);
    if (fromStart < edge) {
        return 0.5 * (1.0 - std::cos(std::numbers::pi * fromStart / edge));
    }
    if (fromEnd < edge) {
        return 0.5 * (1.0 - std::cos(std::numbers::pi * fromEnd / edge));
    }
    return 1.0;
}

double goertzelPower(std::span<const float> x, std::span<const double> window, double freq) {
    const double coeff = 2.0 * std::cos(kTwoPi * freq / kSampleRate);
    double s1 = 0.0;
    double s2 = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n) {
        const double s0 = static_cast<double>(x[n]) * window[n] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

} // namespace

std::vector<float> chirpTemplate() {
    const double duration = static_cast<double>(kChirpSamples) / kSampleRate;
    const double sweepRate = (kChirpEndHz - kChirpStartHz) / duration;
    std::vector<float> out(static_cast<std::size_t>(kChirpSamples));
    for (int i = 0; i < kChirpSamples; ++i) {
        const double t = static_cast<double>(i) / kSampleRate;
        const double phase = kTwoPi * (kChirpStartHz * t + 0.5 * sweepRate * t * t);
        out[static_cast<std::size_t>(i)] =
            static_cast<float>(kChirpAmp * tukey(i, kChirpSamples) * std::sin(phase));
    }
    return out;
}

std::vector<double> hannWindow(int length) {
    std::vector<double> w(static_cast<std::size_t>(length));
    for (int n = 0; n < length; ++n) {
        w[static_cast<std::size_t>(n)] = 0.5 - 0.5 * std::cos(kTwoPi * n / length);
    }
    return w;
}

double toneEnergy(std::span<const float> x, std::span<const double> window, double freq) {
    const double delta = static_cast<double>(kSampleRate) / (2.0 * static_cast<double>(x.size()));
    return std::max({goertzelPower(x, window, freq), goertzelPower(x, window, freq - delta),
                     goertzelPower(x, window, freq + delta)});
}

} // namespace wt::phy::detail
