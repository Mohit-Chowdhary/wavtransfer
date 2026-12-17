// Individual impairment stages of wt::sim::apply (see channel.hpp for the order and semantics).
// All work on double samples at 48 kHz.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wt::sim::detail {

inline constexpr double kFs = 48000.0;

// out[n] = in(n * ratio), windowed-sinc (Kaiser, 32 taps) interpolation; zero outside the input.
std::vector<double> resample(std::span<const double> in, double ratio);

// RBJ cookbook shelving biquads (S = 1), applied in place. gainDb 0 = no-op.
void lowShelf(std::vector<double>& x, double gainDb, double hz);
void highShelf(std::vector<double>& x, double gainDb, double hz);

// Linear-phase FIR that scales [loHz, hiHz] by gainDb; output aligned with the input (same length).
std::vector<double> bandStop(std::span<const double> x, double loHz, double hiHz, double gainDb);

// Reverb impulse response: 1.0 then a Gaussian tail decaying 60 dB over rt60, length rt60 * Fs.
std::vector<double> reverbImpulse(double rt60Seconds, double drrDb, std::uint32_t seed);

// Zeroes `length` samples every `period` samples, starting at a random phase in [0, period).
void bursts(std::vector<double>& x, std::size_t period, std::size_t length, std::uint32_t seed);

} // namespace wt::sim::detail
