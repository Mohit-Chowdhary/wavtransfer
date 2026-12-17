// Channel simulator (test-only). Deterministic per seed.
// T02: offset, gain, AWGN. T03: speed mismatch, band tilt, band-stop, reverb, burst dropouts.
//
// Processing order (each stage is off at its default value):
//   gain -> speed (resample) -> band tilt + band-stop -> reverb -> burst dropouts
//   -> prepend offset -> AWGN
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
    float gain = 1.0f;             // applied to the signal first
    // SNR in dB relative to the mean power of the processed signal (after every stage above
    // AWGN, excluding the offset) over its whole length. +infinity = no noise.
    // Noise is also added to the prepended offset samples.
    double snrDb = std::numeric_limits<double>::infinity();

    // Speed mismatch (Doppler + sample-clock drift): out[n] = in(n * speedRatio), band-limited
    // interpolation. 1.0 = off. 1.003 means the receiver hears the signal 0.3 % "fast".
    double speedRatio = 1.0;

    // Cheap-speaker band tilt: RBJ low shelf at lowShelfHz and high shelf at highShelfHz.
    double lowShelfDb = 0.0;
    double lowShelfHz = 400.0;
    double highShelfDb = 0.0;
    double highShelfHz = 6000.0;

    // Band-stop: attenuate [bandStopLoHz, bandStopHiHz] by bandStopDb (e.g. -40). 0 = off.
    double bandStopLoHz = 0.0;
    double bandStopHiHz = 0.0;
    double bandStopDb = 0.0;

    // Reverb: impulse response = direct path (1.0) + exponentially decaying Gaussian noise tail
    // (decay to -60 dB at rt60Seconds), tail scaled so direct-to-reverberant ratio = reverbDrrDb.
    double rt60Seconds = 0.0; // 0 = off
    double reverbDrrDb = 3.0;

    // Burst dropouts: zero burstLengthSamples of signal, on average every burstPeriodSamples
    // (gaps between burst starts uniform in [P/2, 3P/2], random first start). D-020.
    std::size_t burstPeriodSamples = 0; // 0 = off
    std::size_t burstLengthSamples = 0;
};

std::vector<float> apply(std::span<const float> signal, const ChannelConfig& cfg);

// Interference for false-positive tests: a "music-like" signal of nSamples at 48 kHz.
// Random notes (200..8000 Hz, with a few harmonics) changing every 100..300 ms, several voices,
// peak around 0.5. Deterministic per seed.
std::vector<float> musicLikeNoise(std::uint32_t seed, std::size_t nSamples);

} // namespace wt::sim
