#include "sweep.hpp"

#include <algorithm>
#include <atomic>
#include <random>
#include <thread>
#include <wtsim/channel.hpp>

namespace wt::bench {
namespace {

constexpr std::size_t kMessageBytes = 120;
constexpr std::size_t kMaxOffset = 24000;
constexpr float kGain = 0.5f;
constexpr std::size_t kChunk = 4096;
constexpr std::size_t kTrailingSilence = 8192;
constexpr std::size_t kBurstPeriod = 19200; // 400 ms
constexpr std::size_t kBurstLength = 960;   // 20 ms
constexpr std::size_t kFramePayload = 64;   // frame.md section 1

struct TrialOutcome {
    int completes = 0;
    bool matched = false;
    int total = 0;
    std::int64_t framesBad = 0;
    std::int64_t headersBad = 0;
    std::int64_t falseMessages = 0;
};

sim::ChannelConfig channelFor(const SweepPoint& p, std::uint32_t seed, std::size_t offset) {
    sim::ChannelConfig cfg;
    cfg.seed = seed;
    cfg.offsetSamples = offset;
    cfg.gain = kGain;
    cfg.snrDb = p.snrDb;
    cfg.speedRatio = 1.003;
    cfg.lowShelfDb = -6.0;
    cfg.highShelfDb = -3.0;
    cfg.rt60Seconds = p.rt60Seconds;
    if (p.bursts) {
        cfg.burstPeriodSamples = kBurstPeriod;
        cfg.burstLengthSamples = kBurstLength;
    }
    return cfg;
}

void collect(Receiver& rx, const std::vector<std::uint8_t>& message, TrialOutcome& out) {
    for (const RxEvent& ev : rx.drain()) {
        out.total = std::max(out.total, ev.total);
        if (ev.kind == RxEvent::Kind::FrameBad) {
            (ev.seq >= 0 ? out.framesBad : out.headersBad) += 1;
        } else if (ev.kind == RxEvent::Kind::MessageComplete) {
            ++out.completes;
            const bool same = ev.message == message;
            out.matched = out.matched || same;
            out.falseMessages += same ? 0 : 1;
        }
    }
}

TrialOutcome runTrial(const SweepPoint& p, std::size_t pointIndex, int trial) {
    // Message and offset depend only on the trial, so every point sees the same messages.
    std::mt19937 rng(static_cast<std::uint32_t>(1000 + trial));
    std::uniform_int_distribution<int> byte(0, 255);
    std::vector<std::uint8_t> message(kMessageBytes);
    std::generate(message.begin(), message.end(), [&] { return static_cast<std::uint8_t>(byte(rng)); });
    const std::size_t offset = std::uniform_int_distribution<std::size_t>(0, kMaxOffset)(rng);

    std::vector<float> tx = encode(message, TxConfig{p.mode, p.repeats});
    tx.resize(tx.size() + kTrailingSilence, 0.0f);
    const auto seed = static_cast<std::uint32_t>(trial * 7919 + static_cast<int>(pointIndex) * 104729 + 1);
    const std::vector<float> rxSignal = sim::apply(tx, channelFor(p, seed, offset));

    Receiver rx;
    TrialOutcome out;
    for (std::size_t at = 0; at < rxSignal.size(); at += kChunk) {
        const std::size_t n = std::min(kChunk, rxSignal.size() - at);
        rx.push(std::span<const float>(rxSignal).subspan(at, n));
        collect(rx, message, out);
    }
    return out;
}

void accumulate(PointResult& r, const TrialOutcome& t, int repeats) {
    const std::size_t expectedTotal = (kMessageBytes + kFramePayload - 1) / kFramePayload;
    const std::int64_t total = t.total > 0 ? t.total : static_cast<std::int64_t>(expectedTotal);
    ++r.trials;
    r.successes += (t.completes == 1 && t.matched) ? 1 : 0;
    r.framesSent += total * repeats;
    r.framesBad += t.framesBad;
    r.headersBad += t.headersBad;
    r.falseMessages += t.falseMessages;
}

SweepPoint point(Mode m, int repeats, double snr, bool bursts, double rt60) {
    return SweepPoint{m, repeats, snr, bursts, rt60};
}

} // namespace

std::vector<SweepPoint> fullSweep() {
    std::vector<SweepPoint> points;
    for (const Mode m : {Mode::Fast, Mode::Robust}) {
        for (const int repeats : {1, 3}) {
            for (const double snr : {20.0, 10.0, 6.0, 3.0, 0.0}) {
                for (const bool bursts : {false, true}) {
                    for (const double rt60 : {0.0, 0.15, 0.3}) {
                        points.push_back(point(m, repeats, snr, bursts, rt60));
                    }
                }
            }
        }
    }
    return points;
}

std::vector<SweepPoint> quickSweep() {
    return {point(Mode::Fast, 1, 20.0, false, 0.0), point(Mode::Fast, 3, 6.0, true, 0.15),
            point(Mode::Robust, 1, 20.0, false, 0.0), point(Mode::Robust, 3, 0.0, true, 0.15)};
}

std::vector<PointResult> runSweep(const std::vector<SweepPoint>& points, int trials, unsigned threads) {
    const std::size_t jobs = points.size() * static_cast<std::size_t>(trials);
    std::vector<TrialOutcome> outcomes(jobs);
    std::atomic<std::size_t> next{0};
    auto worker = [&] {
        for (std::size_t j = next++; j < jobs; j = next++) {
            const std::size_t pi = j / static_cast<std::size_t>(trials);
            outcomes[j] = runTrial(points[pi], pi, static_cast<int>(j % static_cast<std::size_t>(trials)));
        }
    };
    std::vector<std::jthread> pool;
    for (unsigned t = 0; t < std::max(1u, threads); ++t) {
        pool.emplace_back(worker);
    }
    pool.clear(); // joins
    std::vector<PointResult> results(points.size());
    for (std::size_t j = 0; j < jobs; ++j) {
        const std::size_t pi = j / static_cast<std::size_t>(trials);
        accumulate(results[pi], outcomes[j], points[pi].repeats);
    }
    return results;
}

} // namespace wt::bench
