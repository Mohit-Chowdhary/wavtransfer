// FFT helpers for the channel simulator (kissfft, float precision).
#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace wt::sim::detail {

// Full linear convolution, length x.size() + h.size() - 1 (empty if either is empty).
// Overlap-add with two real blocks packed into one complex FFT.
std::vector<double> convolve(std::span<const double> x, std::span<const double> h);

// Inverse DFT of a real, even spectrum given on bins 0..n-1 (n = spectrum.size()).
// Returns the real part (length n), time index 0 at element 0.
std::vector<double> inverseRealSpectrum(std::span<const double> spectrum);

} // namespace wt::sim::detail
