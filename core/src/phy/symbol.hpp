// Per-symbol tone energies and soft values (phy.md 6.2-6.4).
// T02 uses unityCalibration(); T03 fills calibrationFromTraining() with gains, noise floors, erasures.
#pragma once

#include "phy/dsp.hpp"

#include <array>
#include <span>
#include <vector>

namespace wt::phy::detail {

struct ToneEnergies {
    std::array<double, kNumChannels> e0{}; // E(f0) per channel
    std::array<double, kNumChannels> e1{}; // E(f1) per channel
};

// Gains g and noise floors N per tone, plus channel usability (phy.md 6.3).
struct ToneCalibration {
    std::array<double, kNumChannels> g0{};
    std::array<double, kNumChannels> g1{};
    std::array<bool, kNumChannels> usable{};
};

// Measure all 12 tones over one analysis window (W samples, already past the guard).
ToneEnergies measureSymbol(std::span<const float> window, std::span<const double> hann);

// g = 1, N = 0, all channels usable: plain (e1 - e0)/(e1 + e0).
ToneCalibration unityCalibration();

// T0 = all f0, T1 = all f1, T2 = silence. T02: returns unityCalibration() (training ignored).
ToneCalibration calibrationFromTraining(std::span<const ToneEnergies> training);

// Appends kChannels soft values in [-1, 1] (0 = erasure) for one symbol.
void appendSoftValues(const ToneEnergies& e, const ToneCalibration& cal, std::vector<float>& out);

// Adaptive slicer (D-019): per channel (bit i is on channel i % kChannels), over a whole header/body,
// shift soft values by the midpoint of the mean positive and mean negative value. A fade or gain skew
// between the channel's two tones moves that midpoint away from 0. Erasures (0) stay 0.
void removeChannelBias(std::vector<float>& soft);

// Scales each channel's soft values by its reliability (mean magnitude / variance), best channel = 1.
// Called by removeChannelBias.
void weightChannels(std::vector<float>& soft);

} // namespace wt::phy::detail
