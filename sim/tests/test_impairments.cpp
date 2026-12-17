// T03 channel impairments: speed, shelves, band-stop, reverb, bursts, music-like noise.
#include "wtsim/channel.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <doctest.h>
#include <numbers>
#include <random>
#include <vector>

namespace {

constexpr double kFs = 48000.0;

std::vector<float> tone(double hz, std::size_t n, float amplitude) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) {
        v[i] = amplitude *
               static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / kFs));
    }
    return v;
}

double power(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        sum += static_cast<double>(v[i]) * static_cast<double>(v[i]);
    }
    return sum / static_cast<double>(to - from);
}

double db(double ratio) {
    return 10.0 * std::log10(ratio);
}

// Steady-state gain in dB of the channel for a pure tone (middle half of a 1 s signal).
double toneGainDb(double hz, const wt::sim::ChannelConfig& cfg) {
    const auto in = tone(hz, 48000, 0.5f);
    const auto out = wt::sim::apply(in, cfg);
    return db(power(out, 12000, 36000) / power(in, 12000, 36000));
}

// T02 reference implementation (offset, gain, AWGN), copied from the T02 channel.cpp.
std::vector<float> referenceT02(std::span<const float> signal, const wt::sim::ChannelConfig& cfg) {
    std::vector<float> out(cfg.offsetSamples + signal.size(), 0.0f);
    double sum = 0.0;
    for (std::size_t i = 0; i < signal.size(); ++i) {
        out[cfg.offsetSamples + i] = signal[i] * cfg.gain;
        const double v = static_cast<double>(signal[i]) * static_cast<double>(cfg.gain);
        sum += v * v;
    }
    const double sigma =
        std::sqrt(sum / static_cast<double>(signal.size()) / std::pow(10.0, cfg.snrDb / 10.0));
    std::mt19937 rng(cfg.seed);
    std::normal_distribution<double> noise(0.0, sigma);
    for (float& s : out) {
        s += static_cast<float>(noise(rng));
    }
    return out;
}

wt::sim::ChannelConfig everyStageOn(std::uint32_t seed) {
    wt::sim::ChannelConfig cfg;
    cfg.seed = seed;
    cfg.offsetSamples = 300;
    cfg.gain = 0.5f;
    cfg.snrDb = 10.0;
    cfg.speedRatio = 1.003;
    cfg.lowShelfDb = -6.0;
    cfg.highShelfDb = -3.0;
    cfg.bandStopLoHz = 3000.0;
    cfg.bandStopHiHz = 3500.0;
    cfg.bandStopDb = -40.0;
    cfg.rt60Seconds = 0.15;
    cfg.burstPeriodSamples = 19200;
    cfg.burstLengthSamples = 960;
    return cfg;
}

// Frequency from interpolated rising zero crossings in [from, to).
double measureHz(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double first = -1.0;
    double last = -1.0;
    int crossings = 0;
    for (std::size_t i = from; i + 1 < to; ++i) {
        if (v[i] < 0.0f && v[i + 1] >= 0.0f) {
            const double t = static_cast<double>(i) + v[i] / (v[i] - v[i + 1]);
            first = first < 0.0 ? t : first;
            last = t;
            ++crossings;
        }
    }
    return static_cast<double>(crossings - 1) * kFs / (last - first);
}

} // namespace

TEST_CASE("sim T03: all stages at defaults reproduce the T02 output bit for bit") {
    const auto sig = tone(1000.0, 20000, 0.7f);
    wt::sim::ChannelConfig cfg;
    cfg.seed = 99;
    cfg.offsetSamples = 777;
    cfg.gain = 0.37f;
    cfg.snrDb = 4.0;
    CHECK(wt::sim::apply(sig, cfg) == referenceT02(sig, cfg));
}

TEST_CASE("sim T03: deterministic per seed with every stage on") {
    const auto sig = tone(2000.0, 48000, 0.5f);
    const auto a = wt::sim::apply(sig, everyStageOn(5));
    CHECK(a == wt::sim::apply(sig, everyStageOn(5)));
    CHECK(a != wt::sim::apply(sig, everyStageOn(6)));
}

TEST_CASE("sim T03: speed ratio shifts frequency and length") {
    wt::sim::ChannelConfig cfg;
    cfg.speedRatio = 1.003;
    const auto out = wt::sim::apply(tone(5000.0, 96000, 0.5f), cfg);
    CHECK(std::abs(static_cast<double>(out.size()) - 96000.0 / 1.003) < 2.0);
    CHECK(measureHz(out, 1000, out.size() - 1000) == doctest::Approx(5015.0).epsilon(0.0001));
}

TEST_CASE("sim T03: resampling keeps a 6 kHz tone clean (< -40 dB error)") {
    wt::sim::ChannelConfig cfg;
    cfg.speedRatio = 1.003;
    const auto out = wt::sim::apply(tone(6000.0, 48000, 0.5f), cfg);
    double err = 0.0;
    double sig = 0.0;
    for (std::size_t n = 100; n + 100 < out.size(); ++n) {
        const double t = static_cast<double>(n) * 1.003 / kFs;
        const double ideal = 0.5 * std::sin(2.0 * std::numbers::pi * 6000.0 * t);
        err += (static_cast<double>(out[n]) - ideal) * (static_cast<double>(out[n]) - ideal);
        sig += ideal * ideal;
    }
    CHECK(db(err / sig) < -40.0);
}

