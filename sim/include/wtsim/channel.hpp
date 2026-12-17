// Channel simulator (test-only). Deterministic per seed. Depends on the standard library only.
// T02: offset, gain, AWGN. T03 adds bursts, reverb, speed mismatch, band tilt.
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace wt::sim {

struct ChannelConfig {
    std::uint32_t seed = 1;
    std::size_t offsetSamples = 0; // noise-only samples prepended (receiver must find the chirp)
    float gain = 1.0f;             // applied to the signal before noise
    // SNR in dB relative to the mean power of the (gained) input signal over its whole length.
    // +infinity = no noise. Noise is also added to the prepended offset samples.
    double snrDb = std::numeric_limits<double>::infinity();
};

std::vector<float> apply(std::span<const float> signal, const ChannelConfig& cfg);

} // namespace wt::sim
