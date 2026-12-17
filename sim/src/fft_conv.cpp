#include "fft_conv.hpp"

#include <algorithm>
#include <kiss_fft.h>
#include <memory>

namespace wt::sim::detail {
namespace {

struct KissDeleter {
    void operator()(kiss_fft_state* cfg) const { kiss_fft_free(cfg); }
};
using KissCfg = std::unique_ptr<kiss_fft_state, KissDeleter>;

KissCfg makeCfg(std::size_t n, bool inverse) {
    return KissCfg(kiss_fft_alloc(static_cast<int>(n), inverse ? 1 : 0, nullptr, nullptr));
}

std::size_t nextPow2(std::size_t n) {
    std::size_t p = 1;
    while (p < n) {
        p <<= 1U;
    }
    return p;
}

// Spectrum of h zero-padded to n.
std::vector<kiss_fft_cpx> kernelSpectrum(std::span<const double> h, std::size_t n) {
    std::vector<kiss_fft_cpx> in(n, kiss_fft_cpx{0.0f, 0.0f});
    for (std::size_t i = 0; i < h.size(); ++i) {
        in[i].r = static_cast<float>(h[i]);
    }
    std::vector<kiss_fft_cpx> out(n);
    kiss_fft(makeCfg(n, false).get(), in.data(), out.data());
    return out;
}

float sampleOr0(std::span<const double> x, std::size_t i) {
    return i < x.size() ? static_cast<float>(x[i]) : 0.0f;
}

class OverlapAdd {
public:
    OverlapAdd(std::span<const double> h, std::size_t fftSize)
        : n_(fftSize), block_(fftSize - h.size() + 1), kernel_(kernelSpectrum(h, fftSize)),
          fwd_(makeCfg(fftSize, false)), inv_(makeCfg(fftSize, true)), buf_(fftSize), spec_(fftSize) {}

    std::size_t block() const { return block_; }

    // Convolves x[a, a+block) (real part) and x[b, b+block) (imag part) and adds both into y.
    void process(std::span<const double> x, std::size_t a, std::size_t b, std::vector<double>& y) {
        for (std::size_t i = 0; i < n_; ++i) {
            const bool inBlock = i < block_;
            buf_[i].r = inBlock ? sampleOr0(x, a + i) : 0.0f;
            buf_[i].i = inBlock ? sampleOr0(x, b + i) : 0.0f;
        }
        kiss_fft(fwd_.get(), buf_.data(), spec_.data());
        for (std::size_t i = 0; i < n_; ++i) {
            const kiss_fft_cpx s = spec_[i];
            const kiss_fft_cpx k = kernel_[i];
            spec_[i] = kiss_fft_cpx{s.r * k.r - s.i * k.i, s.r * k.i + s.i * k.r};
        }
        kiss_fft(inv_.get(), spec_.data(), buf_.data());
        const double scale = 1.0 / static_cast<double>(n_);
        for (std::size_t i = 0; i < n_; ++i) {
            if (a + i < y.size()) {
                y[a + i] += static_cast<double>(buf_[i].r) * scale;
            }
            if (b + i < y.size()) {
                y[b + i] += static_cast<double>(buf_[i].i) * scale;
            }
        }
    }

private:
    std::size_t n_;
    std::size_t block_;
    std::vector<kiss_fft_cpx> kernel_;
    KissCfg fwd_;
    KissCfg inv_;
    std::vector<kiss_fft_cpx> buf_;
    std::vector<kiss_fft_cpx> spec_;
};

} // namespace

std::vector<double> convolve(std::span<const double> x, std::span<const double> h) {
    if (x.empty() || h.empty()) {
        return {};
    }
    std::vector<double> y(x.size() + h.size() - 1, 0.0);
    OverlapAdd ola(h, std::max<std::size_t>(8192, nextPow2(4 * h.size())));
    const std::size_t step = ola.block();
    for (std::size_t a = 0; a < x.size(); a += 2 * step) {
        ola.process(x, a, a + step, y);
    }
    return y;
}

std::vector<double> inverseRealSpectrum(std::span<const double> spectrum) {
    const std::size_t n = spectrum.size();
    std::vector<kiss_fft_cpx> in(n);
    for (std::size_t i = 0; i < n; ++i) {
        in[i] = kiss_fft_cpx{static_cast<float>(spectrum[i]), 0.0f};
    }
    std::vector<kiss_fft_cpx> out(n);
    kiss_fft(makeCfg(n, true).get(), in.data(), out.data());
    std::vector<double> t(n);
    for (std::size_t i = 0; i < n; ++i) {
        t[i] = static_cast<double>(out[i].r) / static_cast<double>(n);
    }
    return t;
}

} // namespace wt::sim::detail
