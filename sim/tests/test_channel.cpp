#include "wtsim/channel.hpp"

#include <cmath>
#include <cstddef>
#include <doctest.h>
#include <limits>
#include <numbers>
#include <vector>

namespace {

std::vector<float> sine(std::size_t n, float amplitude) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double phase = 2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / 48000.0;
        v[i] = amplitude * static_cast<float>(std::sin(phase));
    }
    return v;
}

} // namespace

TEST_CASE("sim: output length is offset + signal") {
    const auto sig = sine(1000, 0.5f);
    wt::sim::ChannelConfig cfg;
    cfg.offsetSamples = 1234;
    cfg.snrDb = 10.0;
    CHECK(wt::sim::apply(sig, cfg).size() == 2234);
    CHECK(wt::sim::apply({}, cfg).size() == 1234);
}

TEST_CASE("sim: +inf SNR is an exact (gained) copy, offset is silent") {
    const auto sig = sine(5000, 0.5f);
    wt::sim::ChannelConfig cfg;
    cfg.offsetSamples = 100;
    const auto out = wt::sim::apply(sig, cfg);
    for (std::size_t i = 0; i < 100; ++i) {
        CHECK(out[i] == 0.0f);
    }
    for (std::size_t i = 0; i < sig.size(); ++i) {
        REQUIRE(out[100 + i] == sig[i]);
    }
}

TEST_CASE("sim: gain scales the signal") {
    const auto sig = sine(2000, 0.8f);
    wt::sim::ChannelConfig cfg;
    cfg.gain = 0.25f;
    const auto out = wt::sim::apply(sig, cfg);
    for (std::size_t i = 0; i < sig.size(); ++i) {
        REQUIRE(out[i] == doctest::Approx(sig[i] * 0.25f));
    }
}

TEST_CASE("sim: deterministic per seed") {
    const auto sig = sine(4000, 0.5f);
    wt::sim::ChannelConfig cfg;
    cfg.seed = 42;
    cfg.offsetSamples = 500;
    cfg.snrDb = 5.0;
    const auto a = wt::sim::apply(sig, cfg);
    const auto b = wt::sim::apply(sig, cfg);
    CHECK(a == b);
    cfg.seed = 43;
    CHECK(wt::sim::apply(sig, cfg) != a);
}

TEST_CASE("sim: zero-power signal gets no noise") {
    const std::vector<float> zeros(1000, 0.0f);
    wt::sim::ChannelConfig cfg;
    cfg.offsetSamples = 10;
    cfg.snrDb = 0.0;
    for (const float s : wt::sim::apply(zeros, cfg)) {
        REQUIRE(s == 0.0f);
    }
}

TEST_CASE("sim: measured SNR matches the request within 0.5 dB") {
    const auto sig = sine(48000 * 4, 0.5f);
    for (const double snr : {0.0, 10.0, 20.0}) {
        wt::sim::ChannelConfig cfg;
        cfg.seed = 7;
        cfg.gain = 0.3f;
        cfg.offsetSamples = 0;
        cfg.snrDb = snr;
        const auto out = wt::sim::apply(sig, cfg);
        double ps = 0.0;
        double pn = 0.0;
        for (std::size_t i = 0; i < sig.size(); ++i) {
            const double s = static_cast<double>(sig[i]) * 0.3;
            const double n = static_cast<double>(out[i]) - s;
            ps += s * s;
            pn += n * n;
        }
        const double measured = 10.0 * std::log10(ps / pn);
        CHECK(std::abs(measured - snr) < 0.5);
    }
}
