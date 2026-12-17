#include "phy/symbol.hpp"

#include <algorithm>
#include <cmath>

namespace wt::phy::detail {

ToneEnergies measureSymbol(std::span<const float> window, std::span<const double> hann) {
    ToneEnergies e;
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        e.e0[k] = toneEnergy(window, hann, kF0[k]);
        e.e1[k] = toneEnergy(window, hann, kF1[k]);
    }
    return e;
}

ToneCalibration unityCalibration() {
    ToneCalibration cal;
    cal.g0.fill(1.0);
    cal.g1.fill(1.0);
    cal.usable.fill(true);
    return cal;
}

// phy.md 6.3 (D-018): g from T0 (all f0) and T1 (all f1). T2 (silence) is not used: under reverb
// it holds the tail of T1 and overstates the noise floor. A channel is dead if its weaker tone is
// more than 20 dB below the median channel (a notch, a dead speaker band).
ToneCalibration calibrationFromTraining(std::span<const ToneEnergies> training) {
    if (training.size() < 2) {
        return unityCalibration();
    }
    ToneCalibration cal;
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        cal.g0[k] = training[0].e0[k];
        cal.g1[k] = training[1].e1[k];
    }
    // A dropout on T0 or T1 leaves that symbol's gains near zero, which would wreck every soft value
    // of the frame. If one training symbol is far weaker than the other, reuse the stronger one's
    // per-channel gains for both tones (assumes f0/f1 of a channel are similar; the adaptive slicer
    // removes the remaining skew).
    double s0 = 0.0;
    double s1 = 0.0;
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        s0 += cal.g0[k];
        s1 += cal.g1[k];
    }
    if (s0 < kDropoutRatio * s1) {
        cal.g0 = cal.g1;
    } else if (s1 < kDropoutRatio * s0) {
        cal.g1 = cal.g0;
    }
    std::array<double, kNumChannels> weaker{};
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        weaker[k] = std::min(cal.g0[k], cal.g1[k]);
    }
    std::array<double, kNumChannels> sorted = weaker;
    std::nth_element(sorted.begin(), sorted.begin() + kNumChannels / 2, sorted.end());
    const double median = sorted[kNumChannels / 2];
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        cal.usable[k] = weaker[k] > 0.0 && weaker[k] >= kDeadChannelRatio * median;
    }
    return cal;
}

void appendSoftValues(const ToneEnergies& e, const ToneCalibration& cal, std::vector<float>& out) {
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        const double e0 = e.e0[k] / cal.g0[k];
        const double e1 = e.e1[k] / cal.g1[k];
        if (!cal.usable[k] || e0 + e1 < kDropoutRatio) {
            out.push_back(0.0f); // erasure
            continue;
        }
        out.push_back(static_cast<float>((e1 - e0) / (e1 + e0 + 1e-12)));
    }
}

void removeChannelBias(std::vector<float>& soft) {
    // Midpoint slicer: bias = (mean of positive values + mean of negative values) / 2. Unlike the plain
    // mean it does not depend on how many 0s vs 1s the channel carried.
    constexpr std::size_t kMinPerSide = 4;
    std::array<double, kNumChannels> posSum{};
    std::array<double, kNumChannels> negSum{};
    std::array<std::size_t, kNumChannels> posN{};
    std::array<std::size_t, kNumChannels> negN{};
    for (std::size_t i = 0; i < soft.size(); ++i) {
        const std::size_t k = i % kNumChannels;
        if (soft[i] > 0.0f) {
            posSum[k] += soft[i];
            ++posN[k];
        } else if (soft[i] < 0.0f) {
            negSum[k] += soft[i];
            ++negN[k];
        }
    }
    std::array<double, kNumChannels> bias{};
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        if (posN[k] >= kMinPerSide && negN[k] >= kMinPerSide) {
            bias[k] =
                0.5 * (posSum[k] / static_cast<double>(posN[k]) + negSum[k] / static_cast<double>(negN[k]));
        }
    }
    for (std::size_t i = 0; i < soft.size(); ++i) {
        if (soft[i] != 0.0f) {
            const double v = static_cast<double>(soft[i]) - bias[i % kNumChannels];
            soft[i] = static_cast<float>(std::clamp(v, -1.0, 1.0));
        }
    }
    weightChannels(soft);
}

void weightChannels(std::vector<float>& soft) {
    // LLR-style reliability (D-022): per channel, values cluster at +-m with spread s; weight m / s^2,
    // normalised so the best channel has weight 1. An echo-smeared channel (small m, large s) then
    // contributes near-erasures instead of confident wrong bits.
    constexpr std::size_t kMinValues = 8;
    constexpr double kVarFloor = 0.01;
    std::array<double, kNumChannels> sum{};
    std::array<double, kNumChannels> sumSq{};
    std::array<std::size_t, kNumChannels> n{};
    for (std::size_t i = 0; i < soft.size(); ++i) {
        if (soft[i] != 0.0f) {
            const double a = std::abs(static_cast<double>(soft[i]));
            sum[i % kNumChannels] += a;
            sumSq[i % kNumChannels] += a * a;
            ++n[i % kNumChannels];
        }
    }
    std::array<double, kNumChannels> w{};
    double best = 0.0;
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        if (n[k] < kMinValues) {
            w[k] = 1.0;
            continue;
        }
        const double m = sum[k] / static_cast<double>(n[k]);
        const double var = std::max(sumSq[k] / static_cast<double>(n[k]) - m * m, 0.0);
        w[k] = m / (var + kVarFloor);
        best = std::max(best, w[k]);
    }
    if (best <= 0.0) {
        return;
    }
    for (std::size_t i = 0; i < soft.size(); ++i) {
        const std::size_t k = i % kNumChannels;
        if (n[k] >= kMinValues) {
            soft[i] = static_cast<float>(static_cast<double>(soft[i]) * w[k] / best);
        }
    }
}

} // namespace wt::phy::detail
