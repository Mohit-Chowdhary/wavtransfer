// Transmit side: lead-in, chirp, training, CPFSK header/body, gaps, fades (phy.md sections 4-5).
#include "phy/dsp.hpp"
#include "phy/phy.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace wt::phy {
namespace {

using detail::kNumChannels;
using detail::symbolsFor;

constexpr double kTwoPi = 2.0 * std::numbers::pi;

// Six continuous-phase tone generators. Phases persist across symbols; reset() once per frame.
class ToneBank {
public:
    void reset() { phase_.fill(0.0); }
    // bits[k] > 0 -> f1 on channel k, otherwise (or missing: padding) f0.
    void appendSymbol(std::span<const float> bits, int samples, std::vector<float>& out);

private:
    std::array<double, kNumChannels> phase_{};
};

void ToneBank::appendSymbol(std::span<const float> bits, int samples, std::vector<float>& out) {
    std::array<double, kNumChannels> step{};
    for (std::size_t k = 0; k < kNumChannels; ++k) {
        const bool one = k < bits.size() && bits[k] > 0.0f;
        step[k] = kTwoPi * (one ? kF1[k] : kF0[k]) / kSampleRate;
    }
    for (int n = 0; n < samples; ++n) {
        double sum = 0.0;
        for (std::size_t k = 0; k < kNumChannels; ++k) {
            sum += std::sin(phase_[k]);
            phase_[k] = std::fmod(phase_[k] + step[k], kTwoPi);
        }
        out.push_back(static_cast<float>(kToneAmp * sum));
    }
}

void appendSilence(std::size_t n, std::vector<float>& out) {
    out.insert(out.end(), n, 0.0f);
}

void appendBits(std::span<const float> bits, Mode mode, ToneBank& bank, std::vector<float>& out) {
    const std::size_t symbols = symbolsFor(bits.size());
    for (std::size_t s = 0; s < symbols; ++s) {
        const std::size_t first = s * kNumChannels;
        const std::size_t count = std::min(kNumChannels, bits.size() - first);
        bank.appendSymbol(bits.subspan(first, count), timing(mode).symbol, out);
    }
}

void appendTraining(ToneBank& bank, std::vector<float>& out) {
    constexpr std::array<float, kNumChannels> allZero = {-1, -1, -1, -1, -1, -1};
    constexpr std::array<float, kNumChannels> allOne = {1, 1, 1, 1, 1, 1};
    bank.appendSymbol(allZero, kRobustTiming.symbol, out);
    bank.appendSymbol(allOne, kRobustTiming.symbol, out);
    appendSilence(static_cast<std::size_t>(kRobustTiming.symbol), out);
}

// Appends everything up to the end of the body; the inter-frame gap is added by the caller.
void appendFrameAudible(const TxFrame& frame, const std::vector<float>& chirp, std::vector<float>& out) {
    if (frame.headerBits.size() != kHeaderCodedBits) {
        throw std::invalid_argument("phy::modulate: header must have kHeaderCodedBits bits");
    }
    out.insert(out.end(), chirp.begin(), chirp.end());
    appendSilence(static_cast<std::size_t>(kPostChirpGap), out);
    ToneBank bank;
    appendTraining(bank, out);
    appendBits(frame.headerBits, Mode::Robust, bank, out);
    appendBits(frame.bodyBits, frame.bodyMode, bank, out);
}

// Raised-cosine fade over kFadeSamples starting at `start`; rising = fade-in.
void applyFade(std::vector<float>& out, std::size_t start, bool rising) {
    const auto len = static_cast<std::size_t>(kFadeSamples);
    for (std::size_t n = 0; n < len && start + n < out.size(); ++n) {
        const double ramp =
            0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(n) / static_cast<double>(len));
        const double gain = rising ? ramp : 1.0 - ramp;
        out[start + n] = static_cast<float>(out[start + n] * gain);
    }
}

} // namespace

std::size_t frameSamples(Mode bodyMode, std::size_t bodyBits) {
    const auto robust = static_cast<std::size_t>(kRobustTiming.symbol);
    const auto body = static_cast<std::size_t>(timing(bodyMode).symbol);
    const std::size_t fixed = static_cast<std::size_t>(kChirpSamples + kPostChirpGap + kInterFrameGap) +
                              static_cast<std::size_t>(kTrainingSymbols) * robust +
                              symbolsFor(kHeaderCodedBits) * robust;
    return fixed + symbolsFor(bodyBits) * body;
}

std::size_t transmissionOverheadSamples() {
    return static_cast<std::size_t>(kLeadInSamples + kTrailSamples);
}

std::vector<float> modulate(std::span<const TxFrame> frames) {
    const std::vector<float> chirp = detail::chirpTemplate();
    std::vector<float> out;
    appendSilence(static_cast<std::size_t>(kLeadInSamples), out);
    std::size_t audibleEnd = out.size();
    for (const TxFrame& frame : frames) {
        appendFrameAudible(frame, chirp, out);
        audibleEnd = out.size();
        appendSilence(static_cast<std::size_t>(kInterFrameGap), out);
    }
    appendSilence(static_cast<std::size_t>(kTrailSamples), out);
    if (!frames.empty()) {
        applyFade(out, static_cast<std::size_t>(kLeadInSamples), true);
        applyFade(out, audibleEnd - static_cast<std::size_t>(kFadeSamples), false);
    }
    return out;
}

} // namespace wt::phy
