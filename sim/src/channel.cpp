#include "wtsim/channel.hpp"

#include <cmath>
#include <random>

namespace wt::sim {
namespace {

double meanPower(std::span<const float> signal, float gain) {
    if (signal.empty()) {
        return 0.0;
    }
    double sum = 0.0;
    for (const float s : signal) {
        const double v = static_cast<double>(s) * static_cast<double>(gain);
        sum += v * v;
    }
    return sum / static_cast<double>(signal.size());
}

} // namespace

std::vector<float> apply(std::span<const float> signal, const ChannelConfig& cfg) {
    std::vector<float> out(cfg.offsetSamples + signal.size(), 0.0f);
    for (std::size_t i = 0; i < signal.size(); ++i) {
        out[cfg.offsetSamples + i] = signal[i] * cfg.gain;
    }

    const double power = meanPower(signal, cfg.gain);
    if (std::isinf(cfg.snrDb) && cfg.snrDb > 0.0) {
        return out;
    }
    if (power <= 0.0) {
        return out;
    }

    const double sigma = std::sqrt(power / std::pow(10.0, cfg.snrDb / 10.0));
    std::mt19937 rng(cfg.seed);
    std::normal_distribution<double> noise(0.0, sigma);
    for (float& s : out) {
        s += static_cast<float>(noise(rng));
    }
    return out;
}

} // namespace wt::sim
