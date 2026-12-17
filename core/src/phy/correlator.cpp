#include "phy/correlator.hpp"

#include "kiss_fft.h"
#include "phy/dsp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace wt::phy::detail {
namespace {

constexpr auto kTemplateLen = static_cast<std::size_t>(kChirpSamples);
// Mean-square floor for ||x_t||^2 (about -80 dBFS RMS): avoids dividing by ~0 in digital silence.
constexpr double kEnergyFloorPerSample = 1e-8;

struct FftFree {
    void operator()(kiss_fft_state* cfg) const { kiss_fft_free(cfg); }
};
using FftPtr = std::unique_ptr<kiss_fft_state, FftFree>;

FftPtr makeFft(bool inverse) {
    FftPtr cfg(kiss_fft_alloc(static_cast<int>(SyncCorrelator::kBlock), inverse ? 1 : 0, nullptr, nullptr));
    if (!cfg) {
        throw std::bad_alloc();
    }
    return cfg;
}

} // namespace

struct SyncCorrelator::Impl {
    FftPtr fwd = makeFft(false);
    FftPtr inv = makeFft(true);
    std::vector<kiss_fft_cpx> templateSpec = std::vector<kiss_fft_cpx>(kBlock);
    std::vector<kiss_fft_cpx> time = std::vector<kiss_fft_cpx>(kBlock);
    std::vector<kiss_fft_cpx> spec = std::vector<kiss_fft_cpx>(kBlock);
    std::vector<double> prefix = std::vector<double>(kBlock + 1);
    double templateNorm = 0.0;

    Impl();
    void correlate(std::span<const float> segment);
    void prefixEnergy(std::span<const float> segment);
};

SyncCorrelator::Impl::Impl() {
    const std::vector<float> chirp = chirpTemplate();
    double energy = 0.0;
    std::fill(time.begin(), time.end(), kiss_fft_cpx{0.0f, 0.0f});
    for (std::size_t i = 0; i < chirp.size(); ++i) {
        time[i].r = chirp[i];
        energy += static_cast<double>(chirp[i]) * chirp[i];
    }
    templateNorm = std::sqrt(energy);
    kiss_fft(fwd.get(), time.data(), templateSpec.data());
}

// time[j].r * kBlock = sum_m x[j+m] c[m] (valid without wrap for j <= kBlock - kTemplateLen).
void SyncCorrelator::Impl::correlate(std::span<const float> segment) {
    for (std::size_t i = 0; i < kBlock; ++i) {
        time[i] = kiss_fft_cpx{segment[i], 0.0f};
    }
    kiss_fft(fwd.get(), time.data(), spec.data());
    for (std::size_t i = 0; i < kBlock; ++i) {
        const kiss_fft_cpx a = spec[i];
        const kiss_fft_cpx c = templateSpec[i];
        spec[i] = kiss_fft_cpx{a.r * c.r + a.i * c.i, a.i * c.r - a.r * c.i}; // a * conj(c)
    }
    kiss_fft(inv.get(), spec.data(), time.data());
}

void SyncCorrelator::Impl::prefixEnergy(std::span<const float> segment) {
    prefix[0] = 0.0;
    for (std::size_t i = 0; i < kBlock; ++i) {
        prefix[i + 1] = prefix[i] + static_cast<double>(segment[i]) * segment[i];
    }
}

SyncCorrelator::SyncCorrelator() : impl_(std::make_unique<Impl>()) {}
SyncCorrelator::~SyncCorrelator() = default;
SyncCorrelator::SyncCorrelator(SyncCorrelator&&) noexcept = default;
SyncCorrelator& SyncCorrelator::operator=(SyncCorrelator&&) noexcept = default;

std::size_t SyncCorrelator::outputsPerBlock() {
    return kBlock - kTemplateLen + 1;
}

void SyncCorrelator::compute(std::span<const float> segment, std::vector<float>& rho) {
    if (segment.size() != kBlock) {
        throw std::invalid_argument("SyncCorrelator::compute: segment must be kBlock samples");
    }
    impl_->correlate(segment);
    impl_->prefixEnergy(segment);
    const double floor = kEnergyFloorPerSample * static_cast<double>(kTemplateLen);
    const double scale = 1.0 / static_cast<double>(kBlock);
    rho.resize(outputsPerBlock());
    for (std::size_t j = 0; j < rho.size(); ++j) {
        const double energy = std::max(impl_->prefix[j + kTemplateLen] - impl_->prefix[j], floor);
        const double dot = static_cast<double>(impl_->time[j].r) * scale;
        rho[j] = static_cast<float>(dot / (impl_->templateNorm * std::sqrt(energy)));
    }
}

} // namespace wt::phy::detail
