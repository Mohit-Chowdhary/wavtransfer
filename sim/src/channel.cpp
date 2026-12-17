#include "wtsim/channel.hpp"

#include "fft_conv.hpp"
#include "stages.hpp"

#include <cmath>
#include <random>

namespace wt::sim {
namespace {

// Independent, deterministic seed per stage so enabling one stage never shifts another's randomness.
std::uint32_t subSeed(std::uint32_t seed, std::uint32_t stage) {
    std::seed_seq seq{seed, stage, 0x5157u};
    std::uint32_t out = 0;
    seq.generate(&out, &out + 1);
    return out;
}

std::vector<double> gained(std::span<const float> signal, float gain) {
    std::vector<double> x(signal.size());
    for (std::size_t i = 0; i < signal.size(); ++i) {
        x[i] = static_cast<double>(signal[i]) * static_cast<double>(gain);
    }
    return x;
}

void applyFilters(std::vector<double>& x, const ChannelConfig& cfg) {
    detail::lowShelf(x, cfg.lowShelfDb, cfg.lowShelfHz);
    detail::highShelf(x, cfg.highShelfDb, cfg.highShelfHz);
    if (cfg.bandStopDb != 0.0 && cfg.bandStopHiHz > cfg.bandStopLoHz) {
        x = detail::bandStop(x, cfg.bandStopLoHz, cfg.bandStopHiHz, cfg.bandStopDb);
    }
}

// Every stage between gain and offset/AWGN, in the documented order.
std::vector<double> impair(std::vector<double> x, const ChannelConfig& cfg) {
    if (cfg.speedRatio != 1.0) {
        x = detail::resample(x, cfg.speedRatio);
    }
    applyFilters(x, cfg);
    if (cfg.rt60Seconds > 0.0 && !x.empty()) {
        const auto ir = detail::reverbImpulse(cfg.rt60Seconds, cfg.reverbDrrDb, subSeed(cfg.seed, 1));
        x = detail::convolve(x, ir);
    }
    if (cfg.burstPeriodSamples > 0 && cfg.burstLengthSamples > 0) {
        detail::bursts(x, cfg.burstPeriodSamples, cfg.burstLengthSamples, subSeed(cfg.seed, 2));
    }
    return x;
}

double meanPower(std::span<const double> x) {
    if (x.empty()) {
        return 0.0;
    }
    double sum = 0.0;
    for (const double v : x) {
        sum += v * v;
    }
    return sum / static_cast<double>(x.size());
}

void addNoise(std::vector<float>& out, double power, const ChannelConfig& cfg) {
    if ((std::isinf(cfg.snrDb) && cfg.snrDb > 0.0) || power <= 0.0) {
        return;
    }
    const double sigma = std::sqrt(power / std::pow(10.0, cfg.snrDb / 10.0));
    std::mt19937 rng(cfg.seed);
    std::normal_distribution<double> noise(0.0, sigma);
    for (float& s : out) {
        s += static_cast<float>(noise(rng));
    }
}

} // namespace

std::vector<float> apply(std::span<const float> signal, const ChannelConfig& cfg) {
    const std::vector<double> x = impair(gained(signal, cfg.gain), cfg);
    std::vector<float> out(cfg.offsetSamples + x.size(), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) {
        out[cfg.offsetSamples + i] = static_cast<float>(x[i]);
    }
    addNoise(out, meanPower(x), cfg);
    return out;
}

} // namespace wt::sim
