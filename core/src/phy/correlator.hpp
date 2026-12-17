// Normalized chirp cross-correlation by FFT overlap-save (phy.md 6.1). kissfft stays inside the .cpp.
#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace wt::phy::detail {

class SyncCorrelator {
public:
    static constexpr std::size_t kBlock = 16384; // FFT size (phy.md 6.1)

    SyncCorrelator();
    ~SyncCorrelator();
    SyncCorrelator(SyncCorrelator&&) noexcept;
    SyncCorrelator& operator=(SyncCorrelator&&) noexcept;

    // Number of rho values one block yields: kBlock - kChirpSamples + 1.
    static std::size_t outputsPerBlock();

    // segment: exactly kBlock samples starting at absolute position s.
    // rho[j] = normalized correlation for a chirp starting at s + j, j < outputsPerBlock().
    void compute(std::span<const float> segment, std::vector<float>& rho);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wt::phy::detail
