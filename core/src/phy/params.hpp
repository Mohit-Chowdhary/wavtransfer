// PHY constants. Spec: docs/specs/phy.md. Values here MUST match the spec tables.
#pragma once

#include "wavtransfer/wavtransfer.hpp"

#include <array>
#include <cstddef>

namespace wt::phy {

// --- Global (phy.md section 1) ---
inline constexpr int kSampleRate = wt::kSampleRate;
inline constexpr int kChannels = 6;
inline constexpr int kBitsPerSymbol = kChannels;
inline constexpr float kToneAmp = 0.15f;
inline constexpr float kChirpAmp = 0.8f;

// --- Band plan (phy.md section 2): f0 = 1500 + 1250k (bit 0), f1 = f0 + 500 (bit 1) ---
inline constexpr std::array<double, kChannels> kF0 = {1500.0, 2750.0, 4000.0, 5250.0, 6500.0, 7750.0};
inline constexpr std::array<double, kChannels> kF1 = {2000.0, 3250.0, 4500.0, 5750.0, 7000.0, 8250.0};

// --- Mode timing (phy.md section 3), in samples ---
struct ModeTiming {
    int symbol; // Ts
    int guard;  // G, at symbol start, ignored by the receiver
    int window; // W, analysis window = symbol - guard
};
inline constexpr ModeTiming kFastTiming{480, 96, 384};
inline constexpr ModeTiming kRobustTiming{960, 192, 768};

constexpr const ModeTiming& timing(Mode m) {
    return m == Mode::Fast ? kFastTiming : kRobustTiming;
}

// --- Frame on air (phy.md section 5), in samples ---
inline constexpr int kLeadInSamples = 2400; // before the first frame
inline constexpr int kTrailSamples = 2400;  // after the last frame
inline constexpr int kChirpSamples = 4800;  // 100 ms
inline constexpr double kChirpStartHz = 1000.0;
inline constexpr double kChirpEndHz = 9000.0;
inline constexpr double kChirpTukeyAlpha = 0.1;
inline constexpr int kPostChirpGap = 480;            // silence after the chirp
inline constexpr int kTrainingSymbols = 3;           // T0 all f0, T1 all f1, T2 silence (ROBUST timing)
inline constexpr int kInterFrameGap = 2400;          // silence after each frame
inline constexpr int kFadeSamples = 480;             // raised-cosine fade at transmission start/end
inline constexpr std::size_t kHeaderCodedBits = 136; // 8 header bytes -> 17 codewords (D-019)

// --- Receiver tunables (phy.md section 7) ---
inline constexpr double kSyncThreshold = 0.25;
inline constexpr int kSyncRefineSamples = 480; // after threshold crossing, search this long for the max
// Erasures (phy.md 6.3-6.4 as revised by D-018), relative to the training gains, NOT to a
// measured noise floor (the silent training symbol is full of reverb tail):
//  - channel dead: min(g0, g1) < kDeadChannelRatio * median over channels of min(g0, g1)  (-20 dB)
//  - symbol dropout: e0/g0 + e1/g1 < kDropoutRatio                                        (-10 dB)
inline constexpr double kDeadChannelRatio = 0.01;
inline constexpr double kDropoutRatio = 0.1;

// --- Symbol timing tracking (phy.md 6.5a; D-017) ---
// Each window is centred in its symbol (G/2 slack each side). Early/late probes at +-G/2 drive a
// second-order loop: phase gain kTrackAlpha (fraction of the timing error corrected per symbol) and
// frequency gain kTrackBeta (speed-ratio learning rate). Speed estimate is clamped to +-kTrackMaxRatio.
inline constexpr double kTrackAlpha = 0.3;
inline constexpr double kTrackBeta = 0.02;
inline constexpr double kTrackMaxRatio = 0.01;

} // namespace wt::phy