TEST_CASE("sim T03: low and high shelves") {
    wt::sim::ChannelConfig cfg;
    cfg.lowShelfDb = -6.0;
    cfg.highShelfDb = -3.0;
    CHECK(toneGainDb(40.0, cfg) == doctest::Approx(-6.0).epsilon(0.05));
    CHECK(std::abs(toneGainDb(2000.0, cfg)) < 0.6);
    CHECK(toneGainDb(20000.0, cfg) == doctest::Approx(-3.0).epsilon(0.05));
}

TEST_CASE("sim T03: band-stop attenuates the band and spares neighbours") {
    wt::sim::ChannelConfig cfg;
    cfg.bandStopLoHz = 2000.0;
    cfg.bandStopHiHz = 2500.0;
    cfg.bandStopDb = -40.0;
    CHECK(toneGainDb(2250.0, cfg) <= -40.0);
    CHECK(std::abs(toneGainDb(1250.0, cfg)) < 1.0);
    CHECK(std::abs(toneGainDb(3250.0, cfg)) < 1.0);
    const auto in = tone(1000.0, 5000, 0.5f);
    CHECK(wt::sim::apply(in, cfg).size() == in.size());
}

TEST_CASE("sim T03: reverb impulse response has the requested DRR and RT60") {
    wt::sim::ChannelConfig cfg;
    cfg.rt60Seconds = 0.3;
    cfg.reverbDrrDb = 3.0;
    const std::vector<float> impulse{1.0f};
    const auto ir = wt::sim::apply(impulse, cfg);
    REQUIRE(ir.size() == 14400);
    std::vector<double> tail(ir.size() + 1, 0.0); // Schroeder backward integral of the tail
    for (std::size_t i = ir.size() - 1; i >= 1; --i) {
        tail[i] = tail[i + 1] + static_cast<double>(ir[i]) * static_cast<double>(ir[i]);
    }
    CHECK(std::abs(db(static_cast<double>(ir[0]) * ir[0] / tail[1]) - 3.0) < 1.0);
    std::size_t at5 = 0;
    std::size_t at35 = 0;
    for (std::size_t i = 1; i < ir.size(); ++i) {
        const double level = db(tail[i] / tail[1]);
        at5 = (at5 == 0 && level <= -5.0) ? i : at5;
        at35 = (at35 == 0 && level <= -35.0) ? i : at35;
    }
    REQUIRE(at35 > at5);
    const double rt60 = 2.0 * static_cast<double>(at35 - at5) / kFs; // 30 dB span -> 60 dB
    CHECK(rt60 == doctest::Approx(0.3).epsilon(0.2));
}

TEST_CASE("sim T03: bursts zero the right fraction in runs of the right length") {
    wt::sim::ChannelConfig cfg;
    cfg.burstPeriodSamples = 19200;
    cfg.burstLengthSamples = 960;
    const std::vector<float> dc(19200 * 200, 0.5f);
    const auto out = wt::sim::apply(dc, cfg);
    const auto zeros = static_cast<double>(std::count(out.begin(), out.end(), 0.0f));
    CHECK(zeros / static_cast<double>(dc.size()) == doctest::Approx(0.05).epsilon(0.1)); // ~5 % on average
    std::size_t run = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        run = out[i] == 0.0f ? run + 1 : 0;
        const bool runEnds = run > 0 && (i + 1 == out.size() || out[i + 1] != 0.0f);
        const bool atEdge = i + 1 == out.size() || i + 1 == run;
        if (runEnds && !atEdge) {
            CHECK(run == 960);
        }
    }
}

TEST_CASE("sim T03: SNR is measured against the processed signal with every stage on") {
    const auto sig = tone(4000.0, 48000 * 3, 0.5f);
    auto cfg = everyStageOn(11);
    cfg.offsetSamples = 0;
    auto clean = cfg;
    clean.snrDb = std::numeric_limits<double>::infinity();
    const auto noisy = wt::sim::apply(sig, cfg);
    const auto ref = wt::sim::apply(sig, clean);
    REQUIRE(noisy.size() == ref.size());
    double ps = 0.0;
    double pn = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        const double n = static_cast<double>(noisy[i]) - static_cast<double>(ref[i]);
        ps += static_cast<double>(ref[i]) * static_cast<double>(ref[i]);
        pn += n * n;
    }
    CHECK(std::abs(db(ps / pn) - 10.0) < 0.5);
}

TEST_CASE("sim T03: music-like noise is deterministic, bounded and not silent") {
    const auto a = wt::sim::musicLikeNoise(3, 48000 * 2);
    REQUIRE(a.size() == 96000);
    CHECK(a == wt::sim::musicLikeNoise(3, 48000 * 2));
    CHECK(a != wt::sim::musicLikeNoise(4, 48000 * 2));
    float peak = 0.0f;
    for (const float v : a) {
        peak = std::max(peak, std::abs(v));
    }
    CHECK(peak <= 1.0f);
    CHECK(peak == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(power(a, 0, a.size()) > 0.001);
    CHECK(wt::sim::musicLikeNoise(1, 0).empty());
}
