// phy module: CPFSK modulator and streaming demodulator (chirp sync, training, Goertzel soft bits).
// Spec: docs/specs/phy.md. Never sees bytes or CRCs: only soft bits (+1 = bit 1, -1 = bit 0).
#pragma once

#include "wavtransfer/wavtransfer.hpp"

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace wt::phy {

struct TxFrame {
    Mode bodyMode = Mode::Fast;
    std::span<const float> headerBits; // kHeaderCodedBits values, sent in ROBUST
    std::span<const float> bodyBits;   // sent in bodyMode
};

// Full transmission: lead-in, per frame [chirp, gap, training, header, body, inter-frame gap],
// trailing silence, fades. Output in [-1, 1] at kSampleRate.
std::vector<float> modulate(std::span<const TxFrame> frames);

// Exact number of samples modulate() produces for one frame (excluding lead-in/trail).
std::size_t frameSamples(Mode bodyMode, std::size_t bodyBits);
// Samples added once per transmission (lead-in + trail).
std::size_t transmissionOverheadSamples();

// Streaming demodulator. Usage (driven by api.cpp):
//   push(samples); while ((e = poll()) != Event::None) {
//     Sync        -> emit SyncFound
//     HeaderReady -> soft = takeSoftBits() (kHeaderCodedBits); parse; then
//                    acceptHeader(mode, bodyBits) or rejectHeader()
//     BodyReady   -> soft = takeSoftBits() (bodyBits values); hand to framing
//   }
class Demodulator {
public:
    enum class Event { None, Sync, HeaderReady, BodyReady };

    Demodulator();
    ~Demodulator();
    Demodulator(Demodulator&&) noexcept;
    Demodulator& operator=(Demodulator&&) noexcept;

    void push(std::span<const float> samples);
    Event poll();
    std::vector<float> takeSoftBits();
    void acceptHeader(Mode bodyMode, std::size_t bodyBits);
    void rejectHeader();
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wt::phy
