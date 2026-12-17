// Soft combining across repeated copies (frame.md section 8.2, T03).
#include "framing/framing.hpp"

#include <algorithm>
#include <doctest.h>
#include <random>

using namespace wt;
using namespace wt::framing;

namespace {

// Weak, noisy copy of the true soft bits: each copy alone usually fails its CRC.
std::vector<float> noisyCopy(std::span<const float> clean, std::mt19937& rng) {
    std::normal_distribution<float> noise(0.0f, 0.25f);
    std::vector<float> out(clean.size());
    for (std::size_t i = 0; i < clean.size(); ++i) {
        out[i] = std::clamp(0.3f * clean[i] + noise(rng), -1.0f, 1.0f);
    }
    return out;
}

struct Outcome {
    int complete = 0;
    int singleCopyOk = 0;
};

Outcome run(bool combining, int trials, int copies) {
    std::mt19937 rng(99);
    std::uniform_int_distribution<int> byte(0, 255);
    Outcome o;
    for (int t = 0; t < trials; ++t) {
        std::vector<std::uint8_t> msg(40);
        for (auto& b : msg) {
            b = static_cast<std::uint8_t>(byte(rng));
        }
        const auto frames = packetize(msg, TxConfig{Mode::Fast, copies}, static_cast<std::uint8_t>(t));
        Assembler a;
        a.setSoftCombining(combining);
        for (const FrameTx& f : frames) {
            const auto h = a.onHeader(f.headerBits); // headers clean: we test body combining
            REQUIRE(h.has_value());
            for (const RxEvent& e : a.onBody(*h, noisyCopy(f.bodyBits, rng))) {
                o.complete += e.kind == RxEvent::Kind::MessageComplete ? 1 : 0;
            }
        }
    }
    return o;
}

} // namespace

TEST_CASE("soft combining recovers frames that no single copy decodes") {
    constexpr int kTrials = 100;
    const Outcome single = run(true, kTrials, 1);
    const Outcome firstGood = run(false, kTrials, 4);
    const Outcome combined = run(true, kTrials, 4);
    INFO("1 copy: " << single.complete << ", 4 copies first-good: " << firstGood.complete
                    << ", 4 copies combined: " << combined.complete);
    CHECK(single.complete <= 20);
    CHECK(firstGood.complete <= 60);
    CHECK(combined.complete >= 90);
}

TEST_CASE("accumulator restarts when the body length changes for the same (msgId, seq)") {
    std::vector<std::uint8_t> a(10, 1);
    std::vector<std::uint8_t> b(20, 2);
    const auto fa = packetize(a, TxConfig{Mode::Fast, 1}, 7);
    const auto fb = packetize(b, TxConfig{Mode::Fast, 1}, 7);
    Assembler asmb;
    std::vector<float> zeros(fa[0].bodyBits.size(), 0.0f);
    const auto ha = asmb.onHeader(fa[0].headerBits);
    REQUIRE(ha);
    (void)asmb.onBody(*ha, zeros); // fails, accumulates zeros of length A
    const auto hb = asmb.onHeader(fb[0].headerBits);
    REQUIRE(hb);
    bool done = false;
    for (const RxEvent& e : asmb.onBody(*hb, fb[0].bodyBits)) {
        if (e.kind == RxEvent::Kind::MessageComplete) {
            done = true;
            CHECK(e.message == b);
        }
    }
    CHECK(done);
}
