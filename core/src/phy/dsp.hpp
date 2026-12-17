// Private DSP building blocks shared by the modulator and the demodulator. Spec: docs/specs/phy.md.
#pragma once

#include "phy/params.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace wt::phy::detail {

inline constexpr std::size_t kNumChannels = static_cast<std::size_t>(kChannels);

// Number of symbols needed to carry `bits` coded bits (6 per symbol, last one padded).
constexpr std::size_t symbolsFor(std::size_t bits) {
    return (bits + kNumChannels - 1) / kNumChannels;
}

// Linear chirp kChirpStartHz -> kChirpEndHz over kChirpSamples, Tukey(kChirpTukeyAlpha), amp kChirpAmp.
std::vector<float> chirpTemplate();

// Periodic Hann window of `length` samples.
std::vector<double> hannWindow(int length);

// Windowed tone energy E(f) = max of the Goertzel powers at f and f +- Fs/(2W) (phy.md 6.2).
double toneEnergy(std::span<const float> x, std::span<const double> window, double freq);

} // namespace wt::phy::detail
