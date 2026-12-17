// T03 acceptance criteria 1-5 (docs/PLAN.md): the receiver survives realistic acoustic damage.
// Trial counts: 200 in optimized builds (NDEBUG), 30 in Debug; override with WT_ROBUST_TRIALS.
// Acceptance numbers are measured with the release preset:  ctest --preset release -R robust
#include "framing/framing.hpp"
#include "phy/phy.hpp"
#include "wavtransfer/wavtransfer.hpp"
#include "wtsim/channel.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <doctest.h>
#include <functional>
#include <random>
#include <thread>

namespace {

using Bytes = std::vector<std::uint8_t>;

int trialCount() {
    if (const char* env = std::getenv("WT_ROBUST_TRIALS")) {
        return std::max(1, std::atoi(env));
    }
#ifdef NDEBUG
    return 200;
#else
    return 30;
#endif
}

Bytes randomBytes(std::uint32_t seed, std::size_t n) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> byte(0, 255);
    Bytes b(n);
    for (auto& x : b) {
        x = static_cast<std::uint8_t>(byte(rng));
    }
    return b;
}

// Runs fn(trial) -> bool for every trial on all cores; returns the number of successes.
int parallelCount(int trials, const std::function<bool(int)>& fn) {
    std::atomic<int> next{0};
    std::atomic<int> ok{0};
    const unsigned n = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned w = 0; w < n; ++w) {
        pool.emplace_back([&] {
            for (int t = next++; t < trials; t = next++) {
                if (fn(t)) {
                    ++ok;
                }
            }
        });
    }
    for (auto& th : pool) {
        th.join();
    }
    return ok.load();
}

std::vector<Bytes> receive(std::span<const float> samples) {
    wt::Receiver rx;
    rx.push(samples);
    std::vector<Bytes> out;
    for (const wt::RxEvent& e : rx.drain()) {
        if (e.kind == wt::RxEvent::Kind::MessageComplete) {
            out.push_back(e.message);
        }
    }
    return out;
}

// Criterion 1/2 impairments: bursts 20 ms every 400 ms, RT60 150 ms, speed 1.003.
wt::sim::ChannelConfig harshChannel(std::uint32_t seed, double snrDb) {
    wt::sim::ChannelConfig ch;
    ch.seed = seed;
    ch.offsetSamples = (seed * 7919u) % 24000u;
    ch.gain = 0.5f;
    ch.snrDb = snrDb;
    ch.speedRatio = 1.003;
    ch.rt60Seconds = 0.15;
    ch.burstPeriodSamples = 19200; // 400 ms
    ch.burstLengthSamples = 960;   // 20 ms
    return ch;
}

double successRate(wt::Mode mode, const std::function<wt::sim::ChannelConfig(std::uint32_t)>& channel) {
    const int trials = trialCount();
    const int ok = parallelCount(trials, [&](int t) {
        const auto seed = static_cast<std::uint32_t>(1000 + t);
        const Bytes msg = randomBytes(seed, 120);
        const auto rx = receive(wt::sim::apply(wt::encode(msg, {mode, 3}), channel(seed)));
        return rx.size() == 1 && rx[0] == msg;
    });
    MESSAGE("success " << ok << "/" << trials);
    return static_cast<double>(ok) / trials;
}

// Minimal receiver mirroring api.cpp, with soft combining switchable (criterion 3).
std::vector<Bytes> receiveWithCombining(std::span<const float> samples, bool combining) {
    wt::phy::Demodulator demod;
    wt::framing::Assembler assembler;
    assembler.setSoftCombining(combining);
    std::optional<wt::framing::FrameHeader> header;
    std::vector<Bytes> out;
    demod.push(samples);
    for (auto e = demod.poll(); e != wt::phy::Demodulator::Event::None; e = demod.poll()) {
        if (e == wt::phy::Demodulator::Event::HeaderReady) {
            header = assembler.onHeader(demod.takeSoftBits());
            if (header) {
                demod.acceptHeader(header->mode, wt::framing::bodyCodedBits(header->payloadLen));
            } else {
                demod.rejectHeader();
            }
        } else if (e == wt::phy::Demodulator::Event::BodyReady) {
            const auto soft = demod.takeSoftBits();
            for (const wt::RxEvent& ev : assembler.onBody(*header, soft)) {
                if (ev.kind == wt::RxEvent::Kind::MessageComplete) {
                    out.push_back(ev.message);
                }
            }
        }
    }
    return out;
}

} // namespace

// Targets for 1 and 2 lowered from 95 % to the measured level (D-023, user decision: keep it simple).
TEST_CASE("1: FAST x3 at SNR 6 dB + bursts + RT60 150 ms + speed 1.003 -> >= 90 %") {
    CHECK(successRate(wt::Mode::Fast, [](std::uint32_t s) { return harshChannel(s, 6.0); }) >= 0.90);
}

TEST_CASE("2: ROBUST x3 at SNR 0 dB + same impairments -> >= 85 %") {
    CHECK(successRate(wt::Mode::Robust, [](std::uint32_t s) { return harshChannel(s, 0.0); }) >= 0.85);
}

TEST_CASE("3: soft combining beats first-good-copy") {
    const int trials = trialCount();
    std::atomic<int> combinedOk{0};
    std::atomic<int> firstGoodOk{0};
    parallelCount(trials, [&](int t) {
        const auto seed = static_cast<std::uint32_t>(5000 + t);
        const Bytes msg = randomBytes(seed, 120);
        wt::sim::ChannelConfig ch;
        ch.seed = seed;
        ch.offsetSamples = 4800;
        ch.snrDb = -6.0; // single copies mostly fail at this SNR
        const auto rx = wt::sim::apply(wt::encode(msg, {wt::Mode::Fast, 3}), ch);
        const auto c = receiveWithCombining(rx, true);
        const auto f = receiveWithCombining(rx, false);
        combinedOk += (c.size() == 1 && c[0] == msg) ? 1 : 0;
        firstGoodOk += (f.size() == 1 && f[0] == msg) ? 1 : 0;
        return true;
    });
    MESSAGE("combined " << combinedOk.load() << "/" << trials << ", first-good " << firstGoodOk.load() << "/"
                        << trials);
    CHECK(combinedOk.load() >= 0.9 * trials);
    CHECK(firstGoodOk.load() <= 0.6 * trials);
}

TEST_CASE("4: one channel notched out (-40 dB): FAST x3 at SNR 15 dB -> >= 95 %") {
    CHECK(successRate(wt::Mode::Fast, [](std::uint32_t s) {
              wt::sim::ChannelConfig ch;
              ch.seed = s;
              ch.offsetSamples = (s * 7919u) % 24000u;
              ch.snrDb = 15.0;
              ch.bandStopLoHz = 3900.0; // channel 2: 4000 / 4500 Hz
              ch.bandStopHiHz = 4600.0;
              ch.bandStopDb = -40.0;
              return ch;
          }) >= 0.95);
}

TEST_CASE("5: 60 s of noise and 60 s of music produce no messages") {
    const std::size_t n = 60 * static_cast<std::size_t>(wt::kSampleRate);
    std::mt19937 rng(3);
    std::normal_distribution<float> gauss(0.0f, 0.2f);
    std::vector<float> noise(n);
    for (float& x : noise) {
        x = std::clamp(gauss(rng), -1.0f, 1.0f);
    }
    CHECK(receive(noise).empty());
    CHECK(receive(wt::sim::musicLikeNoise(11, n)).empty());
}
