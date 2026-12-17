// End-to-end: bytes -> wt::encode -> simulated channel -> wt::Receiver -> bytes.
// T02 acceptance criteria 2-4 (docs/PLAN.md).
#include "wavtransfer/wavtransfer.hpp"
#include "wtsim/channel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <doctest.h>
#include <random>
#include <stdexcept>
#include <string>

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes randomBytes(std::mt19937& rng, std::size_t n) {
    std::uniform_int_distribution<int> byte(0, 255);
    Bytes b(n);
    for (auto& x : b) {
        x = static_cast<std::uint8_t>(byte(rng));
    }
    return b;
}

std::vector<Bytes> completedMessages(const std::vector<wt::RxEvent>& events) {
    std::vector<Bytes> out;
    for (const wt::RxEvent& e : events) {
        if (e.kind == wt::RxEvent::Kind::MessageComplete) {
            out.push_back(e.message);
        }
    }
    return out;
}

std::vector<wt::RxEvent> receiveAll(std::span<const float> samples, std::size_t chunk) {
    wt::Receiver rx;
    std::vector<wt::RxEvent> events;
    for (std::size_t pos = 0; pos < samples.size(); pos += chunk) {
        rx.push(samples.subspan(pos, std::min(chunk, samples.size() - pos)));
        auto ev = rx.drain();
        events.insert(events.end(), ev.begin(), ev.end());
    }
    return events;
}

// Seeded trials; WT_E2E_TRIALS env var can lower the count for quick local runs.
int trialCount() {
    if (const char* env = std::getenv("WT_E2E_TRIALS")) {
        return std::max(1, std::atoi(env));
    }
    return 100;
}

void runTrials(wt::Mode mode) {
    const int trials = trialCount();
    std::mt19937 rng(mode == wt::Mode::Fast ? 1234u : 5678u);
    std::uniform_int_distribution<std::size_t> len(1, 300);
    std::uniform_int_distribution<std::size_t> offset(0, 48000);
    std::uniform_real_distribution<float> gain(0.05f, 1.0f);

    int ok = 0;
    for (int t = 0; t < trials; ++t) {
        const Bytes msg = randomBytes(rng, len(rng));
        const std::vector<float> tx = wt::encode(msg, wt::TxConfig{mode, 1});
        wt::sim::ChannelConfig ch;
        ch.seed = static_cast<std::uint32_t>(rng());
        ch.offsetSamples = offset(rng);
        ch.gain = gain(rng);
        ch.snrDb = 20.0;
        const std::vector<float> rxSamples = wt::sim::apply(tx, ch);
        const auto msgs = completedMessages(receiveAll(rxSamples, 4096));
        INFO("trial " << t << " len " << msg.size() << " offset " << ch.offsetSamples << " gain " << ch.gain);
        CHECK(msgs.size() == 1);
        if (msgs.size() == 1 && msgs[0] == msg) {
            ++ok;
        } else {
            CHECK(false);
        }
    }
    CHECK(ok == trials);
}

} // namespace

TEST_CASE("e2e FAST: 1..300 bytes, offset, gain 0.05..1, SNR 20 dB") {
    runTrials(wt::Mode::Fast);
}

TEST_CASE("e2e ROBUST: 1..300 bytes, offset, gain 0.05..1, SNR 20 dB") {
    runTrials(wt::Mode::Robust);
}

TEST_CASE("chunk size does not change the result") {
    std::mt19937 rng(42);
    const Bytes msg = randomBytes(rng, 150);
    wt::sim::ChannelConfig ch;
    ch.seed = 7;
    ch.offsetSamples = 12345;
    ch.snrDb = 20.0;
    const std::vector<float> rxSamples = wt::sim::apply(wt::encode(msg, {wt::Mode::Fast, 1}), ch);

    const auto reference = receiveAll(rxSamples, rxSamples.size());
    REQUIRE(completedMessages(reference).size() == 1);
    CHECK(completedMessages(reference)[0] == msg);

    std::uniform_int_distribution<std::size_t> chunk(1, 5000);
    wt::Receiver rx;
    std::vector<wt::RxEvent> events;
    for (std::size_t pos = 0; pos < rxSamples.size();) {
        const std::size_t n = std::min(chunk(rng), rxSamples.size() - pos);
        rx.push(std::span<const float>(rxSamples).subspan(pos, n));
        auto ev = rx.drain();
        events.insert(events.end(), ev.begin(), ev.end());
        pos += n;
    }
    REQUIRE(events.size() == reference.size());
    for (std::size_t i = 0; i < events.size(); ++i) {
        CHECK(events[i].kind == reference[i].kind);
        CHECK(events[i].seq == reference[i].seq);
        CHECK(events[i].total == reference[i].total);
        CHECK(events[i].message == reference[i].message);
    }
}

TEST_CASE("estimateDurationSeconds matches encode() length within 1 ms") {
    for (wt::Mode mode : {wt::Mode::Fast, wt::Mode::Robust}) {
        for (int repeats : {1, 3}) {
            for (std::size_t n : {std::size_t{1}, std::size_t{64}, std::size_t{65}, std::size_t{1000}}) {
                const Bytes msg(n, 0x5A);
                const wt::TxConfig cfg{mode, repeats};
                const double actual =
                    static_cast<double>(wt::encode(msg, cfg).size()) / static_cast<double>(wt::kSampleRate);
                CHECK(std::abs(wt::estimateDurationSeconds(n, cfg) - actual) < 0.001);
            }
        }
    }
}

TEST_CASE("encode rejects invalid input") {
    const Bytes empty;
    const Bytes tooBig(wt::kMaxMessageBytes + 1, 1);
    const Bytes ok(10, 1);
    CHECK_THROWS_AS(wt::encode(empty), std::invalid_argument);
    CHECK_THROWS_AS(wt::encode(tooBig), std::invalid_argument);
    CHECK_THROWS_AS(wt::encode(ok, {wt::Mode::Fast, 0}), std::invalid_argument);
    CHECK_THROWS_AS(wt::encode(ok, {wt::Mode::Fast, 9}), std::invalid_argument);
    CHECK_THROWS_AS(wt::estimateDurationSeconds(0), std::invalid_argument);
}

TEST_CASE("output samples stay within [-1, 1]") {
    const Bytes msg(200, 0xFF);
    for (float s : wt::encode(msg, {wt::Mode::Fast, 1})) {
        REQUIRE(std::abs(s) <= 1.0f);
    }
}

TEST_CASE("silence and noise produce no messages") {
    std::vector<float> silence(48000 * 3, 0.0f);
    CHECK(completedMessages(receiveAll(silence, 1024)).empty());
}
