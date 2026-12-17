#include "wtsim/channel.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace wt::sim {
namespace {

constexpr double kFs = 48000.0;
constexpr int kVoices = 4;
constexpr int kHarmonics = 3;
constexpr double kRampSeconds = 0.005; // attack/release, avoids clicks between notes
constexpr double kPeak = 0.5;

struct Note {
    std::size_t start;
    std::size_t length;
    double hz;
    double amplitude;
};

Note randomNote(std::mt19937& rng, std::size_t start) {
    std::uniform_real_distribution<double> seconds(0.1, 0.3);
    std::uniform_real_distribution<double> logHz(std::log(200.0), std::log(8000.0));
    std::uniform_real_distribution<double> amp(0.5, 1.0);
    const auto length = static_cast<std::size_t>(seconds(rng) * kFs);
    return {start, length, std::exp(logHz(rng)), amp(rng)};
}

double envelope(std::size_t i, std::size_t length) {
    const double ramp = kRampSeconds * kFs;
    const double fromEdge = static_cast<double>(std::min(i, length - 1 - i));
    return std::min(1.0, fromEdge / ramp);
}

void renderNote(std::vector<double>& mix, const Note& note) {
    const std::size_t end = std::min(mix.size(), note.start + note.length);
    for (std::size_t n = note.start; n < end; ++n) {
        const double t = static_cast<double>(n - note.start) / kFs;
        double v = 0.0;
        for (int h = 1; h <= kHarmonics; ++h) {
            const double hz = note.hz * h;
            if (hz < kFs / 2.0) {
                v += std::sin(2.0 * std::numbers::pi * hz * t) / static_cast<double>(1 << (h - 1));
            }
        }
        mix[n] += note.amplitude * envelope(n - note.start, note.length) * v;
    }
}

} // namespace

std::vector<float> musicLikeNoise(std::uint32_t seed, std::size_t nSamples) {
    std::vector<double> mix(nSamples, 0.0);
    std::mt19937 rng(seed);
    for (int voice = 0; voice < kVoices; ++voice) {
        for (std::size_t start = 0; start < nSamples;) {
            const Note note = randomNote(rng, start);
            renderNote(mix, note);
            start += note.length;
        }
    }
    double peak = 0.0;
    for (const double v : mix) {
        peak = std::max(peak, std::abs(v));
    }
    const double scale = peak > 0.0 ? kPeak / peak : 0.0;
    std::vector<float> out(nSamples);
    std::transform(mix.begin(), mix.end(), out.begin(),
                   [scale](double v) { return static_cast<float>(v * scale); });
    return out;
}

} // namespace wt::sim
