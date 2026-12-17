#include "phy/symbol.hpp"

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

ToneCalibration calibrationFromTraining(std::span<const ToneEnergies> /*training*/) {
    return unityCalibration(); // T03: g from T0/T1, N from T2, usable = g > kErasureFactor * N.
}

void appendSoftValues(const ToneEnergies& e, const ToneCalibration& cal, std::vector<float>& out) {
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        const bool belowNoise = e.e0[k] < kErasureFactor * cal.n0[k] && e.e1[k] < kErasureFactor * cal.n1[k];
        if (!cal.usable[k] || belowNoise) {
            out.push_back(0.0f);
            continue;
        }
        const double e0 = e.e0[k] / cal.g0[k];
        const double e1 = e.e1[k] / cal.g1[k];
        out.push_back(static_cast<float>((e1 - e0) / (e1 + e0 + 1e-12)));
    }
}

} // namespace wt::phy::detail
